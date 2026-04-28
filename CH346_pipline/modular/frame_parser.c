#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frame_parser.h"

static bool parser_reserve(frame_parser_t *parser, size_t extra)
{
    size_t needed = parser->length + extra;
    uint8_t *new_buffer;
    size_t new_capacity;

    if (needed <= parser->capacity)
        return true;

    new_capacity = parser->capacity;
    while (new_capacity < needed)
        new_capacity *= 2;

    new_buffer = realloc(parser->buffer, new_capacity);
    if (new_buffer == NULL)
        return false;

    parser->buffer = new_buffer;
    parser->capacity = new_capacity;
    return true;
}

static size_t align_up(size_t value, uint32_t alignment)
{
    if (alignment == 0)
        return value;
    return ((value + alignment - 1u) / alignment) * alignment;
}

static bool frame_is_valid(const frame_parser_t *parser, const frame_header_t *header)
{
    if (memcmp(header->magic, parser->expected_magic, sizeof(header->magic)) != 0)
        return false;
    if (header->payload_bytes == 0 || (header->payload_bytes % sizeof(int16_t)) != 0)
        return false;
    if (parser->expected_payload_bytes != 0 && header->payload_bytes != parser->expected_payload_bytes)
        return false;
    return true;
}

bool frame_parser_init(frame_parser_t *parser, const uint8_t expected_magic[8],
                       uint32_t expected_tail_magic, uint32_t frame_alignment,
                       uint32_t expected_payload_bytes, size_t capacity)
{
    parser->buffer = malloc(capacity);
    if (parser->buffer == NULL)
        return false;

    parser->length = 0;
    parser->capacity = capacity;
    memcpy(parser->expected_magic, expected_magic, sizeof(parser->expected_magic));
    parser->expected_tail_magic = expected_tail_magic;
    parser->frame_alignment = frame_alignment;
    parser->expected_payload_bytes = expected_payload_bytes;
    parser->good_frames = 0;
    parser->bad_frames = 0;
    parser->sync_losses = 0;
    parser->skipped_bytes = 0;
    parser->crc_errors = 0;
    parser->tail_errors = 0;
    parser->bytes_consumed = 0;
    return true;
}

void frame_parser_deinit(frame_parser_t *parser)
{
    free(parser->buffer);
    parser->buffer = NULL;
    parser->length = 0;
    parser->capacity = 0;
}

uint32_t frame_parser_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int bit;

    for (i = 0; i < len; ++i) {
        crc ^= data[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (-(int32_t)(crc & 1u)));
    }
    return ~crc;
}

bool frame_parser_consume(frame_parser_t *parser, const uint8_t *data, size_t len,
                          frame_handler_fn handler, void *user_data)
{
    size_t offset = 0;

    if (!parser_reserve(parser, len))
        return false;

    memcpy(parser->buffer + parser->length, data, len);
    parser->length += len;

    while (parser->length - offset >= sizeof(frame_header_t)) {
        frame_header_t header;
        size_t raw_frame_size;
        size_t total_frame_size;
        uint32_t crc;
        uint32_t tail_magic;
        parsed_frame_t parsed;

        memcpy(&header, parser->buffer + offset, sizeof(header));
        if (!frame_is_valid(parser, &header)) {
            ++offset;
            ++parser->skipped_bytes;
            continue;
        }

        raw_frame_size = sizeof(frame_header_t) + header.payload_bytes + sizeof(uint32_t);
        total_frame_size = align_up(raw_frame_size, parser->frame_alignment);
        if (parser->length - offset < total_frame_size)
            break;

        crc = frame_parser_crc32(parser->buffer + offset + sizeof(frame_header_t), header.payload_bytes);
        if (crc != header.payload_crc32) {
            ++offset;
            ++parser->bad_frames;
            ++parser->crc_errors;
            continue;
        }

        memcpy(&tail_magic,
               parser->buffer + offset + sizeof(frame_header_t) + header.payload_bytes,
               sizeof(tail_magic));
        if (tail_magic != parser->expected_tail_magic) {
            ++offset;
            ++parser->bad_frames;
            ++parser->tail_errors;
            continue;
        }

        if (offset > 0)
            ++parser->sync_losses;

        parsed.header = header;
        parsed.samples = (const int16_t *)(parser->buffer + offset + sizeof(frame_header_t));
        parsed.sample_count = header.payload_bytes / sizeof(int16_t);
        parsed.tail_magic = tail_magic;
        parsed.raw_frame_size = raw_frame_size;
        parsed.aligned_frame_size = total_frame_size;
        handler(&parsed, user_data);
        ++parser->good_frames;
        offset += total_frame_size;
    }

    if (offset > 0) {
        memmove(parser->buffer, parser->buffer + offset, parser->length - offset);
        parser->length -= offset;
        parser->bytes_consumed += offset;
    }

    return true;
}
