#include "fbp_pps.h"
#include "fbp_wire.h"

#include <limits.h>
#include <string.h>

static int parse_decimal(const char *text, int64_t *out_value)
{
    int negative = 0;
    uint64_t value = 0;

    if (text == NULL || *text == '\0') {
        return 0;
    }
    if (*text == '-') {
        negative = 1;
        text++;
    } else if (*text == '+') {
        text++;
    }
    if (*text == '\0') {
        return 0;
    }
    while (*text != '\0') {
        uint8_t digit;
        if (*text < '0' || *text > '9') {
            return 0;
        }
        digit = (uint8_t)(*text - '0');
        if (value > 922337203685477580ull ||
            (value == 922337203685477580ull && digit > 7u)) {
            return 0;
        }
        value = value * 10u + digit;
        text++;
    }
    if (negative) {
        if (value > (uint64_t)INT64_MAX + 1u) {
            return 0;
        }
        *out_value = value == (uint64_t)INT64_MAX + 1u
                         ? INT64_MIN
                         : -(int64_t)value;
    } else {
        *out_value = (int64_t)value;
    }
    return 1;
}

fbp1_status fbp_pps_parse(
    char *buffer,
    size_t size,
    size_t capacity,
    fbp_pps_object *out_object
)
{
    char *line;
    char *end;

    if (buffer == NULL || out_object == NULL || capacity <= size) {
        return FBP1_ERR_INTERNAL;
    }
    memset(out_object, 0, sizeof(*out_object));
    buffer[size] = '\0';
    line = buffer;
    end = buffer + size;
    while (line < end) {
        char *line_end = line;
        char *first;
        char *second;
        size_t line_length;

        while (line_end < end && *line_end != '\n') {
            line_end++;
        }
        line_length = (size_t)(line_end - line);
        if (line_length != 0 && line[line_length - 1u] == '\r') {
            line[line_length - 1u] = '\0';
            line_length--;
        } else if (line_end < end) {
            *line_end = '\0';
        }
        if (line_length == 0 || line[0] == '@' || line[0] == '[' || line[0] == '-') {
            line = line_end < end ? line_end + 1 : line_end;
            continue;
        }
        first = strchr(line, ':');
        second = first == NULL ? NULL : strchr(first + 1, ':');
        if (first == NULL || second == NULL) {
            return FBP1_ERR_BAD_TLV;
        }
        if (out_object->count >= FBP_PPS_MAX_FIELDS) {
            return FBP1_ERR_FIELD_TOO_LARGE;
        }
        *first = '\0';
        *second = '\0';
        out_object->fields[out_object->count].key = line;
        out_object->fields[out_object->count].type = first + 1;
        out_object->fields[out_object->count].value = second + 1;
        out_object->count++;
        line = line_end < end ? line_end + 1 : line_end;
    }
    return FBP1_OK;
}

static const fbp_pps_field *find_field(
    const fbp_pps_object *object,
    const char *key
)
{
    uint16_t i;

    if (object == NULL || key == NULL) {
        return NULL;
    }
    for (i = 0; i < object->count; i++) {
        if (strcmp(object->fields[i].key, key) == 0) {
            return &object->fields[i];
        }
    }
    return NULL;
}

const char *fbp_pps_get_string(
    const fbp_pps_object *object,
    const char *key
)
{
    const fbp_pps_field *field = find_field(object, key);
    if (field == NULL) {
        return NULL;
    }
    return field->value;
}

int fbp_pps_get_i64(
    const fbp_pps_object *object,
    const char *key,
    int64_t *out_value
)
{
    const fbp_pps_field *field = find_field(object, key);
    if (field == NULL || out_value == NULL || strcmp(field->type, "json") == 0) {
        return 0;
    }
    return parse_decimal(field->value, out_value);
}

int fbp_pps_get_u64(
    const fbp_pps_object *object,
    const char *key,
    uint64_t *out_value
)
{
    int64_t value;
    if (out_value == NULL || !fbp_pps_get_i64(object, key, &value) || value < 0) {
        return 0;
    }
    *out_value = (uint64_t)value;
    return 1;
}

void fbp_pps_adapter_init(fbp_pps_adapter *adapter)
{
    if (adapter != NULL) {
        memset(adapter, 0, sizeof(*adapter));
    }
}

void fbp_pps_adapter_restart(fbp_pps_adapter *adapter)
{
    uint64_t generation;
    if (adapter == NULL) {
        return;
    }
    generation = adapter->generation;
    memset(adapter, 0, sizeof(*adapter));
    adapter->generation = generation;
}

void fbp_pps_adapter_set_current_override(
    fbp_pps_adapter *adapter,
    int enabled,
    uint16_t index
)
{
    if (adapter != NULL) {
        adapter->override_current_list = (uint8_t)(enabled ? 1 : 0);
        adapter->override_current_index = index;
    }
}

void fbp_pps_adapter_clear_current_override(fbp_pps_adapter *adapter)
{
    if (adapter != NULL) {
        adapter->override_current_list = 0;
        adapter->override_current_index = 0;
    }
}

static fbp1_status put_text_if_present(
    fbp1_tlv_builder *builder,
    uint16_t id,
    const char *value
)
{
    if (value == NULL) {
        return FBP1_OK;
    }
    return fbp1_tlv_put_string(builder, id, value);
}

static fbp1_status emit_session_reset(
    fbp_pps_adapter *adapter,
    fbp1_core *core,
    uint8_t reason,
    uint64_t now_us
)
{
    uint8_t payload[32];
    uint8_t frame[256];
    fbp1_tlv_builder builder;
    size_t written = 0;
    fbp1_status status;

    fbp1_tlv_builder_init(&builder, payload, sizeof(payload));
    status = fbp1_tlv_put_u8(&builder, 1, reason);
    if (status != FBP1_OK) {
        return status;
    }
    status = fbp1_frame_write(
        frame, sizeof(frame), FBP1_MSG_SESSION_RESET, 0,
        ++adapter->sequence, adapter->generation, now_us,
        payload, (uint32_t)fbp1_tlv_builder_size(&builder), &written);
    if (status != FBP1_OK) {
        return status;
    }
    return fbp1_core_ingest(core, frame, written, now_us);
}

static fbp1_status emit_maneuver(
    fbp_pps_adapter *adapter,
    fbp1_core *core,
    const fbp_pps_object *maneuver,
    uint64_t now_us
)
{
    uint8_t payload[2048];
    uint8_t frame[2560];
    fbp1_tlv_builder builder;
    size_t written = 0;
    int64_t value;
    uint32_t presence = 0;
    fbp1_status status;
    const char *after_road;
    const char *instruction;

    if (!fbp_pps_get_i64(maneuver, "Index", &value) ||
        value < 0 || value > UINT16_MAX) {
        return FBP1_OK;
    }
    fbp1_tlv_builder_init(&builder, payload, sizeof(payload));
    status = fbp1_tlv_put_u16(&builder, 1, (uint16_t)value);
    if (status != FBP1_OK) {
        return status;
    }
    if (fbp_pps_get_i64(maneuver, "ManeuverType", &value)) {
        status = fbp1_tlv_put_u8(&builder, 2, (uint8_t)value);
        if (status != FBP1_OK) {
            return status;
        }
    }
    if (fbp_pps_get_i64(maneuver, "DrivingSide", &value)) {
        status = fbp1_tlv_put_u8(
            &builder, 3,
            value == 0 ? FBP1_DRIVE_RHT :
            value == 1 ? FBP1_DRIVE_LHT : FBP1_DRIVE_UNKNOWN);
    } else {
        status = fbp1_tlv_put_u8(&builder, 3, FBP1_DRIVE_UNKNOWN);
    }
    if (status != FBP1_OK) {
        return status;
    }
    after_road = fbp_pps_get_string(maneuver, "AfterManeuverRoadName");
    if (after_road != NULL) {
        status = fbp1_tlv_put_string(&builder, 4, after_road);
        if (status != FBP1_OK) {
            return status;
        }
        presence |= FBP1_MANEUVER_HAS_AFTER_ROAD;
    }
    instruction = fbp_pps_get_string(maneuver, "ManeuverDescription");
    if (instruction != NULL) {
        status = fbp1_tlv_put_string(&builder, 5, instruction);
        if (status != FBP1_OK) {
            return status;
        }
        presence |= FBP1_MANEUVER_HAS_INSTRUCTION;
    }
    if (fbp_pps_get_i64(maneuver, "JunctionType", &value)) {
        status = fbp1_tlv_put_u8(&builder, 6, (uint8_t)value);
        if (status != FBP1_OK) {
            return status;
        }
        presence |= FBP1_MANEUVER_HAS_JUNCTION;
    }
    if (fbp_pps_get_i64(maneuver, "JunctionElementExitAngle", &value)) {
        status = fbp1_tlv_put_i16(&builder, 7, (int16_t)value);
        if (status != FBP1_OK) {
            return status;
        }
        presence |= FBP1_MANEUVER_HAS_EXIT_ANGLE;
    }
    status = fbp1_tlv_put_u32(&builder, 10, presence);
    if (status != FBP1_OK) {
        return status;
    }
    status = fbp1_frame_write(
        frame, sizeof(frame), FBP1_MSG_MANEUVER_UPSERT, 0,
        ++adapter->sequence, adapter->generation, now_us,
        payload, (uint32_t)fbp1_tlv_builder_size(&builder), &written);
    if (status != FBP1_OK) {
        return status;
    }
    return fbp1_core_ingest(core, frame, written, now_us);
}

static fbp1_status emit_route(
    fbp_pps_adapter *adapter,
    fbp1_core *core,
    const fbp_pps_object *guidance,
    const fbp_pps_object *maneuver,
    uint64_t now_us
)
{
    uint8_t payload[4096];
    uint8_t frame[5120];
    uint8_t list_bytes[2];
    fbp1_tlv_builder builder;
    size_t written = 0;
    int64_t signed_value;
    uint64_t value;
    uint32_t evidence = FBP1_EVIDENCE_PPS;
    uint16_t maneuver_index;
    fbp1_status status;

    fbp1_tlv_builder_init(&builder, payload, sizeof(payload));
    if (fbp_pps_get_i64(guidance, "RouteGuidanceState", &signed_value)) {
        status = fbp1_tlv_put_u8(&builder, 1, (uint8_t)signed_value);
        if (status != FBP1_OK) {
            return status;
        }
    }
    status = put_text_if_present(
        &builder, 2, fbp_pps_get_string(guidance, "CurrentRoadName"));
    if (status != FBP1_OK) {
        return status;
    }
    if (fbp_pps_get_string(guidance, "CurrentRoadName") != NULL) {
        evidence |= FBP1_EVIDENCE_CURRENT_ROAD;
    }
    status = put_text_if_present(
        &builder, 3, fbp_pps_get_string(guidance, "DestinationName"));
    if (status != FBP1_OK) {
        return status;
    }
    if (fbp_pps_get_u64(guidance, "DistanceRemaining", &value)) {
        status = fbp1_tlv_put_u32(&builder, 4, (uint32_t)value);
        if (status != FBP1_OK) {
            return status;
        }
    }
    if (fbp_pps_get_u64(guidance, "TimeRemainingToDestination", &value)) {
        status = fbp1_tlv_put_u64(&builder, 5, value);
        if (status != FBP1_OK) {
            return status;
        }
        evidence |= FBP1_EVIDENCE_TRIP;
    }
    if (fbp_pps_get_u64(guidance, "DistanceToNextManeuver", &value)) {
        status = fbp1_tlv_put_u32(&builder, 6, (uint32_t)value);
        if (status != FBP1_OK) {
            return status;
        }
        evidence |= FBP1_EVIDENCE_DISTANCE;
    }
    if (adapter->override_current_list) {
        maneuver_index = adapter->override_current_index;
        list_bytes[0] = (uint8_t)(maneuver_index >> 8);
        list_bytes[1] = (uint8_t)maneuver_index;
        status = fbp1_tlv_put_bytes(&builder, 7, list_bytes, 2);
    } else if (fbp_pps_get_i64(maneuver, "Index", &signed_value) &&
               signed_value >= 0 && signed_value <= UINT16_MAX) {
        maneuver_index = (uint16_t)signed_value;
        list_bytes[0] = (uint8_t)(maneuver_index >> 8);
        list_bytes[1] = (uint8_t)maneuver_index;
        status = fbp1_tlv_put_bytes(&builder, 7, list_bytes, 2);
    } else {
        status = fbp1_tlv_put_bytes(&builder, 7, list_bytes, 0);
    }
    if (status != FBP1_OK) {
        return status;
    }
    if (fbp_pps_get_u64(guidance, "Identifier", &value)) {
        uint8_t identifier[8];
        identifier[0] = (uint8_t)(value >> 56);
        identifier[1] = (uint8_t)(value >> 48);
        identifier[2] = (uint8_t)(value >> 40);
        identifier[3] = (uint8_t)(value >> 32);
        identifier[4] = (uint8_t)(value >> 24);
        identifier[5] = (uint8_t)(value >> 16);
        identifier[6] = (uint8_t)(value >> 8);
        identifier[7] = (uint8_t)value;
        status = fbp1_tlv_put_bytes(&builder, 10, identifier, sizeof(identifier));
        if (status != FBP1_OK) {
            return status;
        }
    }
    if (fbp_pps_get_u64(guidance, "ETA", &value)) {
        status = fbp1_tlv_put_u64(&builder, 11, value);
        if (status != FBP1_OK) {
            return status;
        }
    }
    if (fbp_pps_get_i64(
            guidance, "DistanceToNextManeuverDisplayUnits", &signed_value)) {
        status = fbp1_tlv_put_u8(&builder, 13, (uint8_t)signed_value);
        if (status != FBP1_OK) {
            return status;
        }
    }
    status = put_text_if_present(
        &builder, 14,
        fbp_pps_get_string(guidance, "DistanceToNextManeuverDisplayStr"));
    if (status != FBP1_OK) {
        return status;
    }
    status = fbp1_tlv_put_u32(&builder, 12, evidence);
    if (status != FBP1_OK) {
        return status;
    }
    status = fbp1_frame_write(
        frame, sizeof(frame), FBP1_MSG_ROUTE_SNAPSHOT, 0,
        ++adapter->sequence, adapter->generation, now_us,
        payload, (uint32_t)fbp1_tlv_builder_size(&builder), &written);
    if (status != FBP1_OK) {
        return status;
    }
    return fbp1_core_ingest(core, frame, written, now_us);
}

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
)
{
    fbp_pps_object guidance;
    fbp_pps_object maneuver;
    uint64_t identifier = 0;
    int has_identifier;
    fbp1_status status;

    if (adapter == NULL || core == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    status = fbp_pps_parse(
        guidance_text, guidance_size, guidance_capacity, &guidance);
    if (status != FBP1_OK) {
        return status;
    }
    status = fbp_pps_parse(
        maneuver_text, maneuver_size, maneuver_capacity, &maneuver);
    if (status != FBP1_OK) {
        return status;
    }
    if (fbp_pps_get_string(&guidance, "RouteGuidanceState") == NULL ||
        fbp_pps_get_string(&maneuver, "Index") == NULL ||
        fbp_pps_get_string(&maneuver, "ManeuverType") == NULL) {
        return FBP1_ERR_BAD_TLV;
    }
    status = fbp1_core_begin_batch(core);
    if (status != FBP1_OK) {
        return status;
    }

    has_identifier = fbp_pps_get_u64(&guidance, "Identifier", &identifier);
    if (!adapter->initialized ||
        (has_identifier && adapter->have_identifier &&
         identifier != adapter->identifier)) {
        adapter->generation++;
        adapter->sequence = 0;
        status = emit_session_reset(adapter, core, 1, now_us);
        if (status != FBP1_OK) {
            (void)fbp1_core_commit_batch(core, now_us);
            return status;
        }
        adapter->initialized = 1;
        if (has_identifier) {
            adapter->identifier = identifier;
            adapter->have_identifier = 1;
        }
    }
    status = emit_maneuver(adapter, core, &maneuver, now_us);
    if (status != FBP1_OK) {
        (void)fbp1_core_commit_batch(core, now_us);
        return status;
    }
    status = emit_route(adapter, core, &guidance, &maneuver, now_us);
    if (status != FBP1_OK) {
        (void)fbp1_core_commit_batch(core, now_us);
        return status;
    }
    return fbp1_core_commit_batch(core, now_us);
}
