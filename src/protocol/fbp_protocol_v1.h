#ifndef FBP_PROTOCOL_V1_H
#define FBP_PROTOCOL_V1_H

/*
 * FordBetterPlay FBP-1 v1.0 protocol draft.
 *
 * This header defines contracts only. It intentionally does not depend on
 * Ford, Desync, Android, PPS, or any platform SDK.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FBP1_MAGIC                  0x46425031u /* "FBP1" */
#define FBP1_VERSION_MAJOR          1u
#define FBP1_VERSION_MINOR          0u
#define FBP1_HEADER_SIZE            48u
#define FBP1_MAX_FRAME_SIZE         65536u
#define FBP1_MAX_TEXT_SIZE          256u
#define FBP1_MAX_TLVS               32u
#define FBP1_MAX_MANEUVERS          32u
#define FBP1_MAX_CURRENT_LIST       16u
#define FBP1_MAX_LANES              8u
#define FBP1_MAX_JUNCTION_ANGLES    16u

enum fbp1_message_type {
    FBP1_MSG_HELLO               = 0x0001,
    FBP1_MSG_HEARTBEAT           = 0x0003,
    FBP1_MSG_SESSION_RESET       = 0x0010,
    FBP1_MSG_ROUTE_SNAPSHOT      = 0x0011,
    FBP1_MSG_MANEUVER_UPSERT     = 0x0012,
    FBP1_MSG_LANE_SNAPSHOT       = 0x0013,
    FBP1_MSG_SESSION_END         = 0x0014,
    FBP1_MSG_DISPLAY_SNAPSHOT    = 0x0100,
    FBP1_MSG_OUTPUT_ACK          = 0x0101,
    FBP1_MSG_ERROR               = 0x7FFF
};

enum fbp1_frame_flags {
    FBP1_FLAG_ACK_REQUIRED       = 1u << 0,
    FBP1_FLAG_TEST_FRAME         = 1u << 1,
    FBP1_FLAG_CRITICAL           = 1u << 2
};

enum fbp1_profile {
    FBP1_PROFILE_RAW_DEFAULT     = 1,
    FBP1_PROFILE_PPS_COMPAT      = 2,
    FBP1_PROFILE_SYNTHETIC       = 3
};

enum fbp1_source_kind {
    FBP1_SOURCE_UNKNOWN          = 0,
    FBP1_SOURCE_APPLE            = 1,
    FBP1_SOURCE_GOOGLE           = 2
};

enum fbp1_driving_side {
    FBP1_DRIVE_RHT               = 0,
    FBP1_DRIVE_LHT               = 1,
    FBP1_DRIVE_UNKNOWN           = 255
};

enum fbp1_junction_type {
    FBP1_JUNCTION_INTERSECTION   = 0,
    FBP1_JUNCTION_ROUNDABOUT     = 1,
    FBP1_JUNCTION_UNKNOWN        = 255
};

enum fbp1_road_source {
    FBP1_ROAD_NONE               = 0,
    FBP1_ROAD_AFTER_MANEUVER     = 1,
    FBP1_ROAD_INSTRUCTION        = 2,
    FBP1_ROAD_CURRENT            = 3
};

enum fbp1_display_state {
    FBP1_STATE_IDLE              = 0,
    FBP1_STATE_ACTIVE            = 1,
    FBP1_STATE_HOLD              = 2,
    FBP1_STATE_REROUTING         = 3,
    FBP1_STATE_DEGRADED          = 4,
    FBP1_STATE_ENDING            = 5
};

enum fbp1_display_reason {
    FBP1_REASON_NONE             = 0,
    FBP1_REASON_ROUTE_ACTIVE     = 1,
    FBP1_REASON_CURRENT_MISSING  = 2,
    FBP1_REASON_DETAIL_MISSING   = 3,
    FBP1_REASON_DISTANCE_MISSING = 4,
    FBP1_REASON_EMPTY_LIST       = 5,
    FBP1_REASON_REROUTING        = 6,
    FBP1_REASON_ROUTE_ENDING     = 7,
    FBP1_REASON_ROUTE_ENDED      = 8,
    FBP1_REASON_STALE            = 9,
    FBP1_REASON_DISCONNECTED     = 10,
    FBP1_REASON_UNKNOWN_TYPE     = 11,
    FBP1_REASON_ROUTE_UNKNOWN    = 12
};

enum fbp1_display_flags {
    FBP1_DISPLAY_DISTANCE_VALID     = 1u << 0,
    FBP1_DISPLAY_TRIP_VALID         = 1u << 1,
    FBP1_DISPLAY_JUNCTION_ANGLE     = 1u << 2,
    FBP1_DISPLAY_TYPE_KNOWN         = 1u << 3,
    FBP1_DISPLAY_LANE_AVAILABLE     = 1u << 4,
    FBP1_DISPLAY_ROAD_FALLBACK      = 1u << 5,
    FBP1_DISPLAY_ETA_VALID          = 1u << 6
};

enum fbp1_input_evidence {
    FBP1_EVIDENCE_CURRENT_LIST      = 1u << 0,
    FBP1_EVIDENCE_DISTANCE          = 1u << 1,
    FBP1_EVIDENCE_CURRENT_ROAD      = 1u << 2,
    FBP1_EVIDENCE_TRIP              = 1u << 3,
    FBP1_EVIDENCE_RAW_IAP2          = 1u << 4,
    FBP1_EVIDENCE_PPS               = 1u << 5
};

enum fbp1_maneuver_presence {
    FBP1_MANEUVER_HAS_AFTER_ROAD    = 1u << 0,
    FBP1_MANEUVER_HAS_INSTRUCTION   = 1u << 1,
    FBP1_MANEUVER_HAS_JUNCTION      = 1u << 2,
    FBP1_MANEUVER_HAS_EXIT_ANGLE    = 1u << 3,
    FBP1_MANEUVER_HAS_ANGLES        = 1u << 4,
    FBP1_MANEUVER_HAS_EXIT_NUMBER   = 1u << 5
};

enum fbp1_lane_direction {
    FBP1_LANE_LEFT                  = 1u << 0,
    FBP1_LANE_SLIGHT_LEFT           = 1u << 1,
    FBP1_LANE_STRAIGHT              = 1u << 2,
    FBP1_LANE_SLIGHT_RIGHT          = 1u << 3,
    FBP1_LANE_RIGHT                 = 1u << 4,
    FBP1_LANE_UTURN                 = 1u << 5,
    FBP1_LANE_MERGE_LEFT            = 1u << 6,
    FBP1_LANE_MERGE_RIGHT           = 1u << 7,
    FBP1_LANE_BUS                   = 1u << 8
};

typedef enum fbp1_status {
    FBP1_OK                       = 0,
    FBP1_ERR_BAD_MAGIC            = 1,
    FBP1_ERR_BAD_VERSION          = 2,
    FBP1_ERR_BAD_HEADER           = 3,
    FBP1_ERR_BAD_CRC              = 4,
    FBP1_ERR_BAD_TLV              = 5,
    FBP1_ERR_STALE_GENERATION     = 6,
    FBP1_ERR_OLD_SEQUENCE         = 7,
    FBP1_ERR_UNSUPPORTED_CRITICAL = 8,
    FBP1_ERR_FIELD_TOO_LARGE      = 9,
    FBP1_ERR_BACKPRESSURE         = 10,
    FBP1_ERR_INTERNAL             = 11
} fbp1_status;

/* All text views are UTF-8 and are not NUL terminated. */
typedef struct fbp1_text_view {
    const char *data;
    uint32_t size;
} fbp1_text_view;

typedef struct fbp1_lane_view {
    uint16_t direction_mask;
    uint8_t status;
    uint8_t reserved;
} fbp1_lane_view;

typedef struct fbp1_maneuver_view {
    uint16_t index;
    uint8_t type;
    uint8_t driving_side;
    uint8_t junction_type;
    uint8_t reserved;
    int16_t exit_angle_deg;
    uint16_t exit_number;
    uint32_t presence;
    const int16_t *junction_angles;
    uint16_t junction_angle_count;
    uint16_t reserved2;
    fbp1_text_view after_road;
    fbp1_text_view instruction;
} fbp1_maneuver_view;

typedef struct fbp1_display_snapshot {
    uint8_t state;
    uint8_t reason;
    uint8_t road_source;
    uint8_t driving_side;
    uint8_t junction_type;
    uint8_t route_state_raw;
    uint8_t lane_count;
    uint8_t reserved[2];
    uint8_t distance_display_units;
    uint8_t reserved3[3];
    uint64_t generation;
    uint16_t current_index;
    uint8_t maneuver_type;
    uint8_t source_kind;
    int16_t exit_angle_deg;
    uint32_t distance_m;
    uint32_t remaining_distance_m;
    uint64_t remaining_time_s;
    uint64_t arrival_epoch_s;
    uint32_t input_age_ms;
    uint32_t flags;
    fbp1_lane_view lanes[FBP1_MAX_LANES];
    fbp1_text_view road;
    fbp1_text_view instruction;
    fbp1_text_view destination;
    fbp1_text_view distance_display;
} fbp1_display_snapshot;

typedef struct fbp1_core fbp1_core;

typedef void (*fbp1_snapshot_sink)(
    const fbp1_display_snapshot *snapshot,
    void *user_data
);

/*
 * Create a core instance. snapshot_sink is called synchronously from the
 * thread that calls fbp1_core_ingest() or fbp1_core_tick(). A sink must copy
 * any data it needs before returning.
 */
fbp1_status fbp1_core_create(
    fbp1_core **out_core,
    fbp1_snapshot_sink snapshot_sink,
    void *user_data
);

/*
 * Feed one complete FBP-1 frame. now_us is the receiver's monotonic clock and
 * is used for freshness; header.send_time_us is diagnostic only.
 */
fbp1_status fbp1_core_ingest(
    fbp1_core *core,
    const uint8_t *frame,
    size_t frame_size,
    uint64_t now_us
);

/*
 * Advance time-based expiry even when no input arrives.
 */
fbp1_status fbp1_core_tick(
    fbp1_core *core,
    uint64_t now_us
);

/*
 * Suppress snapshot emission while an adapter submits a logically atomic set
 * of frames. The pair is rebuilt and emitted once by commit.
 */
fbp1_status fbp1_core_begin_batch(fbp1_core *core);
fbp1_status fbp1_core_commit_batch(fbp1_core *core, uint64_t now_us);

void fbp1_core_destroy(fbp1_core *core);

#ifdef __cplusplus
}
#endif

#endif /* FBP_PROTOCOL_V1_H */
