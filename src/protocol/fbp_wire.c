#include "fbp_wire.h"

#include <string.h>

static const uint8_t k_magic[4] = {'F', 'B', 'P', '1'};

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

static void write_u16_be(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

static void write_u32_be(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

static void write_u64_be(uint8_t *p, uint64_t value)
{
    write_u32_be(p, (uint32_t)(value >> 32));
    write_u32_be(p + 4, (uint32_t)value);
}

static uint32_t crc32c_update(uint32_t crc, const uint8_t *data, size_t size)
{
    size_t i;
    unsigned bit;

    for (i = 0; i < size; i++) {
        crc ^= data[i];
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0x82F63B78u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return crc;
}

uint32_t fbp1_crc32c(const void *data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32c_update(crc, (const uint8_t *)data, size);
    return crc ^ 0xFFFFFFFFu;
}

static fbp1_status validate_tlvs(const uint8_t *payload, size_t payload_size)
{
    size_t offset = 0;
    size_t previous[FBP1_MAX_TLVS];
    uint16_t previous_ids[FBP1_MAX_TLVS];
    uint32_t count = 0;

    while (offset < payload_size) {
        uint16_t field_id;
        uint16_t field_size;
        uint32_t i;
        size_t remaining = payload_size - offset;
        size_t next;

        if (remaining < 4) {
            return FBP1_ERR_BAD_TLV;
        }
        field_id = read_u16_be(payload + offset);
        field_size = read_u16_be(payload + offset + 2);
        if (field_id == 0 || (size_t)field_size > remaining - 4) {
            return FBP1_ERR_BAD_TLV;
        }
        if (count >= FBP1_MAX_TLVS) {
            return FBP1_ERR_FIELD_TOO_LARGE;
        }
        for (i = 0; i < count; i++) {
            if (previous_ids[i] == field_id) {
                return FBP1_ERR_BAD_TLV;
            }
        }
        previous[count] = offset;
        previous_ids[count] = field_id;
        count++;
        next = offset + 4u + field_size;
        offset = next;
    }

    (void)previous;
    return FBP1_OK;
}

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
)
{
    uint32_t payload_crc;
    uint32_t header_crc;
    uint32_t zero = 0;
    size_t total;

    if (buffer == NULL || written_size == NULL) {
        return FBP1_ERR_BAD_HEADER;
    }
    if (flags & 0xF8u) {
        return FBP1_ERR_BAD_HEADER;
    }
    if (payload_len > FBP1_MAX_FRAME_SIZE - FBP1_HEADER_SIZE ||
        (payload_len != 0 && payload == NULL)) {
        return FBP1_ERR_FIELD_TOO_LARGE;
    }
    total = FBP1_HEADER_SIZE + (size_t)payload_len;
    if (capacity < total) {
        return FBP1_ERR_BACKPRESSURE;
    }
    if (payload_len != 0) {
        fbp1_status tlv_status = validate_tlvs(payload, payload_len);
        if (tlv_status != FBP1_OK) {
            return tlv_status;
        }
    }

    memset(buffer, 0, total);
    memcpy(buffer, k_magic, sizeof(k_magic));
    buffer[4] = FBP1_VERSION_MAJOR;
    buffer[5] = FBP1_VERSION_MINOR;
    buffer[6] = message_type;
    buffer[7] = flags;
    write_u16_be(buffer + 8, FBP1_HEADER_SIZE);
    write_u32_be(buffer + 12, payload_len);
    write_u64_be(buffer + 16, seq);
    write_u64_be(buffer + 24, generation);
    write_u64_be(buffer + 32, send_time_us);
    if (payload_len != 0) {
        memcpy(buffer + FBP1_HEADER_SIZE, payload, payload_len);
    }
    payload_crc = fbp1_crc32c(buffer + FBP1_HEADER_SIZE, payload_len);
    write_u32_be(buffer + 40, payload_crc);
    header_crc = crc32c_update(0xFFFFFFFFu, buffer, 44);
    header_crc = crc32c_update(header_crc, (const uint8_t *)&zero, 4);
    write_u32_be(buffer + 44, header_crc ^ 0xFFFFFFFFu);
    *written_size = total;
    return FBP1_OK;
}

fbp1_status fbp1_frame_validate(
    const uint8_t *frame,
    size_t frame_size,
    fbp1_frame_info *out_info
)
{
    fbp1_frame_info info;
    uint32_t expected_header_crc;
    uint32_t header_crc_state;
    uint32_t expected_payload_crc;
    uint32_t zero = 0;
    fbp1_status tlv_status;

    if (frame == NULL || frame_size < FBP1_HEADER_SIZE) {
        return FBP1_ERR_BAD_HEADER;
    }
    if (memcmp(frame, k_magic, sizeof(k_magic)) != 0) {
        return FBP1_ERR_BAD_MAGIC;
    }
    if (frame[4] != FBP1_VERSION_MAJOR) {
        return FBP1_ERR_BAD_VERSION;
    }
    if (frame[7] & 0xF8u) {
        return FBP1_ERR_BAD_HEADER;
    }
    if (read_u16_be(frame + 8) != FBP1_HEADER_SIZE ||
        read_u16_be(frame + 10) != 0) {
        return FBP1_ERR_BAD_HEADER;
    }
    info.version_major = frame[4];
    info.version_minor = frame[5];
    info.message_type = frame[6];
    info.flags = frame[7];
    info.header_len = read_u16_be(frame + 8);
    info.payload_len = read_u32_be(frame + 12);
    info.seq = read_u64_be(frame + 16);
    info.generation = read_u64_be(frame + 24);
    info.send_time_us = read_u64_be(frame + 32);
    info.payload_crc32c = read_u32_be(frame + 40);
    info.header_crc32c = read_u32_be(frame + 44);
    info.payload = frame + FBP1_HEADER_SIZE;

    if (info.payload_len > FBP1_MAX_FRAME_SIZE - FBP1_HEADER_SIZE ||
        (size_t)info.payload_len != frame_size - FBP1_HEADER_SIZE) {
        return FBP1_ERR_BAD_HEADER;
    }
    header_crc_state = crc32c_update(0xFFFFFFFFu, frame, 44);
    header_crc_state = crc32c_update(header_crc_state, (const uint8_t *)&zero, 4);
    expected_header_crc = header_crc_state ^ 0xFFFFFFFFu;
    if (expected_header_crc != info.header_crc32c) {
        return FBP1_ERR_BAD_CRC;
    }
    expected_payload_crc = fbp1_crc32c(info.payload, info.payload_len);
    if (expected_payload_crc != info.payload_crc32c) {
        return FBP1_ERR_BAD_CRC;
    }
    tlv_status = validate_tlvs(info.payload, info.payload_len);
    if (tlv_status != FBP1_OK) {
        return tlv_status;
    }
    if (out_info != NULL) {
        *out_info = info;
    }
    return FBP1_OK;
}

void fbp1_tlv_iter_init(
    fbp1_tlv_iter *iter,
    const uint8_t *payload,
    size_t payload_size
)
{
    if (iter == NULL) {
        return;
    }
    iter->payload = payload;
    iter->payload_size = payload_size;
    iter->offset = 0;
}

fbp1_status fbp1_tlv_iter_next(
    fbp1_tlv_iter *iter,
    uint16_t *out_field_id,
    const uint8_t **out_value,
    uint16_t *out_value_size
)
{
    uint16_t field_id;
    uint16_t field_size;
    size_t remaining;

    if (iter == NULL || out_field_id == NULL ||
        out_value == NULL || out_value_size == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    if (iter->offset == iter->payload_size) {
        *out_field_id = 0;
        *out_value = NULL;
        *out_value_size = 0;
        return FBP1_OK;
    }
    remaining = iter->payload_size - iter->offset;
    if (remaining < 4) {
        return FBP1_ERR_BAD_TLV;
    }
    field_id = read_u16_be(iter->payload + iter->offset);
    field_size = read_u16_be(iter->payload + iter->offset + 2);
    if (field_id == 0 || (size_t)field_size > remaining - 4) {
        return FBP1_ERR_BAD_TLV;
    }
    *out_field_id = field_id;
    *out_value = iter->payload + iter->offset + 4;
    *out_value_size = field_size;
    iter->offset += 4u + field_size;
    return FBP1_OK;
}

static int builder_has_id(const fbp1_tlv_builder *builder, uint16_t id)
{
    size_t offset = 0;

    while (offset + 4 <= builder->size) {
        uint16_t current_id = read_u16_be(builder->buffer + offset);
        uint16_t current_size = read_u16_be(builder->buffer + offset + 2);
        if (current_id == id) {
            return 1;
        }
        offset += 4u + current_size;
    }
    return 0;
}

void fbp1_tlv_builder_init(
    fbp1_tlv_builder *builder,
    uint8_t *buffer,
    size_t capacity
)
{
    if (builder == NULL) {
        return;
    }
    builder->buffer = buffer;
    builder->capacity = capacity;
    builder->size = 0;
    builder->count = 0;
    builder->error = (buffer == NULL && capacity != 0) ? FBP1_ERR_INTERNAL : FBP1_OK;
}

fbp1_status fbp1_tlv_put_bytes(
    fbp1_tlv_builder *builder,
    uint16_t id,
    const uint8_t *value,
    uint16_t value_size
)
{
    size_t needed;

    if (builder == NULL) {
        return FBP1_ERR_INTERNAL;
    }
    if (builder->error != FBP1_OK) {
        return builder->error;
    }
    if (id == 0 || builder->count >= FBP1_MAX_TLVS ||
        (value_size != 0 && value == NULL)) {
        builder->error = FBP1_ERR_BAD_TLV;
        return builder->error;
    }
    if (builder_has_id(builder, id)) {
        builder->error = FBP1_ERR_BAD_TLV;
        return builder->error;
    }
    needed = 4u + value_size;
    if (builder->size > builder->capacity ||
        needed > builder->capacity - builder->size) {
        builder->error = FBP1_ERR_BACKPRESSURE;
        return builder->error;
    }
    write_u16_be(builder->buffer + builder->size, id);
    write_u16_be(builder->buffer + builder->size + 2, value_size);
    if (value_size != 0) {
        memcpy(builder->buffer + builder->size + 4, value, value_size);
    }
    builder->size += needed;
    builder->count++;
    return FBP1_OK;
}

fbp1_status fbp1_tlv_put_u8(fbp1_tlv_builder *builder, uint16_t id, uint8_t value)
{
    return fbp1_tlv_put_bytes(builder, id, &value, 1);
}

fbp1_status fbp1_tlv_put_u16(fbp1_tlv_builder *builder, uint16_t id, uint16_t value)
{
    uint8_t encoded[2];
    write_u16_be(encoded, value);
    return fbp1_tlv_put_bytes(builder, id, encoded, sizeof(encoded));
}

fbp1_status fbp1_tlv_put_u32(fbp1_tlv_builder *builder, uint16_t id, uint32_t value)
{
    uint8_t encoded[4];
    write_u32_be(encoded, value);
    return fbp1_tlv_put_bytes(builder, id, encoded, sizeof(encoded));
}

fbp1_status fbp1_tlv_put_u64(fbp1_tlv_builder *builder, uint16_t id, uint64_t value)
{
    uint8_t encoded[8];
    write_u64_be(encoded, value);
    return fbp1_tlv_put_bytes(builder, id, encoded, sizeof(encoded));
}

fbp1_status fbp1_tlv_put_i16(fbp1_tlv_builder *builder, uint16_t id, int16_t value)
{
    return fbp1_tlv_put_u16(builder, id, (uint16_t)value);
}

fbp1_status fbp1_tlv_put_string(
    fbp1_tlv_builder *builder,
    uint16_t id,
    const char *value
)
{
    size_t size;

    if (value == NULL) {
        if (builder != NULL) {
            builder->error = FBP1_ERR_BAD_TLV;
        }
        return FBP1_ERR_BAD_TLV;
    }
    size = strlen(value);
    if (size > FBP1_MAX_TEXT_SIZE || size > UINT16_MAX) {
        if (builder != NULL) {
            builder->error = FBP1_ERR_FIELD_TOO_LARGE;
        }
        return FBP1_ERR_FIELD_TOO_LARGE;
    }
    if (!fbp1_utf8_validate((const uint8_t *)value, size)) {
        if (builder != NULL) {
            builder->error = FBP1_ERR_BAD_TLV;
        }
        return FBP1_ERR_BAD_TLV;
    }
    return fbp1_tlv_put_bytes(builder, id, (const uint8_t *)value, (uint16_t)size);
}

size_t fbp1_tlv_builder_size(const fbp1_tlv_builder *builder)
{
    return builder == NULL ? 0 : builder->size;
}

fbp1_status fbp1_tlv_builder_status(const fbp1_tlv_builder *builder)
{
    return builder == NULL ? FBP1_ERR_INTERNAL : builder->error;
}

int fbp1_utf8_validate(const uint8_t *data, size_t size)
{
    size_t i = 0;

    if (data == NULL && size != 0) {
        return 0;
    }
    while (i < size) {
        uint32_t codepoint;
        uint8_t first = data[i++];

        if (first <= 0x7F) {
            continue;
        }
        if (first >= 0xC2 && first <= 0xDF) {
            if (i >= size || (data[i] & 0xC0u) != 0x80u) {
                return 0;
            }
            i++;
            continue;
        }
        if (first >= 0xE0 && first <= 0xEF) {
            if (i + 1 >= size ||
                (data[i] & 0xC0u) != 0x80u ||
                (data[i + 1] & 0xC0u) != 0x80u ||
                (first == 0xE0 && data[i] < 0xA0u) ||
                (first == 0xED && data[i] >= 0xA0u)) {
                return 0;
            }
            i += 2;
            continue;
        }
        if (first >= 0xF0 && first <= 0xF4) {
            if (i + 2 >= size ||
                (data[i] & 0xC0u) != 0x80u ||
                (data[i + 1] & 0xC0u) != 0x80u ||
                (data[i + 2] & 0xC0u) != 0x80u ||
                (first == 0xF0 && data[i] < 0x90u) ||
                (first == 0xF4 && data[i] >= 0x90u)) {
                return 0;
            }
            codepoint = ((uint32_t)(first & 0x07u) << 18) |
                        ((uint32_t)(data[i] & 0x3Fu) << 12) |
                        ((uint32_t)(data[i + 1] & 0x3Fu) << 6) |
                        (uint32_t)(data[i + 2] & 0x3Fu);
            if (codepoint > 0x10FFFFu) {
                return 0;
            }
            i += 3;
            continue;
        }
        return 0;
    }
    return 1;
}
