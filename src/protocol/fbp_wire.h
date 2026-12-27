#ifndef FBP_WIRE_H
#define FBP_WIRE_H

#include "fbp_protocol_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fbp1_frame_info {
    uint8_t version_major;
    uint8_t version_minor;
    uint8_t message_type;
    uint8_t flags;
    uint16_t header_len;
    uint32_t payload_len;
    uint64_t seq;
    uint64_t generation;
    uint64_t send_time_us;
    uint32_t payload_crc32c;
    uint32_t header_crc32c;
    const uint8_t *payload;
} fbp1_frame_info;

typedef struct fbp1_tlv_iter {
    const uint8_t *payload;
    size_t payload_size;
    size_t offset;
} fbp1_tlv_iter;

typedef struct fbp1_tlv_builder {
    uint8_t *buffer;
    size_t capacity;
    size_t size;
    uint32_t count;
    fbp1_status error;
} fbp1_tlv_builder;

uint32_t fbp1_crc32c(const void *data, size_t size);

fbp1_status fbp1_frame_write(
    uint8_t *buffer,
    size_t capacity,
    uint8_t message_type,
    uint8_t flags,
    uint64_t seq,
    uint64_t generation,
    uint64_t send_time_us,
    const uint8_t *payload,
    uint32_t payload_len,
    size_t *written_size
);

fbp1_status fbp1_frame_validate(
    const uint8_t *frame,
    size_t frame_size,
    fbp1_frame_info *out_info
);

void fbp1_tlv_iter_init(
    fbp1_tlv_iter *iter,
    const uint8_t *payload,
    size_t payload_size
);

fbp1_status fbp1_tlv_iter_next(
    fbp1_tlv_iter *iter,
    uint16_t *out_field_id,
    const uint8_t **out_value,
    uint16_t *out_value_size
);

void fbp1_tlv_builder_init(
    fbp1_tlv_builder *builder,
    uint8_t *buffer,
    size_t capacity
);

fbp1_status fbp1_tlv_put_u8(fbp1_tlv_builder *builder, uint16_t id, uint8_t value);
fbp1_status fbp1_tlv_put_u16(fbp1_tlv_builder *builder, uint16_t id, uint16_t value);
fbp1_status fbp1_tlv_put_u32(fbp1_tlv_builder *builder, uint16_t id, uint32_t value);
fbp1_status fbp1_tlv_put_u64(fbp1_tlv_builder *builder, uint16_t id, uint64_t value);
fbp1_status fbp1_tlv_put_i16(fbp1_tlv_builder *builder, uint16_t id, int16_t value);
fbp1_status fbp1_tlv_put_bytes(
    fbp1_tlv_builder *builder,
    uint16_t id,
    const uint8_t *value,
    uint16_t value_size
);
fbp1_status fbp1_tlv_put_string(
    fbp1_tlv_builder *builder,
    uint16_t id,
    const char *value
);

size_t fbp1_tlv_builder_size(const fbp1_tlv_builder *builder);
fbp1_status fbp1_tlv_builder_status(const fbp1_tlv_builder *builder);

int fbp1_utf8_validate(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* FBP_WIRE_H */
