#ifndef FBP_APPLE_H
#define FBP_APPLE_H

#include "fbp_pps.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FBP_APPLE_MAX_MANEUVERS 128u
#define FBP_APPLE_RECORD_SIZE 4096u

typedef struct fbp_apple_maneuver {
    uint8_t valid;
    uint8_t has_type;
    uint8_t has_side;
    uint8_t has_junction;
    uint8_t has_angle;
    uint32_t route_generation;
    uint16_t index;
    int64_t type;
    int64_t side;
    int64_t junction;
    int64_t angle;
    char after_road[FBP1_MAX_TEXT_SIZE + 1u];
    char instruction[FBP1_MAX_TEXT_SIZE + 1u];
} fbp_apple_maneuver;

typedef struct fbp_apple_cache {
    fbp_apple_maneuver maneuvers[FBP_APPLE_MAX_MANEUVERS];
    fbp_apple_maneuver current;
    char partial_line[FBP_APPLE_RECORD_SIZE];
    uint16_t partial_size;
    uint8_t discard_partial;
    uint8_t reopen_requested;
    uint32_t route_generation;
} fbp_apple_cache;

void fbp_apple_cache_init(fbp_apple_cache *cache);
void fbp_apple_cache_reset(fbp_apple_cache *cache);
void fbp_apple_cache_begin_route(fbp_apple_cache *cache);

/*
 * Apply one PPS delta text chunk. QNX PPS delta readers first return the full
 * current object and then attribute-level changes. The cache therefore keeps
 * the complete current maneuver object and commits it by Index after every
 * chunk, rather than treating every chunk as a standalone complete record.
 */
fbp1_status fbp_apple_cache_ingest(
    fbp_apple_cache *cache,
    char *text,
    size_t size
);

/*
 * Returns 1 once after the maneuver object was deleted. The delta handle must
 * then be closed and reopened so a later reconnection can be observed.
 */
int fbp_apple_cache_take_reopen_request(fbp_apple_cache *cache);

const fbp_apple_maneuver *fbp_apple_cache_find(
    const fbp_apple_cache *cache,
    uint16_t index
);

const fbp_apple_maneuver *fbp_apple_cache_find_current(
    const fbp_apple_cache *cache,
    uint16_t index
);

/*
 * Read the first integer from RouteGuidanceManeuverCurrentList.
 */
int fbp_apple_current_index(
    const fbp_pps_object *guidance,
    uint16_t *out_index
);

/*
 * Parse the complete current-maneuver list in wire order.
 */
size_t fbp_apple_current_indices(
    const fbp_pps_object *guidance,
    uint16_t *out_indices,
    size_t capacity
);

/*
 * Type 11 is Apple's route-departure/context marker. It is not a turn and
 * must not hide an actionable maneuver that follows it in CurrentList.
 */
int fbp_apple_is_contextual_maneuver(
    const fbp_apple_maneuver *maneuver
);

/*
 * Select the first actionable maneuver from CurrentList. Returns 1 on
 * success, 0 when the list is empty or contains only context entries, and -1
 * with out_missing_index set when the first reference has not arrived.
 */
int fbp_apple_select_current(
    const fbp_apple_cache *cache,
    const fbp_pps_object *guidance,
    uint16_t *out_index,
    uint16_t *out_missing_index,
    fbp_apple_maneuver *out_maneuver
);

/*
 * Render one cached maneuver into the complete PPS text that the existing PPS
 * adapter accepts. Returns the number of bytes written, or 0 on error.
 */
size_t fbp_apple_render_maneuver(
    const fbp_apple_maneuver *maneuver,
    char *out,
    size_t capacity
);

#ifdef __cplusplus
}
#endif

#endif
