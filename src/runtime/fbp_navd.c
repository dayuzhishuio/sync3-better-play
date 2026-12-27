#include "fbp_ford.h"
#include "fbp_protocol_v1.h"
#include "fbp_pps.h"
#include "fbp_apple.h"
#ifdef FBP_FOCUS_JX7T
#include "focus_projection_gate.h"
#endif

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

extern int open(const char *path, int flags, ...) __asm__("open");
extern int read(int fd, void *buffer, unsigned int size) __asm__("read");
extern int close(int fd) __asm__("close");
extern int write(int fd, const void *buffer, unsigned int size) __asm__("write");
extern int unlink(const char *path) __asm__("unlink");
extern int kill(int pid, int signal) __asm__("kill");
extern int getpid(void) __asm__("getpid");
extern int readlink(const char *path, char *buffer, size_t size)
    __asm__("readlink");
extern int usleep(unsigned int microseconds) __asm__("usleep");
extern void *fbp_host_open_sender(const char *queue_name)
    __asm__("fbp_host_open_sender");
extern int fbp_host_send(
    void *handle,
    const char *tag,
    int message_id,
    int message_size,
    void *message
) __asm__("fbp_host_send");
typedef unsigned long fbp_pthread_t;
typedef union fbp_pthread_mutex {
    uint64_t align;
    uint8_t bytes[64];
} fbp_pthread_mutex;
extern int pthread_create(
    fbp_pthread_t *thread,
    const void *attributes,
    void *(*start_routine)(void *),
    void *argument
) __asm__("pthread_create");
extern int pthread_mutex_init(
    fbp_pthread_mutex *mutex,
    const void *attributes
) __asm__("pthread_mutex_init");
extern int pthread_mutex_lock(fbp_pthread_mutex *mutex)
    __asm__("pthread_mutex_lock");
extern int pthread_mutex_unlock(fbp_pthread_mutex *mutex)
    __asm__("pthread_mutex_unlock");

#define PPS_DIR "/pps/services/multimedia/ipod-cp/"
#define APPLE_DELTA_NAME "guidance_maneuver?wait,delta"
#define PROFILE_PATH FBP_STATE_DIR "profile"
#define FBP_STATE_DIR "/fs/rwdata/fbp/"
#define LOCK_PATH FBP_STATE_DIR "navd.lock"
#define TRACE_PATH FBP_STATE_DIR "trace.log"
#define APPLE_DELTA_TRACE_PATH FBP_STATE_DIR "apple-delta.log"
#define PPS_BUFFER_SIZE 16385u
#define TRACE_LIMIT_BYTES 8388608u
#define APPLE_DELTA_TRACE_LIMIT_BYTES 2097152u
#define HEAP_SIZE 262144u
#define O_RDONLY 0
#define O_WRONLY 1
#define O_NONBLOCK 0x0080
#define O_CREAT 0x0100
#define O_TRUNC 0x0200

#define FBP_SENDER_TAG "7a1f4c8e2d9046b3a5f1e7c9d0b2468a"

static uint8_t g_heap[HEAP_SIZE] __attribute__((aligned(8)));
static size_t g_heap_used;
static int g_trace_fd = -1;
static size_t g_trace_bytes;
static void *g_sender;
static fbp_ford_output *g_output;
static uint64_t g_now_us;
static uint64_t g_now_ms;
static fbp1_status g_output_status;
static int g_profile_apple;
static fbp_apple_cache g_apple_cache;
static fbp_pthread_mutex g_apple_cache_mutex;
static fbp_pthread_t g_apple_delta_thread;
static uint64_t g_apple_identifier;
static int g_apple_have_identifier;
static int g_apple_route_baselined;
static int g_apple_last_state = -1;
static char g_apple_last_destination[FBP1_MAX_TEXT_SIZE + 1u];

#ifdef FBP_FOCUS_JX7T
static void trace_prefix(const char *message);

static void focus_gate_trace(const char *text)
{
    trace_prefix(text);
}

static void focus_gate_tick(void)
{
    if (g_sender == (void *)0) {
        g_sender = fbp_host_open_sender("VS_CLUSTER_PROXY");
    }
    focus_projection_gate_tick(
        fbp_ford_output_is_active(g_output),
        g_now_us,
        g_sender,
        fbp_host_send,
        focus_gate_trace);
}
#endif

void *memcpy(void *destination, const void *source, size_t size)
{
    uint8_t *out = (uint8_t *)destination;
    const uint8_t *in = (const uint8_t *)source;
    size_t i;
    for (i = 0; i < size; i++) {
        out[i] = in[i];
    }
    return destination;
}

void *memset(void *destination, int value, size_t size)
{
    uint8_t *out = (uint8_t *)destination;
    size_t i;
    for (i = 0; i < size; i++) {
        out[i] = (uint8_t)value;
    }
    return destination;
}

int memcmp(const void *left, const void *right, size_t size)
{
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    size_t i;
    for (i = 0; i < size; i++) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}

size_t strlen(const char *text)
{
    size_t size = 0;
    while (text[size] != '\0') {
        size++;
    }
    return size;
}

int strcmp(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        left++;
        right++;
    }
    return (int)(uint8_t)*left - (int)(uint8_t)*right;
}

char *strcpy(char *destination, const char *source)
{
    char *out = destination;
    while ((*out++ = *source++) != '\0') {
    }
    return destination;
}

char *strchr(const char *text, int character)
{
    while (*text != '\0') {
        if (*text == (char)character) {
            return (char *)text;
        }
        text++;
    }
    return character == 0 ? (char *)text : (char *)0;
}

void *calloc(size_t count, size_t size)
{
    size_t total;
    void *result;

    if (count != 0 && size > SIZE_MAX / count) {
        return (void *)0;
    }
    total = count * size;
    total = (total + 7u) & ~(size_t)7u;
    if (total > HEAP_SIZE - g_heap_used) {
        return (void *)0;
    }
    result = g_heap + g_heap_used;
    g_heap_used += total;
    memset(result, 0, total);
    return result;
}

void free(void *pointer)
{
    (void)pointer;
}

static void append_text(char **cursor, const char *text)
{
    while (*text != '\0') {
        *(*cursor)++ = *text++;
    }
}

static void append_u64(char **cursor, uint64_t value)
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
            *(*cursor)++ = (char)('0' + digit);
            started = 1;
        }
    }
}

static void trace_prefix(const char *message)
{
    char line[256];
    char *cursor = line;

    if (g_trace_fd < 0 || g_trace_bytes >= TRACE_LIMIT_BYTES) {
        return;
    }
    append_u64(&cursor, g_now_ms);
    *cursor++ = ' ';
    append_text(&cursor, message);
    *cursor++ = '\n';
    if ((size_t)(cursor - line) <= TRACE_LIMIT_BYTES - g_trace_bytes) {
        int written = write(g_trace_fd, line, (unsigned int)(cursor - line));
        if (written > 0) {
            g_trace_bytes += (size_t)written;
        }
    }
}

static uint32_t read_u32_le(const uint8_t *value)
{
    return (uint32_t)value[0] |
           ((uint32_t)value[1] << 8) |
           ((uint32_t)value[2] << 16) |
           ((uint32_t)value[3] << 24);
}

static void trace_send(
    uint32_t subtype,
    const uint8_t *message,
    int rc
)
{
    char line[256];
    char *cursor = line;

    if (g_trace_fd < 0 || g_trace_bytes >= TRACE_LIMIT_BYTES) {
        return;
    }
    append_u64(&cursor, g_now_ms);
    append_text(&cursor, " tx sub=");
    append_u64(&cursor, subtype);
    append_text(&cursor, " rc=");
    append_u64(&cursor, (uint64_t)(rc < 0 ? -rc : rc));
    if (rc < 0) {
        append_text(&cursor, "(negative)");
    }
    if (subtype == FBP_FORD_SUB_ACTIVE) {
        append_text(&cursor, " active=");
        append_u64(&cursor, message[8]);
    } else if (subtype == FBP_FORD_SUB_DISTANCE) {
        append_text(&cursor, " distance=");
        append_u64(&cursor, read_u32_le(message + 8));
        append_text(&cursor, " element=");
        append_u64(&cursor, read_u32_le(message + 24));
    }
    *cursor++ = '\n';
    if ((size_t)(cursor - line) <= TRACE_LIMIT_BYTES - g_trace_bytes) {
        int written = write(g_trace_fd, line, (unsigned int)(cursor - line));
        if (written > 0) {
            g_trace_bytes += (size_t)written;
        }
    }
}

static void trace_apple_cache(uint16_t index, int hit)
{
    char line[128];
    char *cursor = line;

    if (g_trace_fd < 0 || g_trace_bytes >= TRACE_LIMIT_BYTES) {
        return;
    }
    append_u64(&cursor, g_now_ms);
    append_text(&cursor, hit ? " Apple cache hit index="
                             : " Apple cache miss index=");
    append_u64(&cursor, index);
    *cursor++ = '\n';
    if ((size_t)(cursor - line) <= TRACE_LIMIT_BYTES - g_trace_bytes) {
        int written = write(g_trace_fd, line, (unsigned int)(cursor - line));
        if (written > 0) {
            g_trace_bytes += (size_t)written;
        }
    }
}

static void trace_snapshot(const fbp1_display_snapshot *snapshot)
{
    char line[512];
    char *cursor = line;
    uint32_t i;
    uint32_t road_size;
    const uint8_t *road;

    if (g_trace_fd < 0 || g_trace_bytes >= TRACE_LIMIT_BYTES) {
        return;
    }
    append_u64(&cursor, g_now_ms);
    append_text(&cursor, " snapshot state=");
    append_u64(&cursor, snapshot->state);
    append_text(&cursor, " reason=");
    append_u64(&cursor, snapshot->reason);
    append_text(&cursor, " index=");
    append_u64(&cursor, snapshot->current_index);
    append_text(&cursor, " type=");
    append_u64(&cursor, snapshot->maneuver_type);
    append_text(&cursor, " distance=");
    append_u64(&cursor, snapshot->distance_m);
    append_text(&cursor, " road=");
    road = (const uint8_t *)snapshot->road.data;
    road_size = snapshot->road.size;
    if (road_size > 120u) {
        road_size = 120u;
    }
    for (i = 0; i < road_size; i++) {
        if (road[i] != '\r' && road[i] != '\n') {
            *cursor++ = (char)road[i];
        }
    }
    *cursor++ = '\n';
    if ((size_t)(cursor - line) <= TRACE_LIMIT_BYTES - g_trace_bytes) {
        int written = write(g_trace_fd, line, (unsigned int)(cursor - line));
        if (written > 0) {
            g_trace_bytes += (size_t)written;
        }
    }
}

static int path_join(char *output, size_t capacity, const char *left, const char *right)
{
    size_t left_size = strlen(left);
    size_t right_size = strlen(right);
    if (left_size + right_size + 1u > capacity) {
        return 0;
    }
    memcpy(output, left, left_size);
    memcpy(output + left_size, right, right_size + 1u);
    return 1;
}

static int read_object(const char *name, char *buffer, size_t capacity, size_t *out_size)
{
    char path[160];
    size_t used = 0;
    int fd;
    int overflow = 0;

    if (!path_join(path, sizeof(path), PPS_DIR, name)) {
        return 0;
    }
    fd = open(path, O_RDONLY | O_NONBLOCK, 0);
    if (fd < 0) {
        return 0;
    }
    while (used < capacity - 1u) {
        int count = read(fd, buffer + used, (unsigned int)(capacity - 1u - used));
        if (count <= 0) {
            break;
        }
        used += (size_t)count;
        if (used == capacity - 1u) {
            overflow = 1;
            break;
        }
    }
    close(fd);
    if (overflow) {
        return 0;
    }
    buffer[used] = '\0';
    *out_size = used;
    return 1;
}

static uint64_t parse_pid(const char *text, size_t size)
{
    uint64_t value = 0;
    size_t i;
    for (i = 0; i < size; i++) {
        if (text[i] < '0' || text[i] > '9') {
            break;
        }
        value = value * 10u + (uint64_t)(text[i] - '0');
    }
    return value;
}

static int process_is_navd(int pid)
{
    char path[64];
    char target[256];
    char *cursor = path;
    const char *scan;
    const char needle[] = "fbp-navd";
    int count;

    append_text(&cursor, "/proc/");
    append_u64(&cursor, (uint64_t)pid);
    append_text(&cursor, "/exe");
    *cursor = '\0';
    count = readlink(path, target, sizeof(target) - 1u);
    if (count <= 0) {
        return 0;
    }
    target[count] = '\0';
    for (scan = target; *scan != '\0'; scan++) {
        size_t i = 0;
        while (needle[i] != '\0' && scan[i] == needle[i]) {
            i++;
        }
        if (needle[i] == '\0') {
            return 1;
        }
    }
    return 0;
}

static int acquire_instance_lock(void)
{
    char buffer[32];
    int fd = open(LOCK_PATH, O_RDONLY, 0);
    int pid = getpid();

    if (fd >= 0) {
        int count = read(fd, buffer, sizeof(buffer));
        close(fd);
        if (count > 0) {
            uint64_t existing = parse_pid(buffer, (size_t)count);
            if (existing != 0 && existing <= INT_MAX &&
                kill((int)existing, 0) == 0 &&
                process_is_navd((int)existing)) {
                return 0;
            }
        }
        unlink(LOCK_PATH);
    }
    fd = open(LOCK_PATH, O_WRONLY | O_CREAT | O_TRUNC, 438);
    if (fd < 0) {
        return 0;
    }
    (void)write(fd, buffer, 0);
    {
        char text[24];
        char *cursor = text;
        append_u64(&cursor, (uint64_t)pid);
        (void)write(fd, text, (unsigned int)(cursor - text));
    }
    close(fd);
    return 1;
}

static fbp1_status sender_frame(
    uint32_t subtype,
    uint32_t envelope,
    uint32_t message_size,
    const uint8_t *message,
    void *user_data
)
{
    int rc;
    (void)user_data;

    if (g_sender == (void *)0) {
        g_sender = fbp_host_open_sender("VS_CLUSTER_PROXY");
        if (g_sender == (void *)0) {
            trace_prefix("VS_CLUSTER_PROXY open failed");
            return FBP1_ERR_BACKPRESSURE;
        }
    }
    rc = fbp_host_send(g_sender, FBP_SENDER_TAG, (int)envelope,
                       (int)message_size, (void *)message);
    trace_send(subtype, message, rc);
    if (rc != 0) {
        g_sender = (void *)0;
        return FBP1_ERR_BACKPRESSURE;
    }
    return FBP1_OK;
}

static void core_snapshot(
    const fbp1_display_snapshot *snapshot,
    void *user_data
)
{
    (void)user_data;
    trace_snapshot(snapshot);
    g_output_status = fbp_ford_output_feed(g_output, snapshot, g_now_us);
}

static void feed_degraded(void)
{
    fbp1_display_snapshot snapshot;
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.state = FBP1_STATE_DEGRADED;
    snapshot.reason = FBP1_REASON_DISCONNECTED;
    g_output_status = fbp_ford_output_feed(g_output, &snapshot, g_now_us);
}

static void read_profile(void)
{
    g_profile_apple = 1;
}

static void *apple_delta_thread(void *unused)
{
    char path[160];
    char buffer[4096];
    int fd;
    int delta_trace_fd;
    size_t delta_trace_bytes = 0;

    (void)unused;
    if (!path_join(path, sizeof(path), PPS_DIR, APPLE_DELTA_NAME)) {
        return (void *)0;
    }
    delta_trace_fd = open(
        APPLE_DELTA_TRACE_PATH, O_WRONLY | O_CREAT | O_TRUNC, 438);
    for (;;) {
        int reopen;
        fd = open(path, O_RDONLY, 0);
        if (fd < 0) {
            usleep(1000000u);
            continue;
        }
        for (;;) {
            int count = read(fd, buffer, sizeof(buffer));
            if (count > 0) {
                fbp1_status status;
                if (delta_trace_fd >= 0 &&
                    delta_trace_bytes < APPLE_DELTA_TRACE_LIMIT_BYTES) {
                    unsigned int writable = (unsigned int)count;
                    if (writable >
                        APPLE_DELTA_TRACE_LIMIT_BYTES - delta_trace_bytes) {
                        writable = (unsigned int)(
                            APPLE_DELTA_TRACE_LIMIT_BYTES -
                            delta_trace_bytes);
                    }
                    if (write(delta_trace_fd, buffer, writable) > 0) {
                        delta_trace_bytes += writable;
                    }
                }
                pthread_mutex_lock(&g_apple_cache_mutex);
                status = fbp_apple_cache_ingest(
                    &g_apple_cache, buffer, (size_t)count);
                reopen = fbp_apple_cache_take_reopen_request(&g_apple_cache);
                pthread_mutex_unlock(&g_apple_cache_mutex);
                if (status != FBP1_OK || reopen) {
                    break;
                }
            } else if (count < 0) {
                usleep(1000000u);
            }
            if (count == 0 || count < 0) {
                break;
            }
        }
        close(fd);
        usleep(1000000u);
    }
}

static int apple_route_changed(const fbp_pps_object *guidance)
{
    const char *destination = fbp_pps_get_string(guidance, "DestinationName");
    int64_t identifier = 0;
    int64_t state = -1;
    int active;
    int previously_active;
    int has_identifier;
    int changed = 0;

    has_identifier = fbp_pps_get_i64(guidance, "Identifier", &identifier);
    (void)fbp_pps_get_i64(guidance, "RouteGuidanceState", &state);
    active = state == 1 || state == 6;
    previously_active = g_apple_last_state == 1 || g_apple_last_state == 6;

    /*
     * A delta reader can receive maneuvers before this polling loop sees the
     * route for the first time after boot. Establish the first route baseline
     * without wiping that preloaded cache.
     */
    if (!g_apple_route_baselined) {
        if (!active) {
            g_apple_last_state = (int)state;
            return 0;
        }
        if (has_identifier) {
            g_apple_identifier = (uint64_t)identifier;
            g_apple_have_identifier = 1;
        }
        if (destination != NULL &&
            strlen(destination) <= FBP1_MAX_TEXT_SIZE) {
            memcpy(g_apple_last_destination, destination,
                   strlen(destination) + 1u);
        }
        g_apple_last_state = (int)state;
        g_apple_route_baselined = 1;
        trace_prefix("Apple route baseline established; preloaded cache kept");
        return 0;
    }

    if (has_identifier &&
        g_apple_have_identifier &&
        (int64_t)g_apple_identifier != identifier) {
        changed = 1;
        g_apple_identifier = (uint64_t)identifier;
    } else if (has_identifier && !g_apple_have_identifier) {
        g_apple_identifier = (uint64_t)identifier;
        g_apple_have_identifier = 1;
    }
    if (active && !previously_active) {
        changed = 1;
    }
    if (destination != NULL &&
        strcmp(destination, g_apple_last_destination) != 0) {
        if (g_apple_last_destination[0] != '\0') {
            changed = 1;
        }
        if (strlen(destination) <= FBP1_MAX_TEXT_SIZE) {
            memcpy(g_apple_last_destination, destination,
                   strlen(destination) + 1u);
        }
    }
    /*
     * Do not invalidate on maneuver-count changes alone. Apple increases the
     * count while it publishes future maneuvers; clearing the cache here would
     * discard the very details CurrentList is about to reference. Route
     * identity is established by state transition, Identifier or destination.
     */
    g_apple_last_state = (int)state;
    return changed;
}

static int apple_ingest_cycle(
    fbp_pps_adapter *adapter,
    fbp1_core *core,
    char *guidance_text,
    size_t guidance_size,
    char *maneuver_text,
    size_t maneuver_size,
    int *adapter_reset_required
)
{
    char guidance_parse[FBP_APPLE_RECORD_SIZE + 1u];
    char maneuver_parse[FBP_APPLE_RECORD_SIZE + 1u];
    char guide_copy[PPS_BUFFER_SIZE];
    char rendered[FBP_APPLE_RECORD_SIZE];
    fbp_apple_maneuver cached_copy;
    fbp_pps_object guidance;
    size_t rendered_size;
    size_t copy_size;
    size_t maneuver_copy_size;
    uint16_t index = 0xFFFFu;
    uint16_t missing_index = 0xFFFFu;
    int64_t state = 0;
    int selection;
    fbp1_status status;

    copy_size = guidance_size < sizeof(guidance_parse)
                    ? guidance_size
                    : sizeof(guidance_parse) - 1u;
    memcpy(guidance_parse, guidance_text, copy_size);
    status = fbp_pps_parse(
        guidance_parse, copy_size, sizeof(guidance_parse), &guidance);
    if (status != FBP1_OK) {
        return 0;
    }
    (void)fbp_pps_get_i64(&guidance, "RouteGuidanceState", &state);
    if (apple_route_changed(&guidance)) {
        pthread_mutex_lock(&g_apple_cache_mutex);
        fbp_apple_cache_begin_route(&g_apple_cache);
        pthread_mutex_unlock(&g_apple_cache_mutex);
        fbp_pps_adapter_restart(adapter);
        *adapter_reset_required = 0;
        (void)fbp_ford_output_reset(g_output, g_now_us);
        trace_prefix("Apple route changed; generation advanced");
    }
    /*
     * Route-change reset must happen before ingesting the maneuver. The old
     * order cleared the cache after the full-object maneuver had just been
     * inserted, causing Apple to remain in HOLD indefinitely.
     */
    if (maneuver_size != 0) {
        maneuver_copy_size = maneuver_size < sizeof(maneuver_parse)
                                 ? maneuver_size
                                 : sizeof(maneuver_parse) - 1u;
        memcpy(maneuver_parse, maneuver_text, maneuver_copy_size);
        pthread_mutex_lock(&g_apple_cache_mutex);
        (void)fbp_apple_cache_ingest(
            &g_apple_cache, maneuver_parse, maneuver_copy_size);
        pthread_mutex_unlock(&g_apple_cache_mutex);
    }

    if (state != 1 && state != 6) {
        if (maneuver_size == 0) {
            return 0;
        }
        fbp_pps_adapter_clear_current_override(adapter);
        copy_size = guidance_size < sizeof(guide_copy)
                        ? guidance_size
                        : sizeof(guide_copy) - 1u;
        memcpy(guide_copy, guidance_text, copy_size);
        status = fbp_pps_adapter_ingest_pair(
            adapter, core,
            guide_copy, copy_size, sizeof(guide_copy),
            maneuver_text, maneuver_size, PPS_BUFFER_SIZE,
            g_now_us);
        return status == FBP1_OK;
    }

    pthread_mutex_lock(&g_apple_cache_mutex);
    selection = fbp_apple_select_current(
        &g_apple_cache, &guidance,
        &index, &missing_index, &cached_copy);
    pthread_mutex_unlock(&g_apple_cache_mutex);
    if (selection < 0) {
        trace_apple_cache(missing_index, 0);
        return 0;
    }
    if (selection == 0) {
        trace_prefix("Apple current list has no actionable maneuver");
        trace_apple_cache(0xFFFFu, 0);
        return 0;
    }
    trace_apple_cache(index, 1);
    rendered_size = fbp_apple_render_maneuver(
        &cached_copy, rendered, sizeof(rendered));
    if (rendered_size == 0) {
        return 0;
    }
    copy_size = guidance_size < sizeof(guide_copy)
                    ? guidance_size
                    : sizeof(guide_copy) - 1u;
    memcpy(guide_copy, guidance_text, copy_size);
    fbp_pps_adapter_set_current_override(adapter, 1, index);
    status = fbp_pps_adapter_ingest_pair(
        adapter, core,
        guide_copy, copy_size, sizeof(guide_copy),
        rendered, rendered_size, sizeof(rendered),
        g_now_us);
    fbp_pps_adapter_clear_current_override(adapter);
    return status == FBP1_OK;
}

static void apple_reset_route_tracking(void)
{
    g_apple_route_baselined = 0;
    g_apple_have_identifier = 0;
    g_apple_identifier = 0;
    g_apple_last_state = -1;
    g_apple_last_destination[0] = '\0';
    pthread_mutex_lock(&g_apple_cache_mutex);
    fbp_apple_cache_reset(&g_apple_cache);
    pthread_mutex_unlock(&g_apple_cache_mutex);
}

static int clear_cluster_display(void)
{
    uint8_t message[FBP_FORD_MESSAGE_SIZE];
    g_now_us = 1000000u;
    g_now_ms = 1000u;
    g_sender = fbp_host_open_sender("VS_CLUSTER_PROXY");
    if (g_sender == (void *)0) {
        return 10;
    }
    fbp_ford_encode_active(message, 0);
    if (fbp_host_send(g_sender, FBP_SENDER_TAG, (int)FBP_FORD_ENVELOPE,
                      (int)FBP_FORD_MESSAGE_SIZE, message) != 0) {
        return 14;
    }
    return 0;
}

int entry(int argc, char **argv)
{
    char guidance_text[PPS_BUFFER_SIZE];
    char maneuver_text[PPS_BUFFER_SIZE];
    fbp_pps_adapter adapter;
    fbp1_core *core;
    size_t guidance_size = 0;
    size_t maneuver_size = 0;
    int invalid_ticks = 0;
    int adapter_reset_required = 0;
    int adapter_recovery_pending = 0;

    g_now_us = 1000000u;
    if (argc >= 2 && strcmp(argv[1], "clear") == 0) {
        return clear_cluster_display();
    }

    g_trace_fd = open(TRACE_PATH, O_WRONLY | O_CREAT | O_TRUNC, 438);
    if (!acquire_instance_lock()) {
        trace_prefix("another fbp-navd is running");
        return 20;
    }
    if (fbp1_core_create(&core, core_snapshot, (void *)0) != FBP1_OK) {
        trace_prefix("core create failed");
        return 21;
    }
    if (fbp_ford_output_create(&g_output, sender_frame, (void *)0) != FBP1_OK) {
        trace_prefix("output create failed");
        return 22;
    }
    read_profile();
    if (g_profile_apple) {
        fbp_apple_cache_init(&g_apple_cache);
        if (pthread_mutex_init(&g_apple_cache_mutex, (const void *)0) == 0 &&
            pthread_create(
                &g_apple_delta_thread,
                (const void *)0,
                apple_delta_thread,
                (void *)0) == 0) {
            trace_prefix("Apple delta reader thread started");
        } else {
            trace_prefix("Apple delta reader thread start failed");
        }
    }
    fbp_pps_adapter_init(&adapter);
    trace_prefix("fbp-navd started profile=apple-google");

    for (;;) {
        int guidance_ok = read_object(
            "guidance", guidance_text, sizeof(guidance_text), &guidance_size);
        int maneuver_ok = read_object(
            "guidance_maneuver", maneuver_text, sizeof(maneuver_text),
            &maneuver_size);
        int valid = 0;

        if (!guidance_ok) {
            guidance_size = 0;
        }
        if (!maneuver_ok) {
            maneuver_size = 0;
        }

        if (!guidance_ok && invalid_ticks == 2) {
            apple_reset_route_tracking();
        }

        if (guidance_ok && g_profile_apple) {
            if (adapter_recovery_pending || adapter_reset_required) {
                fbp_pps_adapter_restart(&adapter);
                adapter_recovery_pending = 0;
                adapter_reset_required = 0;
            }
            valid = apple_ingest_cycle(
                &adapter, core,
                guidance_text, guidance_size,
                maneuver_text, maneuver_size,
                &adapter_reset_required);
        }
        if (valid) {
            invalid_ticks = 0;
            g_output_status = fbp_ford_output_tick(g_output, g_now_us);
        } else {
            invalid_ticks++;
            trace_prefix("PPS pair invalid");
            if (invalid_ticks == 3) {
                feed_degraded();
                /*
                 * Arm one recovery for the next valid snapshot. The gap can
                 * be much longer than three seconds, so relying on the exact
                 * equality against invalid_ticks would miss recovery.
                 */
                adapter_recovery_pending = 1;
            }
        }
        if (g_output_status != FBP1_OK) {
            trace_prefix("cluster output backpressure");
            g_output_status = FBP1_OK;
        }
#ifdef FBP_FOCUS_JX7T
        focus_gate_tick();
#endif
        usleep(1000000u);
        g_now_us += 1000000u;
        g_now_ms += 1000u;
    }
}
