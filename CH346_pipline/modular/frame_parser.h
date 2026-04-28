#ifndef FRAME_PARSER_H
#define FRAME_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t magic[8];
    uint32_t frame_no;
    uint32_t payload_bytes;
    uint32_t payload_crc32;
    uint32_t flags;
} frame_header_t;

typedef struct {
    frame_header_t header;
    const int16_t *samples;
    size_t sample_count;
    uint32_t tail_magic;
    size_t raw_frame_size;
    size_t aligned_frame_size;
} parsed_frame_t;

typedef struct {
    uint8_t *buffer;
    size_t length;
    size_t capacity;
    uint8_t expected_magic[8];
    uint32_t expected_tail_magic;
    uint32_t frame_alignment;
    uint32_t expected_payload_bytes;
    uint64_t good_frames;
    uint64_t bad_frames;
    uint64_t sync_losses;
    uint64_t skipped_bytes;
    uint64_t crc_errors;
    uint64_t tail_errors;
    uint64_t bytes_consumed;
} frame_parser_t;

typedef void (*frame_handler_fn)(const parsed_frame_t *frame, void *user_data);

bool frame_parser_init(frame_parser_t *parser, const uint8_t expected_magic[8],
                      uint32_t expected_tail_magic, uint32_t frame_alignment,
                      uint32_t expected_payload_bytes, size_t capacity);
void frame_parser_deinit(frame_parser_t *parser);
bool frame_parser_consume(frame_parser_t *parser, const uint8_t *data, size_t len,
                          frame_handler_fn handler, void *user_data);
uint32_t frame_parser_crc32(const uint8_t *data, size_t len);

#endif
