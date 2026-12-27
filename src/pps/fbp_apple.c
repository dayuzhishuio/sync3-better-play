#include "fbp_apple.h"

#include <limits.h>
#include <string.h>

static void append_bytes(
    char **cursor,
    char *end,
    const char *text,
    size_t size
)
{
    size_t available = (size_t)(end - *cursor);
    if (size > available) {
        size = available;
    }
    if (size != 0) {
        memcpy(*cursor, text, size);
        *cursor += size;
    }
}

static void append_char(char **cursor, char *end, char value)
{
    if (*cursor < end) {
        *(*cursor)++ = value;
    }
}

static void append_text(char **cursor, char *end, const char *text)
{
    append_bytes(cursor, end, text, strlen(text));
}

static void append_u64(char **cursor, char *end, uint64_t value)
{
    static const uint64_t powers[] = {
        1000000000000000000ull,
        100000000000000000ull,
        10000000000000000ull,
        1000000000000000ull,
        100000000000000ull,
        10000000000000ull,
        1000000000000ull,
        100000000000ull,
        10000000000ull,
        1000000000ull,
        100000000ull,
        10000000ull,
        1000000ull,
        100000ull,
        10000ull,
        1000ull,
        100ull,
        10ull,
        1ull
    };
    int started = 0;
    size_t i;

    for (i = 0; i < sizeof(powers) / sizeof(powers[0]); i++) {
        uint8_t digit = 0;
        while (value >= powers[i]) {
            value -= powers[i];
            digit++;
        }
        if (digit != 0 || started || powers[i] == 1u) {
            append_char(cursor, end, (char)('0' + digit));
            started = 1;
        }
    }
}

static void append_i64(char **cursor, char *end, int64_t value)
{
    if (value < 0) {
        append_char(cursor, end, '-');
        append_u64(cursor, end, (uint64_t)(-(value + 1)) + 1u);
    } else {
        append_u64(cursor, end, (uint64_t)value);
    }
}

static fbp_apple_maneuver *find_entry(
    fbp_apple_cache *cache,
    uint16_t index
)
{
    fbp_apple_maneuver *entry =
        &cache->maneuvers[index % FBP_APPLE_MAX_MANEUVERS];

    /*
     * Apple numbers maneuvers monotonically and can exceed 128 on a long
     * route. Use the same ring-keyed layout as cpnav so a new index always
     * has a slot instead of exhausting the cache.
     */
    if (!entry->valid || entry->index != index) {
        memset(entry, 0, sizeof(*entry));
        entry->valid = 1;
        entry->index = index;
    }
    return entry;
}

static int copy_pps_text(
    char *destination,
    size_t capacity,
    const char *value
)
{
    size_t size;
    if (value == NULL || capacity == 0) {
        return 0;
    }
    size = strlen(value);
    if (size >= capacity) {
        size = capacity - 1u;
        while (size != 0 && ((uint8_t)value[size] & 0xC0u) == 0x80u) {
            size--;
        }
    }
    memcpy(destination, value, size);
    destination[size] = '\0';
    return 1;
}

static int parse_i64_text(const char *text, int64_t *out)
{
    uint32_t value = 0;
    int negative = 0;
    int digits = 0;

    if (text == NULL || out == NULL) {
        return 0;
    }
    if (*text == '-') {
        negative = 1;
        text++;
    }
    if (*text < '0' || *text > '9') {
        return 0;
    }
    while (*text >= '0' && *text <= '9') {
        uint32_t digit = (uint32_t)(*text - '0');
        if (value > 6553u || (value == 6553u && digit > 5u)) {
            return 0;
        }
        value = value * 10u + digit;
        digits++;
        text++;
    }
    if (!digits || *text != '\0') {
        return 0;
    }
    *out = negative ? -(int64_t)value : (int64_t)value;
    return 1;
}

static void clear_current_field(fbp_apple_maneuver *entry, const char *key)
{
    if (strcmp(key, "AfterManeuverRoadName") == 0) {
        entry->after_road[0] = '\0';
    } else if (strcmp(key, "ManeuverDescription") == 0) {
        entry->instruction[0] = '\0';
    } else if (strcmp(key, "ManeuverType") == 0) {
        entry->has_type = 0;
    } else if (strcmp(key, "DrivingSide") == 0) {
        entry->has_side = 0;
    } else if (strcmp(key, "JunctionType") == 0) {
        entry->has_junction = 0;
    } else if (strcmp(key, "JunctionElementExitAngle") == 0) {
        entry->has_angle = 0;
    }
}

static fbp1_status commit_current(fbp_apple_cache *cache)
{
    fbp_apple_maneuver *entry;

    if (!cache->current.valid) {
        return FBP1_OK;
    }
    entry = find_entry(cache, cache->current.index);
    if (entry == NULL) {
        return FBP1_ERR_BACKPRESSURE;
    }
    cache->current.route_generation = cache->route_generation;
    *entry = cache->current;
    return FBP1_OK;
}

static fbp1_status apply_delta_line(fbp_apple_cache *cache, char *line)
{
    fbp_apple_maneuver *current = &cache->current;
    char *first;
    char *second;
    char *key;
    char *value;
    int64_t number;

    if (*line == '\0') {
        return FBP1_OK;
    }
    if (*line == '[' || *line == '@') {
        /*
         * A new object snapshot starts here. Commit the preceding snapshot;
         * subsequent attribute deltas continue to update the same current
         * object until Index changes or the object is deleted.
         */
        return commit_current(cache);
    }
    if (line[0] == '-' && line[1] == '@') {
        memset(current, 0, sizeof(*current));
        cache->reopen_requested = 1;
        return FBP1_OK;
    }
    if (*line == '-') {
        clear_current_field(current, line + 1);
        return FBP1_OK;
    }

    first = strchr(line, ':');
    second = first == NULL ? NULL : strchr(first + 1, ':');
    if (second == NULL) {
        return FBP1_OK;
    }
    *first = '\0';
    key = line;
    value = second + 1;

    if (strcmp(key, "Index") == 0) {
        if (!parse_i64_text(value, &number) ||
            number < 0 || number > UINT16_MAX) {
            return FBP1_OK;
        }
        current->valid = 1;
        current->index = (uint16_t)number;
    } else if (strcmp(key, "ManeuverType") == 0) {
        if (parse_i64_text(value, &number)) {
            current->type = number;
            current->has_type = 1;
        }
    } else if (strcmp(key, "DrivingSide") == 0) {
        if (parse_i64_text(value, &number)) {
            current->side = number;
            current->has_side = 1;
        }
    } else if (strcmp(key, "JunctionType") == 0) {
        if (parse_i64_text(value, &number)) {
            current->junction = number;
            current->has_junction = 1;
        }
    } else if (strcmp(key, "JunctionElementExitAngle") == 0) {
        if (parse_i64_text(value, &number)) {
            current->angle = number;
            current->has_angle = 1;
        }
    } else if (strcmp(key, "AfterManeuverRoadName") == 0) {
        (void)copy_pps_text(
            current->after_road, sizeof(current->after_road), value);
    } else if (strcmp(key, "ManeuverDescription") == 0) {
        (void)copy_pps_text(
            current->instruction, sizeof(current->instruction), value);
    }
    return FBP1_OK;
}

void fbp_apple_cache_init(fbp_apple_cache *cache)
{
    if (cache != NULL) {
        memset(cache, 0, sizeof(*cache));
    }
}

void fbp_apple_cache_reset(fbp_apple_cache *cache)
{
    if (cache != NULL) {
        memset(cache, 0, sizeof(*cache));
    }
}

void fbp_apple_cache_begin_route(fbp_apple_cache *cache)
{
    if (cache == NULL) {
        return;
    }
    cache->route_generation++;
    if (cache->route_generation == 0u) {
        cache->route_generation = 1u;
    }
    /*
     * Keep old entries for contextual Type 11 lookup, but require every real
     * maneuver to be refreshed in the new route generation.
     */
    memset(&cache->current, 0, sizeof(cache->current));
    cache->partial_size = 0;
    cache->discard_partial = 0;
}

fbp1_status fbp_apple_cache_ingest(
    fbp_apple_cache *cache,
    char *text,
    size_t size
)
{
    fbp1_status status = FBP1_OK;
    size_t i;

    if (cache == NULL || text == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    for (i = 0; i < size; i++) {
        char value = text[i];
        if (cache->discard_partial) {
            if (value == '\n') {
                cache->discard_partial = 0;
            }
            continue;
        }
        if (value == '\n') {
            if (cache->partial_size != 0 &&
                cache->partial_line[cache->partial_size - 1u] == '\r') {
                cache->partial_size--;
            }
            cache->partial_line[cache->partial_size] = '\0';
            status = apply_delta_line(cache, cache->partial_line);
            cache->partial_size = 0;
            if (status != FBP1_OK) {
                return status;
            }
        } else if (cache->partial_size < FBP_APPLE_RECORD_SIZE - 1u) {
            if (value == '\0') {
                value = ' ';
            }
            cache->partial_line[cache->partial_size++] = value;
        } else {
            cache->partial_size = 0;
            cache->discard_partial = 1;
            status = FBP1_ERR_FIELD_TOO_LARGE;
        }
    }
    return status == FBP1_OK ? commit_current(cache) : status;
}

int fbp_apple_cache_take_reopen_request(fbp_apple_cache *cache)
{
    int requested;
    if (cache == NULL) {
        return 0;
    }
    requested = cache->reopen_requested != 0;
    cache->reopen_requested = 0;
    return requested;
}

const fbp_apple_maneuver *fbp_apple_cache_find(
    const fbp_apple_cache *cache,
    uint16_t index
)
{
    uint16_t i;
    if (cache == NULL) {
        return NULL;
    }
    for (i = 0; i < FBP_APPLE_MAX_MANEUVERS; i++) {
        const fbp_apple_maneuver *entry = &cache->maneuvers[i];
        if (entry->valid && entry->index == index) {
            return entry;
        }
    }
    return NULL;
}

const fbp_apple_maneuver *fbp_apple_cache_find_current(
    const fbp_apple_cache *cache,
    uint16_t index
)
{
    const fbp_apple_maneuver *entry =
        fbp_apple_cache_find(cache, index);
    return entry != NULL &&
           entry->route_generation == cache->route_generation
               ? entry
               : NULL;
}

int fbp_apple_current_index(
    const fbp_pps_object *guidance,
    uint16_t *out_index
)
{
    uint16_t index;
    if (out_index == NULL ||
        fbp_apple_current_indices(guidance, &index, 1u) != 1u) {
        return 0;
    }
    *out_index = index;
    return 1;
}

size_t fbp_apple_current_indices(
    const fbp_pps_object *guidance,
    uint16_t *out_indices,
    size_t capacity
)
{
    const char *value;
    uint32_t result = 0;
    size_t count = 0;
    int digits = 0;

    if (guidance == NULL || out_indices == NULL || capacity == 0) {
        return 0u;
    }
    value = fbp_pps_get_string(
        guidance, "RouteGuidanceManeuverCurrentList");
    if (value == NULL) {
        return 0u;
    }
    while (*value != '\0' && *value != '[') {
        value++;
    }
    for (;;) {
        while (*value == '[' || *value == ',' ||
               *value == ' ' || *value == '\t') {
            value++;
        }
        if (*value == ']' || *value == '\0') {
            break;
        }
        if (*value < '0' || *value > '9') {
            break;
        }
        result = 0;
        digits = 0;
        while (*value >= '0' && *value <= '9') {
            uint32_t digit = (uint32_t)(*value - '0');
            if (result > 6553u ||
                (result == 6553u && digit > 5u)) {
                return count;
            }
            result = result * 10u + digit;
            digits++;
            value++;
        }
        if (!digits) {
            break;
        }
        if (count < capacity) {
            out_indices[count] = (uint16_t)result;
        }
        count++;
        while (*value == ' ' || *value == '\t') {
            value++;
        }
        if (*value != ',' && *value != ']' && *value != '\0') {
            break;
        }
    }
    return count < capacity ? count : capacity;
}

int fbp_apple_is_contextual_maneuver(
    const fbp_apple_maneuver *maneuver
)
{
    return maneuver != NULL && maneuver->valid &&
           maneuver->has_type && maneuver->type == 11;
}

int fbp_apple_select_current(
    const fbp_apple_cache *cache,
    const fbp_pps_object *guidance,
    uint16_t *out_index,
    uint16_t *out_missing_index,
    fbp_apple_maneuver *out_maneuver
)
{
    uint16_t indices[FBP1_MAX_CURRENT_LIST];
    size_t count;
    size_t i;

    if (cache == NULL || guidance == NULL || out_index == NULL ||
        out_missing_index == NULL || out_maneuver == NULL) {
        return 0;
    }
    count = fbp_apple_current_indices(
        guidance, indices, sizeof(indices) / sizeof(indices[0]));
    for (i = 0; i < count; i++) {
        const fbp_apple_maneuver *cached =
            fbp_apple_cache_find_current(cache, indices[i]);
        if (cached == NULL) {
            const fbp_apple_maneuver *stale =
                fbp_apple_cache_find(cache, indices[i]);
            if (fbp_apple_is_contextual_maneuver(stale)) {
                continue;
            }
            *out_missing_index = indices[i];
            return -1;
        }
        if (fbp_apple_is_contextual_maneuver(cached)) {
            continue;
        }
        *out_index = indices[i];
        *out_maneuver = *cached;
        return 1;
    }
    return 0;
}

static void append_line(
    char **cursor,
    char *end,
    const char *key,
    const char *value
)
{
    append_text(cursor, end, key);
    append_text(cursor, end, "::");
    append_text(cursor, end, value);
    append_char(cursor, end, '\n');
}

static void append_number_line(
    char **cursor,
    char *end,
    const char *key,
    int64_t value
)
{
    append_text(cursor, end, key);
    append_text(cursor, end, "::");
    append_i64(cursor, end, value);
    append_char(cursor, end, '\n');
}

size_t fbp_apple_render_maneuver(
    const fbp_apple_maneuver *maneuver,
    char *out,
    size_t capacity
)
{
    char *cursor;
    char *end;
    if (maneuver == NULL || out == NULL || capacity < 2u) {
        return 0;
    }
    cursor = out;
    end = out + capacity - 1u;
    append_text(&cursor, end, "[n]@guidance_maneuver\n");
    append_number_line(&cursor, end, "Index", maneuver->index);
    if (maneuver->has_type) {
        append_number_line(&cursor, end, "ManeuverType", maneuver->type);
    }
    if (maneuver->has_side) {
        append_number_line(&cursor, end, "DrivingSide", maneuver->side);
    }
    if (maneuver->has_junction) {
        append_number_line(&cursor, end, "JunctionType", maneuver->junction);
    }
    if (maneuver->has_angle) {
        append_number_line(
            &cursor, end, "JunctionElementExitAngle", maneuver->angle);
    }
    if (maneuver->after_road[0] != '\0') {
        append_line(
            &cursor, end, "AfterManeuverRoadName", maneuver->after_road);
    }
    if (maneuver->instruction[0] != '\0') {
        append_line(
            &cursor, end, "ManeuverDescription", maneuver->instruction);
    }
    *cursor = '\0';
    return (size_t)(cursor - out);
}
