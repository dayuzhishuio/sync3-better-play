#ifndef FBP_PPS_H
#define FBP_PPS_H

#include "fbp_protocol_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FBP_PPS_MAX_FIELDS 96u

typedef struct fbp_pps_field {
    char *key;
    char *type;
    char *value;
} fbp_pps_field;

typedef struct fbp_pps_object {
    fbp_pps_field fields[FBP_PPS_MAX_FIELDS];
    uint16_t count;
} fbp_pps_object;

typedef struct fbp_pps_adapter {
    uint64_t generation;
    uint64_t sequence;
    uint64_t identifier;
    uint8_t have_identifier;
    uint8_t initialized;
    uint8_t override_current_list;
    uint16_t override_current_index;
} fbp_pps_adapter;

/*
 * Parse one complete PPS object in place. The buffer must have room for one
 * terminating byte at buffer[size]. Parsing mirrors the full-object reader
 * used by B: blank lines, @ headers and [n] records are ignored.
 */
fbp1_status fbp_pps_parse(
    char *buffer,
    size_t size,
    size_t capacity,
    fbp_pps_object *out_object
);

const char *fbp_pps_get_string(
    const fbp_pps_object *object,
    const char *key
);

int fbp_pps_get_i64(
    const fbp_pps_object *object,
    const char *key,
    int64_t *out_value
);

int fbp_pps_get_u64(
    const fbp_pps_object *object,
    const char *key,
    uint64_t *out_value
);

void fbp_pps_adapter_init(fbp_pps_adapter *adapter);
void fbp_pps_adapter_restart(fbp_pps_adapter *adapter);
void fbp_pps_adapter_set_current_override(
    fbp_pps_adapter *adapter,
    int enabled,
    uint16_t index
);

void fbp_pps_adapter_clear_current_override(fbp_pps_adapter *adapter);

/*
 * Parse a complete guidance/guidance_maneuver pair and feed FBP-1 frames to
 * core. MANEUVER_UPSERT is submitted before ROUTE_SNAPSHOT so the current-list
 * synthesized from the PPS Index cannot temporarily bind to the previous
 * maneuver.
 */
fbp1_status fbp_pps_adapter_ingest_pair(
    fbp_pps_adapter *adapter,
    fbp1_core *core,
    char *guidance_text,
    size_t guidance_size,
    size_t guidance_capacity,
    char *maneuver_text,
    size_t maneuver_size,
    size_t maneuver_capacity,
    uint64_t now_us
);

#ifdef __cplusplus
}
#endif

#endif /* FBP_PPS_H */
