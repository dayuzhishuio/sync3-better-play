#ifndef FBP_FORD_H
#define FBP_FORD_H

#include "fbp_protocol_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FBP_FORD_MESSAGE_SIZE       6792u
#define FBP_FORD_ENVELOPE           0x5002u
#define FBP_FORD_SUB_ACTIVE         0x500Bu
#define FBP_FORD_SUB_ROAD           0x500Au
#define FBP_FORD_SUB_DISTANCE       0x5009u
#define FBP_FORD_SUB_TRIP           0x500Fu

typedef struct fbp_ford_turn {
    uint8_t event;
    uint8_t side;
    uint8_t has_angle;
    int16_t angle;
} fbp_ford_turn;

typedef struct fbp_ford_units {
    uint8_t imperial;
    uint8_t code;
    uint16_t display;
} fbp_ford_units;

typedef fbp1_status (*fbp_ford_frame_sink)(
    uint32_t submessage_type,
    uint32_t envelope,
    uint32_t message_size,
    const uint8_t *message,
    void *user_data
);

typedef struct fbp_ford_output fbp_ford_output;

fbp_ford_turn fbp_ford_map_maneuver(
    uint8_t maneuver_type,
    uint8_t driving_side,
    int has_exit_angle,
    int16_t exit_angle
);

fbp_ford_units fbp_ford_parse_units(
    const char *display,
    uint8_t iap_units
);

void fbp_ford_build_symbol(
    const fbp_ford_turn *turn,
    int32_t previous_direction,
    uint8_t symbol[32],
    int32_t *next_direction
);

void fbp_ford_encode_active(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    int active
);

void fbp_ford_encode_road(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    const char *road
);

void fbp_ford_encode_distance(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    uint32_t distance_m,
    const uint8_t symbol[32],
    fbp_ford_units units
);

void fbp_ford_encode_trip(
    uint8_t message[FBP_FORD_MESSAGE_SIZE],
    uint32_t remaining_time_s,
    uint32_t remaining_distance_m
);

fbp1_status fbp_ford_output_create(
    fbp_ford_output **out_output,
    fbp_ford_frame_sink sink,
    void *user_data
);

/*
 * Feed a core display snapshot. ACTIVE snapshots can update fields. HOLD and
 * REROUTING do not generate new combinations. IDLE/DEGRADED clear the cluster
 * display once.
 */
fbp1_status fbp_ford_output_feed(
    fbp_ford_output *output,
    const fbp1_display_snapshot *snapshot,
    uint64_t now_us
);

/*
 * Explicitly clear cluster navigation before a new route. A quick cancel and
 * re-route can otherwise leave the cluster ignoring a repeated active=1.
 */
fbp1_status fbp_ford_output_reset(
    fbp_ford_output *output,
    uint64_t now_us
);

/*
 * Call once per second while ACTIVE. Every third tick repeats road and
 * distance, matching the B V1.1.0 full-poll sender's force interval.
 */
fbp1_status fbp_ford_output_tick(
    fbp_ford_output *output,
    uint64_t now_us
);

int fbp_ford_output_is_active(const fbp_ford_output *output);

void fbp_ford_output_destroy(fbp_ford_output *output);

#ifdef __cplusplus
}
#endif

#endif /* FBP_FORD_H */
