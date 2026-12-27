#include "fbp_wire.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define FBP1_TEXT_CAP (FBP1_MAX_TEXT_SIZE + 1u)
#define FBP1_ROUTE_STALE_US        (30ull * 1000ull * 1000ull)
#define FBP1_HEARTBEAT_STALE_US    (10ull * 1000ull * 1000ull)
#define FBP1_INPUT_IDLE_US         (30ull * 1000ull * 1000ull)
#define FBP1_EMPTY_LIST_HOLD_US    (3ull * 1000ull * 1000ull)
#define FBP1_DETAIL_HOLD_US        (2500ull * 1000ull)
#define FBP1_ENDING_HOLD_US        (2500ull * 1000ull)
#define FBP1_REROUTING_MAX_US      (5ull * 1000ull * 1000ull)
#define FBP1_MAX_DISTANCE_M        16777215u

typedef struct text_store {
    char data[FBP1_TEXT_CAP];
    uint32_t size;
    uint8_t present;
} text_store;

typedef struct route_store {
    uint8_t received;
    uint8_t has_raw_state;
    uint8_t raw_state;
    uint8_t source_hint;
    uint8_t has_current_list;
    uint8_t current_list_count;
    uint16_t current_list[FBP1_MAX_CURRENT_LIST];
    uint8_t has_remaining_distance;
    uint32_t remaining_distance_m;
    uint8_t has_remaining_time;
    uint64_t remaining_time_s;
    uint8_t has_distance;
    uint32_t distance_m;
    uint8_t has_distance_display_units;
    uint8_t distance_display_units;
    text_store distance_display;
    uint8_t has_eta;
    uint64_t eta_epoch_s;
    uint32_t evidence;
    text_store current_road;
    text_store destination;
    text_store source_name;
} route_store;

typedef struct maneuver_store {
    uint8_t used;
    uint64_t last_seen_us;
    uint8_t has_type;
    uint8_t type;
    uint8_t driving_side;
    uint8_t junction_type;
    uint8_t has_exit_angle;
    int16_t exit_angle_deg;
    uint8_t has_exit_number;
    uint16_t exit_number;
    uint32_t presence;
    uint16_t index;
    uint8_t junction_angle_count;
    int16_t junction_angles[FBP1_MAX_JUNCTION_ANGLES];
    text_store after_road;
    text_store instruction;
} maneuver_store;

typedef struct lane_store {
    uint8_t received;
    uint8_t has_group;
    uint16_t group;
    uint8_t count;
    uint8_t showing;
    fbp1_lane_view lanes[FBP1_MAX_LANES];
} lane_store;

typedef struct display_record {
    uint8_t valid;
    uint8_t state;
    uint8_t reason;
    uint8_t road_source;
    uint8_t driving_side;
    uint8_t junction_type;
    uint8_t route_state_raw;
    uint8_t lane_count;
    uint8_t source_kind;
    uint8_t distance_display_units;
    uint64_t generation;
    uint16_t current_index;
    uint8_t maneuver_type;
    int16_t exit_angle_deg;
    uint32_t distance_m;
    uint32_t remaining_distance_m;
    uint64_t remaining_time_s;
    uint64_t arrival_epoch_s;
    uint32_t input_age_ms;
    uint32_t flags;
    fbp1_lane_view lanes[FBP1_MAX_LANES];
    text_store road;
    text_store instruction;
    text_store destination;
    text_store distance_display;
} display_record;

struct fbp1_core {
    fbp1_snapshot_sink sink;
    void *sink_user_data;

    uint8_t session_active;
    uint8_t have_generation;
    uint8_t have_sequence;
    uint8_t received_any;
    uint8_t received_heartbeat;
    uint8_t have_last_good;
    uint8_t have_last_emitted;
    uint16_t batch_depth;
    uint8_t profile;
    uint64_t generation;
    uint64_t last_sequence;
    uint64_t last_any_input_us;
    uint64_t last_heartbeat_us;
    uint64_t last_route_update_us;

    uint64_t empty_list_since_us;
    uint64_t detail_missing_since_us;
    uint16_t detail_missing_index;
    uint8_t detail_missing_has_index;
    uint64_t ending_since_us;
    uint64_t rerouting_since_us;

    route_store route;
    maneuver_store maneuvers[FBP1_MAX_MANEUVERS];
    uint8_t maneuver_count;
    lane_store lane;
    display_record last_good;
    display_record last_emitted;
};

static uint16_t read_u16_be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t read_u32_be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static uint64_t read_u64_be(const uint8_t *p)
{
    return ((uint64_t)read_u32_be(p) << 32) | (uint64_t)read_u32_be(p + 4);
}

static int read_u8(const uint8_t *value, uint16_t size, uint8_t *out)
{
    if (size != 1) {
        return 0;
    }
    *out = value[0];
    return 1;
}

static int read_u16(const uint8_t *value, uint16_t size, uint16_t *out)
{
    if (size != 2) {
        return 0;
    }
    *out = read_u16_be(value);
    return 1;
}

static int read_u32(const uint8_t *value, uint16_t size, uint32_t *out)
{
    if (size != 4) {
        return 0;
    }
    *out = read_u32_be(value);
    return 1;
}

static int read_u64(const uint8_t *value, uint16_t size, uint64_t *out)
{
    if (size != 8) {
        return 0;
    }
    *out = read_u64_be(value);
    return 1;
}

static fbp1_status store_text(
    text_store *store,
    const uint8_t *value,
    uint16_t size
)
{
    if (store == NULL || (size != 0 && value == NULL)) {
        return FBP1_ERR_BAD_TLV;
    }
    if (size > FBP1_MAX_TEXT_SIZE) {
        return FBP1_ERR_FIELD_TOO_LARGE;
    }
    if (!fbp1_utf8_validate(value, size)) {
        return FBP1_ERR_BAD_TLV;
    }
    if (size != 0) {
        memcpy(store->data, value, size);
    }
    store->data[size] = '\0';
    store->size = size;
    store->present = 1;
    return FBP1_OK;
}

static int text_nonempty(const text_store *text)
{
    return text->present && text->size != 0;
}

static int text_equal(const text_store *a, const text_store *b)
{
    return a->present == b->present &&
           a->size == b->size &&
           (a->size == 0 || memcmp(a->data, b->data, a->size) == 0);
}

static int maneuver_type_supported(uint8_t type)
{
    switch (type) {
    case 0:
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
    case 12:
    case 13:
    case 14:
    case 18:
    case 19:
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
    case 47:
    case 48:
    case 49:
    case 50:
    case 51:
    case 52:
    case 53:
        return 1;
    default:
        return type >= 28 && type <= 46;
    }
}

static maneuver_store *find_maneuver(fbp1_core *core, uint16_t index)
{
    uint8_t i;

    for (i = 0; i < FBP1_MAX_MANEUVERS; i++) {
        if (core->maneuvers[i].used && core->maneuvers[i].index == index) {
            return &core->maneuvers[i];
        }
    }
    return NULL;
}

static int maneuver_is_current(const fbp1_core *core, uint16_t index)
{
    uint8_t i;
    if (!core->route.has_current_list) {
        return 0;
    }
    for (i = 0; i < core->route.current_list_count; i++) {
        if (core->route.current_list[i] == index) {
            return 1;
        }
    }
    return 0;
}

static maneuver_store *allocate_maneuver(
    fbp1_core *core,
    uint16_t index,
    uint64_t now_us
)
{
    uint8_t i;
    maneuver_store *victim = NULL;
    uint64_t oldest_seen = UINT64_MAX;
    maneuver_store *record = find_maneuver(core, index);

    if (record != NULL) {
        return record;
    }
    for (i = 0; i < FBP1_MAX_MANEUVERS; i++) {
        if (!core->maneuvers[i].used) {
            record = &core->maneuvers[i];
            memset(record, 0, sizeof(*record));
            record->used = 1;
            record->index = index;
            core->maneuver_count++;
            return record;
        }
    }

    /*
     * Apple numbers maneuvers monotonically and publishes a future window.
     * A fixed cache must therefore evict old entries. Preserve every index in
     * the current list, then replace the least-recently-seen remaining entry.
     */
    for (i = 0; i < FBP1_MAX_MANEUVERS; i++) {
        record = &core->maneuvers[i];
        if (!record->used || maneuver_is_current(core, record->index)) {
            continue;
        }
        if (victim == NULL || record->last_seen_us < oldest_seen) {
            victim = record;
            oldest_seen = record->last_seen_us;
        }
    }
    if (victim == NULL) {
        /*
         * FBP1_MAX_CURRENT_LIST is smaller than FBP1_MAX_MANEUVERS, so this is
         * a defensive fallback only.
         */
        victim = &core->maneuvers[0];
        for (i = 1; i < FBP1_MAX_MANEUVERS; i++) {
            if (core->maneuvers[i].last_seen_us <
                victim->last_seen_us) {
                victim = &core->maneuvers[i];
            }
        }
    }
    memset(victim, 0, sizeof(*victim));
    victim->used = 1;
    victim->last_seen_us = now_us;
    victim->index = index;
    return victim;
}

static void clear_session_data(fbp1_core *core)
{
    memset(&core->route, 0, sizeof(core->route));
    memset(core->maneuvers, 0, sizeof(core->maneuvers));
    memset(&core->lane, 0, sizeof(core->lane));
    memset(&core->last_good, 0, sizeof(core->last_good));
    core->maneuver_count = 0;
    core->have_last_good = 0;
    core->last_route_update_us = 0;
    core->empty_list_since_us = 0;
    core->detail_missing_since_us = 0;
    core->detail_missing_has_index = 0;
    core->ending_since_us = 0;
    core->rerouting_since_us = 0;
}

static fbp1_status parse_route_snapshot(
    const fbp1_frame_info *info,
    route_store *out
)
{
    fbp1_tlv_iter iter;
    uint16_t id;
    const uint8_t *value;
    uint16_t size;
    route_store parsed;

    memset(&parsed, 0, sizeof(parsed));
    parsed.received = 1;
    fbp1_tlv_iter_init(&iter, info->payload, info->payload_len);
    while (1) {
        fbp1_status status = fbp1_tlv_iter_next(&iter, &id, &value, &size);
        if (status != FBP1_OK) {
            return status;
        }
        if (id == 0) {
            break;
        }
        switch (id) {
        case 1:
            if (!read_u8(value, size, &parsed.raw_state)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_raw_state = 1;
            break;
        case 2:
            if (store_text(&parsed.current_road, value, size) != FBP1_OK) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 3:
            if (store_text(&parsed.destination, value, size) != FBP1_OK) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 4:
            if (!read_u32(value, size, &parsed.remaining_distance_m)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_remaining_distance = 1;
            break;
        case 5:
            if (!read_u64(value, size, &parsed.remaining_time_s)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_remaining_time = 1;
            break;
        case 6:
            if (!read_u32(value, size, &parsed.distance_m)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_distance = 1;
            break;
        case 7:
            if ((size & 1u) != 0 || size / 2u > FBP1_MAX_CURRENT_LIST) {
                return FBP1_ERR_FIELD_TOO_LARGE;
            }
            parsed.current_list_count = (uint8_t)(size / 2u);
            parsed.has_current_list = 1;
            for (uint16_t i = 0; i < parsed.current_list_count; i++) {
                parsed.current_list[i] = read_u16_be(value + (size_t)i * 2u);
            }
            break;
        case 8:
            if (store_text(&parsed.source_name, value, size) != FBP1_OK) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 9:
            if (!read_u8(value, size, &parsed.source_hint) ||
                parsed.source_hint > FBP1_SOURCE_GOOGLE) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 10:
            /* Route identifier is diagnostic and not retained by v1 core. */
            if (size != 8) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 11:
            if (!read_u64(value, size, &parsed.eta_epoch_s)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_eta = 1;
            break;
        case 12:
            if (!read_u32(value, size, &parsed.evidence)) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 13:
            if (!read_u8(value, size, &parsed.distance_display_units)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_distance_display_units = 1;
            break;
        case 14:
            if (store_text(&parsed.distance_display, value, size) != FBP1_OK) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        default:
            break;
        }
    }
    *out = parsed;
    return FBP1_OK;
}

static fbp1_status parse_maneuver(
    const fbp1_frame_info *info,
    uint16_t *out_index,
    maneuver_store *out
)
{
    fbp1_tlv_iter iter;
    uint16_t id;
    const uint8_t *value;
    uint16_t size;
    uint8_t has_index = 0;
    uint32_t declared_presence = 0;
    int has_declared_presence = 0;
    maneuver_store parsed;

    memset(&parsed, 0, sizeof(parsed));
    parsed.used = 1;
    parsed.driving_side = FBP1_DRIVE_UNKNOWN;
    parsed.junction_type = FBP1_JUNCTION_UNKNOWN;
    fbp1_tlv_iter_init(&iter, info->payload, info->payload_len);
    while (1) {
        fbp1_status status = fbp1_tlv_iter_next(&iter, &id, &value, &size);
        if (status != FBP1_OK) {
            return status;
        }
        if (id == 0) {
            break;
        }
        switch (id) {
        case 1:
            if (!read_u16(value, size, &parsed.index)) {
                return FBP1_ERR_BAD_TLV;
            }
            has_index = 1;
            break;
        case 2:
            if (!read_u8(value, size, &parsed.type)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_type = 1;
            break;
        case 3:
            if (!read_u8(value, size, &parsed.driving_side) ||
                (parsed.driving_side > FBP1_DRIVE_LHT &&
                 parsed.driving_side != FBP1_DRIVE_UNKNOWN)) {
                return FBP1_ERR_BAD_TLV;
            }
            break;
        case 4:
            if (store_text(&parsed.after_road, value, size) != FBP1_OK) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.presence |= FBP1_MANEUVER_HAS_AFTER_ROAD;
            break;
        case 5:
            if (store_text(&parsed.instruction, value, size) != FBP1_OK) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.presence |= FBP1_MANEUVER_HAS_INSTRUCTION;
            break;
        case 6:
            if (!read_u8(value, size, &parsed.junction_type)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.presence |= FBP1_MANEUVER_HAS_JUNCTION;
            break;
        case 7:
            if (size != 2) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.exit_angle_deg = (int16_t)read_u16_be(value);
            parsed.has_exit_angle = 1;
            parsed.presence |= FBP1_MANEUVER_HAS_EXIT_ANGLE;
            break;
        case 8:
            if ((size & 1u) != 0 ||
                size / 2u > FBP1_MAX_JUNCTION_ANGLES) {
                return FBP1_ERR_FIELD_TOO_LARGE;
            }
            parsed.junction_angle_count = (uint8_t)(size / 2u);
            for (uint16_t i = 0; i < parsed.junction_angle_count; i++) {
                parsed.junction_angles[i] =
                    (int16_t)read_u16_be(value + (size_t)i * 2u);
            }
            parsed.presence |= FBP1_MANEUVER_HAS_ANGLES;
            break;
        case 9:
            if (!read_u16(value, size, &parsed.exit_number)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_exit_number = 1;
            parsed.presence |= FBP1_MANEUVER_HAS_EXIT_NUMBER;
            break;
        case 10:
            if (!read_u32(value, size, &declared_presence)) {
                return FBP1_ERR_BAD_TLV;
            }
            has_declared_presence = 1;
            break;
        default:
            break;
        }
    }
    if (!has_index || !parsed.has_type) {
        return FBP1_ERR_BAD_TLV;
    }
    if (has_declared_presence) {
        if ((declared_presence & ~parsed.presence) != 0) {
            return FBP1_ERR_BAD_TLV;
        }
        parsed.presence = declared_presence | parsed.presence;
    }
    *out_index = parsed.index;
    *out = parsed;
    return FBP1_OK;
}

static fbp1_status parse_lane_snapshot(
    const fbp1_frame_info *info,
    lane_store *out
)
{
    fbp1_tlv_iter iter;
    uint16_t id;
    const uint8_t *value;
    uint16_t size;
    lane_store parsed;
    int has_count = 0;
    int has_showing = 0;

    memset(&parsed, 0, sizeof(parsed));
    parsed.received = 1;
    fbp1_tlv_iter_init(&iter, info->payload, info->payload_len);
    while (1) {
        fbp1_status status = fbp1_tlv_iter_next(&iter, &id, &value, &size);
        if (status != FBP1_OK) {
            return status;
        }
        if (id == 0) {
            break;
        }
        switch (id) {
        case 1:
            if (!read_u16(value, size, &parsed.group)) {
                return FBP1_ERR_BAD_TLV;
            }
            parsed.has_group = 1;
            break;
        case 2:
            if (!read_u8(value, size, &parsed.count) ||
                parsed.count > FBP1_MAX_LANES) {
                return FBP1_ERR_FIELD_TOO_LARGE;
            }
            has_count = 1;
            break;
        case 3:
            if (!read_u8(value, size, &parsed.showing) || parsed.showing > 1) {
                return FBP1_ERR_BAD_TLV;
            }
            has_showing = 1;
            break;
        case 4: {
            uint8_t i;
            if (!has_count || size != (uint16_t)parsed.count * 4u) {
                return FBP1_ERR_BAD_TLV;
            }
            for (i = 0; i < parsed.count; i++) {
                parsed.lanes[i].direction_mask =
                    read_u16_be(value + (size_t)i * 4u);
                parsed.lanes[i].status = value[(size_t)i * 4u + 2u];
                parsed.lanes[i].reserved = value[(size_t)i * 4u + 3u];
            }
            break;
        }
        default:
            break;
        }
    }
    if (!has_count || !has_showing) {
        return FBP1_ERR_BAD_TLV;
    }
    *out = parsed;
    return FBP1_OK;
}

static int accept_sequence(fbp1_core *core, uint64_t sequence)
{
    if (core->have_sequence && sequence <= core->last_sequence) {
        return 0;
    }
    core->last_sequence = sequence;
    core->have_sequence = 1;
    return 1;
}

static uint8_t route_state(const fbp1_core *core)
{
    return core->route.raw_state;
}

static int route_is_ending(uint8_t state)
{
    return state == 0 || state == 2;
}

static void update_timer(uint64_t *since, int active, uint64_t now_us)
{
    if (!active) {
        *since = 0;
    } else if (*since == 0) {
        *since = now_us;
    }
}

static void update_detail_timer(
    fbp1_core *core,
    int active,
    uint16_t index,
    uint64_t now_us
)
{
    if (!active) {
        core->detail_missing_since_us = 0;
        core->detail_missing_has_index = 0;
        return;
    }
    if (core->detail_missing_since_us == 0 ||
        !core->detail_missing_has_index ||
        core->detail_missing_index != index) {
        core->detail_missing_since_us = now_us;
        core->detail_missing_index = index;
        core->detail_missing_has_index = 1;
    }
}

static int elapsed_at_least(uint64_t now_us, uint64_t since_us, uint64_t limit_us)
{
    return since_us != 0 && now_us >= since_us && now_us - since_us >= limit_us;
}

static uint32_t microseconds_to_milliseconds(uint64_t value)
{
    uint64_t quotient = 0;
    uint64_t remainder = 0;
    int bit;

    for (bit = 63; bit >= 0; bit--) {
        remainder = (remainder << 1) | ((value >> bit) & 1u);
        if (remainder >= 1000u) {
            remainder -= 1000u;
            quotient |= (uint64_t)1u << bit;
        }
    }
    return quotient > UINT32_MAX ? UINT32_MAX : (uint32_t)quotient;
}

static void assign_text_store(text_store *out, const text_store *source)
{
    *out = *source;
}

static void blank_display(display_record *record)
{
    memset(record, 0, sizeof(*record));
    record->valid = 1;
}

static void build_active_display(
    fbp1_core *core,
    const maneuver_store *maneuver,
    uint64_t now_us,
    display_record *record
)
{
    uint32_t age_us;
    const text_store *road = NULL;

    blank_display(record);
    record->state = FBP1_STATE_ACTIVE;
    record->reason = FBP1_REASON_ROUTE_ACTIVE;
    record->generation = core->generation;
    record->current_index = maneuver->index;
    record->maneuver_type = maneuver->type;
    record->driving_side = maneuver->driving_side;
    record->junction_type = maneuver->junction_type;
    record->exit_angle_deg = maneuver->exit_angle_deg;
    record->distance_m = core->route.distance_m;
    record->remaining_distance_m = core->route.remaining_distance_m;
    record->remaining_time_s = core->route.remaining_time_s;
    record->arrival_epoch_s = core->route.eta_epoch_s;
    record->route_state_raw = core->route.raw_state;
    record->source_kind = core->route.source_hint;
    record->distance_display_units = core->route.distance_display_units;
    record->flags = FBP1_DISPLAY_DISTANCE_VALID | FBP1_DISPLAY_TYPE_KNOWN;

    if (text_nonempty(&maneuver->after_road)) {
        road = &maneuver->after_road;
        record->road_source = FBP1_ROAD_AFTER_MANEUVER;
    } else if (text_nonempty(&core->route.current_road)) {
        road = &core->route.current_road;
        record->road_source = FBP1_ROAD_CURRENT;
        record->flags |= FBP1_DISPLAY_ROAD_FALLBACK;
    } else if (text_nonempty(&maneuver->instruction)) {
        road = &maneuver->instruction;
        record->road_source = FBP1_ROAD_INSTRUCTION;
        record->flags |= FBP1_DISPLAY_ROAD_FALLBACK;
    }
    if (road != NULL) {
        assign_text_store(&record->road, road);
    }
    if (maneuver->instruction.present) {
        assign_text_store(&record->instruction, &maneuver->instruction);
    }
    if (core->route.destination.present) {
        assign_text_store(&record->destination, &core->route.destination);
    }
    if (core->route.distance_display.present) {
        assign_text_store(&record->distance_display,
                          &core->route.distance_display);
    }
    if (maneuver->has_exit_angle) {
        record->flags |= FBP1_DISPLAY_JUNCTION_ANGLE;
    }
    if (core->route.has_remaining_distance && core->route.has_remaining_time) {
        record->flags |= FBP1_DISPLAY_TRIP_VALID;
    }
    if (core->route.has_eta) {
        record->flags |= FBP1_DISPLAY_ETA_VALID;
    }
    if (core->lane.received && core->lane.showing && core->lane.count != 0) {
        record->lane_count = core->lane.count;
        memcpy(record->lanes, core->lane.lanes,
               sizeof(record->lanes[0]) * core->lane.count);
        record->flags |= FBP1_DISPLAY_LANE_AVAILABLE;
    }

    if (core->last_route_update_us != 0 && now_us >= core->last_route_update_us) {
        age_us = microseconds_to_milliseconds(
            now_us - core->last_route_update_us);
    } else {
        age_us = 0;
    }
    record->input_age_ms = age_us;
}

static void build_display(
    fbp1_core *core,
    uint8_t state,
    uint8_t reason,
    const maneuver_store *maneuver,
    uint64_t now_us,
    display_record *record
)
{
    if (state == FBP1_STATE_ACTIVE && maneuver != NULL) {
        build_active_display(core, maneuver, now_us, record);
        core->last_good = *record;
        core->have_last_good = 1;
        return;
    }
    if ((state == FBP1_STATE_HOLD ||
         state == FBP1_STATE_REROUTING ||
         state == FBP1_STATE_ENDING) &&
        core->have_last_good) {
        *record = core->last_good;
    } else {
        blank_display(record);
    }
    if (state == FBP1_STATE_IDLE || state == FBP1_STATE_DEGRADED) {
        core->have_last_good = 0;
        memset(&core->last_good, 0, sizeof(core->last_good));
    }
    record->valid = 1;
    record->state = state;
    record->reason = reason;
    record->generation = core->generation;
    if (core->last_route_update_us != 0 && now_us >= core->last_route_update_us) {
        record->input_age_ms = microseconds_to_milliseconds(
            now_us - core->last_route_update_us);
    }
}

static int records_equal(const display_record *a, const display_record *b)
{
    return a->state == b->state &&
           a->reason == b->reason &&
           a->road_source == b->road_source &&
           a->driving_side == b->driving_side &&
           a->junction_type == b->junction_type &&
           a->route_state_raw == b->route_state_raw &&
           a->lane_count == b->lane_count &&
           a->source_kind == b->source_kind &&
           a->distance_display_units == b->distance_display_units &&
           a->generation == b->generation &&
           a->current_index == b->current_index &&
           a->maneuver_type == b->maneuver_type &&
           a->exit_angle_deg == b->exit_angle_deg &&
           a->distance_m == b->distance_m &&
           a->remaining_distance_m == b->remaining_distance_m &&
           a->remaining_time_s == b->remaining_time_s &&
           a->arrival_epoch_s == b->arrival_epoch_s &&
           a->flags == b->flags &&
           memcmp(a->lanes, b->lanes, sizeof(a->lanes)) == 0 &&
           text_equal(&a->road, &b->road) &&
           text_equal(&a->instruction, &b->instruction) &&
           text_equal(&a->destination, &b->destination) &&
           text_equal(&a->distance_display, &b->distance_display);
}

static void fill_snapshot_view(
    const display_record *record,
    fbp1_display_snapshot *view
)
{
    memset(view, 0, sizeof(*view));
    view->state = record->state;
    view->reason = record->reason;
    view->road_source = record->road_source;
    view->driving_side = record->driving_side;
    view->junction_type = record->junction_type;
    view->route_state_raw = record->route_state_raw;
    view->lane_count = record->lane_count;
    view->distance_display_units = record->distance_display_units;
    view->generation = record->generation;
    view->current_index = record->current_index;
    view->maneuver_type = record->maneuver_type;
    view->source_kind = record->source_kind;
    view->exit_angle_deg = record->exit_angle_deg;
    view->distance_m = record->distance_m;
    view->remaining_distance_m = record->remaining_distance_m;
    view->remaining_time_s = record->remaining_time_s;
    view->arrival_epoch_s = record->arrival_epoch_s;
    view->input_age_ms = record->input_age_ms;
    view->flags = record->flags;
    memcpy(view->lanes, record->lanes, sizeof(view->lanes));
    view->road.data = record->road.data;
    view->road.size = record->road.size;
    view->instruction.data = record->instruction.data;
    view->instruction.size = record->instruction.size;
    view->destination.data = record->destination.data;
    view->destination.size = record->destination.size;
    view->distance_display.data = record->distance_display.data;
    view->distance_display.size = record->distance_display.size;
}

static void emit_display(fbp1_core *core, const display_record *record)
{
    fbp1_display_snapshot view;
    int changed = !core->have_last_emitted ||
                  !records_equal(&core->last_emitted, record);

    if (core->batch_depth != 0) {
        return;
    }
    if (!changed && record->state != FBP1_STATE_ACTIVE) {
        core->last_emitted.input_age_ms = record->input_age_ms;
        return;
    }
    core->last_emitted = *record;
    core->have_last_emitted = 1;
    if (core->sink == NULL) {
        return;
    }
    fill_snapshot_view(&core->last_emitted, &view);
    core->sink(&view, core->sink_user_data);
}

static void rebuild_display(fbp1_core *core, uint64_t now_us)
{
    uint8_t state = FBP1_STATE_IDLE;
    uint8_t reason = FBP1_REASON_NONE;
    uint8_t raw_state = 0;
    uint16_t current_index = 0;
    maneuver_store *maneuver = NULL;
    int empty_condition = 0;
    int detail_condition = 0;
    int distance_condition = 0;
    int type_condition = 0;
    display_record record;

    if (!core->session_active) {
        state = FBP1_STATE_IDLE;
        reason = core->received_any
                     ? FBP1_REASON_DISCONNECTED
                     : FBP1_REASON_NONE;
    } else if (!core->route.received) {
        state = FBP1_STATE_IDLE;
        reason = FBP1_REASON_NONE;
    } else if (elapsed_at_least(now_us, core->last_route_update_us,
                                FBP1_ROUTE_STALE_US)) {
        state = FBP1_STATE_DEGRADED;
        reason = FBP1_REASON_STALE;
    } else if (core->received_heartbeat &&
               elapsed_at_least(now_us, core->last_heartbeat_us,
                                FBP1_HEARTBEAT_STALE_US)) {
        state = FBP1_STATE_DEGRADED;
        reason = FBP1_REASON_STALE;
    } else if (core->received_any &&
               elapsed_at_least(now_us, core->last_any_input_us,
                                FBP1_INPUT_IDLE_US)) {
        state = FBP1_STATE_IDLE;
        reason = FBP1_REASON_DISCONNECTED;
    } else if (!core->route.has_raw_state) {
        state = FBP1_STATE_HOLD;
        reason = FBP1_REASON_ROUTE_UNKNOWN;
    } else {
        raw_state = route_state(core);
        if (route_is_ending(raw_state)) {
            update_timer(&core->ending_since_us, 1, now_us);
            if (elapsed_at_least(now_us, core->ending_since_us,
                                 FBP1_ENDING_HOLD_US)) {
                state = FBP1_STATE_IDLE;
                reason = FBP1_REASON_ROUTE_ENDED;
            } else {
                state = FBP1_STATE_ENDING;
                reason = FBP1_REASON_ROUTE_ENDING;
            }
        } else {
            core->ending_since_us = 0;
        }

        if (raw_state == 5) {
            update_timer(&core->rerouting_since_us, 1, now_us);
            if (elapsed_at_least(now_us, core->rerouting_since_us,
                                 FBP1_REROUTING_MAX_US)) {
                state = FBP1_STATE_DEGRADED;
                reason = FBP1_REASON_REROUTING;
            } else if (!route_is_ending(raw_state)) {
                state = FBP1_STATE_REROUTING;
                reason = FBP1_REASON_REROUTING;
            }
        } else {
            core->rerouting_since_us = 0;
        }

        if ((raw_state == 1 || raw_state == 6) &&
            !route_is_ending(raw_state) && raw_state != 5) {
            if (!core->route.has_current_list ||
                core->route.current_list_count == 0) {
                state = FBP1_STATE_HOLD;
                reason = FBP1_REASON_EMPTY_LIST;
                empty_condition = 1;
            } else {
                current_index = core->route.current_list[0];
                maneuver = find_maneuver(core, current_index);
                if (maneuver == NULL) {
                    state = FBP1_STATE_HOLD;
                    reason = FBP1_REASON_CURRENT_MISSING;
                    detail_condition = 1;
                } else if (!maneuver->has_type) {
                    state = FBP1_STATE_HOLD;
                    reason = FBP1_REASON_DETAIL_MISSING;
                    detail_condition = 1;
                } else if (!maneuver_type_supported(maneuver->type)) {
                    state = FBP1_STATE_HOLD;
                    reason = FBP1_REASON_UNKNOWN_TYPE;
                    type_condition = 1;
                } else if (!core->route.has_distance) {
                    state = FBP1_STATE_HOLD;
                    reason = FBP1_REASON_DISTANCE_MISSING;
                    distance_condition = 1;
                } else if (core->route.distance_m > FBP1_MAX_DISTANCE_M) {
                    state = FBP1_STATE_HOLD;
                    reason = FBP1_REASON_DISTANCE_MISSING;
                    distance_condition = 1;
                } else if (!text_nonempty(&maneuver->after_road) &&
                           !text_nonempty(&core->route.current_road) &&
                           !text_nonempty(&maneuver->instruction)) {
                    state = FBP1_STATE_HOLD;
                    reason = FBP1_REASON_DETAIL_MISSING;
                    detail_condition = 1;
                } else {
                    state = FBP1_STATE_ACTIVE;
                    reason = FBP1_REASON_ROUTE_ACTIVE;
                }
            }
        } else if (raw_state == 3 || raw_state == 4) {
            state = FBP1_STATE_HOLD;
            reason = FBP1_REASON_ROUTE_UNKNOWN;
        } else if (raw_state != 0 && raw_state != 1 && raw_state != 2 &&
                   raw_state != 5 && raw_state != 6) {
            state = FBP1_STATE_HOLD;
            reason = FBP1_REASON_ROUTE_UNKNOWN;
        }
    }

    update_timer(&core->empty_list_since_us, empty_condition, now_us);
    if (distance_condition || type_condition) {
        detail_condition = 1;
    }
    update_detail_timer(core, detail_condition, current_index, now_us);
    if (empty_condition &&
        elapsed_at_least(now_us, core->empty_list_since_us,
                         FBP1_EMPTY_LIST_HOLD_US)) {
        state = FBP1_STATE_DEGRADED;
        reason = FBP1_REASON_EMPTY_LIST;
    }
    if (detail_condition &&
        elapsed_at_least(now_us, core->detail_missing_since_us,
                         FBP1_DETAIL_HOLD_US)) {
        state = FBP1_STATE_DEGRADED;
        reason = type_condition
                     ? FBP1_REASON_UNKNOWN_TYPE
                     : (distance_condition
                            ? FBP1_REASON_DISTANCE_MISSING
                            : reason);
    }

    build_display(core, state, reason, state == FBP1_STATE_ACTIVE
                                           ? maneuver
                                           : NULL,
                  now_us, &record);
    emit_display(core, &record);
}

fbp1_status fbp1_core_create(
    fbp1_core **out_core,
    fbp1_snapshot_sink snapshot_sink,
    void *user_data
)
{
    fbp1_core *core;

    if (out_core == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    *out_core = NULL;
    core = (fbp1_core *)calloc(1, sizeof(*core));
    if (core == NULL) {
        return FBP1_ERR_BACKPRESSURE;
    }
    core->sink = snapshot_sink;
    core->sink_user_data = user_data;
    core->profile = FBP1_PROFILE_RAW_DEFAULT;
    *out_core = core;
    return FBP1_OK;
}

fbp1_status fbp1_core_ingest(
    fbp1_core *core,
    const uint8_t *frame,
    size_t frame_size,
    uint64_t now_us
)
{
    fbp1_frame_info info;
    fbp1_status status;

    if (core == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    status = fbp1_frame_validate(frame, frame_size, &info);
    if (status != FBP1_OK) {
        return status;
    }

    if (info.message_type == FBP1_MSG_SESSION_RESET) {
        if (core->have_generation && info.generation <= core->generation) {
            return FBP1_ERR_STALE_GENERATION;
        }
        clear_session_data(core);
        core->generation = info.generation;
        core->have_generation = 1;
        core->session_active = 1;
        core->last_sequence = info.seq;
        core->have_sequence = 1;
        core->last_any_input_us = now_us;
        core->received_any = 1;
        core->received_heartbeat = 0;
        core->last_heartbeat_us = 0;
        rebuild_display(core, now_us);
        return FBP1_OK;
    }

    if (info.message_type == FBP1_MSG_HELLO) {
        fbp1_tlv_iter iter;
        uint16_t id;
        const uint8_t *value;
        uint16_t size;

        if (core->session_active && info.generation != core->generation) {
            return FBP1_ERR_STALE_GENERATION;
        }
        if (!accept_sequence(core, info.seq)) {
            return FBP1_ERR_OLD_SEQUENCE;
        }
        fbp1_tlv_iter_init(&iter, info.payload, info.payload_len);
        while (1) {
            status = fbp1_tlv_iter_next(&iter, &id, &value, &size);
            if (status != FBP1_OK) {
                return status;
            }
            if (id == 0) {
                break;
            }
            if (id == 1) {
                uint8_t profile;
                if (!read_u8(value, size, &profile) ||
                    profile < FBP1_PROFILE_RAW_DEFAULT ||
                    profile > FBP1_PROFILE_SYNTHETIC) {
                    return FBP1_ERR_BAD_TLV;
                }
                core->profile = profile;
            } else if (id == 5) {
                uint8_t capacity;
                if (!read_u8(value, size, &capacity) ||
                    capacity > FBP1_MAX_MANEUVERS) {
                    return FBP1_ERR_FIELD_TOO_LARGE;
                }
            }
        }
        core->last_any_input_us = now_us;
        core->received_any = 1;
        return FBP1_OK;
    }

    if (!core->session_active || info.generation != core->generation) {
        return FBP1_ERR_STALE_GENERATION;
    }
    if (!accept_sequence(core, info.seq)) {
        return FBP1_ERR_OLD_SEQUENCE;
    }

    switch (info.message_type) {
    case FBP1_MSG_HEARTBEAT:
        core->last_heartbeat_us = now_us;
        core->received_heartbeat = 1;
        core->last_any_input_us = now_us;
        core->received_any = 1;
        rebuild_display(core, now_us);
        return FBP1_OK;
    case FBP1_MSG_ROUTE_SNAPSHOT: {
        route_store parsed;
        status = parse_route_snapshot(&info, &parsed);
        if (status != FBP1_OK) {
            return status;
        }
        core->route = parsed;
        core->last_route_update_us = now_us;
        core->last_any_input_us = now_us;
        core->received_any = 1;
        rebuild_display(core, now_us);
        return FBP1_OK;
    }
    case FBP1_MSG_MANEUVER_UPSERT: {
        maneuver_store parsed;
        maneuver_store *record;
        uint16_t index;
        status = parse_maneuver(&info, &index, &parsed);
        if (status != FBP1_OK) {
            return status;
        }
        record = allocate_maneuver(core, index, now_us);
        if (record == NULL) {
            return FBP1_ERR_BACKPRESSURE;
        }
        *record = parsed;
        record->last_seen_us = now_us;
        core->last_any_input_us = now_us;
        core->received_any = 1;
        rebuild_display(core, now_us);
        return FBP1_OK;
    }
    case FBP1_MSG_LANE_SNAPSHOT: {
        lane_store parsed;
        status = parse_lane_snapshot(&info, &parsed);
        if (status != FBP1_OK) {
            return status;
        }
        core->lane = parsed;
        core->last_any_input_us = now_us;
        core->received_any = 1;
        rebuild_display(core, now_us);
        return FBP1_OK;
    }
    case FBP1_MSG_SESSION_END:
        clear_session_data(core);
        core->session_active = 0;
        core->generation = info.generation;
        core->last_any_input_us = now_us;
        core->received_any = 1;
        rebuild_display(core, now_us);
        return FBP1_OK;
    default:
        if (info.flags & FBP1_FLAG_CRITICAL) {
            return FBP1_ERR_UNSUPPORTED_CRITICAL;
        }
        core->last_any_input_us = now_us;
        core->received_any = 1;
        rebuild_display(core, now_us);
        return FBP1_OK;
    }
}

fbp1_status fbp1_core_tick(fbp1_core *core, uint64_t now_us)
{
    if (core == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    rebuild_display(core, now_us);
    return FBP1_OK;
}

fbp1_status fbp1_core_begin_batch(fbp1_core *core)
{
    if (core == NULL || core->batch_depth == UINT16_MAX) {
        return FBP1_ERR_INTERNAL;
    }
    core->batch_depth++;
    return FBP1_OK;
}

fbp1_status fbp1_core_commit_batch(fbp1_core *core, uint64_t now_us)
{
    if (core == NULL || core->batch_depth == 0) {
        return FBP1_ERR_INTERNAL;
    }
    core->batch_depth--;
    if (core->batch_depth == 0) {
        rebuild_display(core, now_us);
    }
    return FBP1_OK;
}

void fbp1_core_destroy(fbp1_core *core)
{
    free(core);
}
