#ifndef CH346_CHUNK_PARSER_H
#define CH346_CHUNK_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t header[4];
    size_t header_bytes;
    uint32_t chunk_length;
    uint32_t chunk_bytes_read;
    bool reading_chunk;
    uint64_t chunks_emitted;
    uint64_t invalid_headers;
} ch346_chunk_parser_t;

typedef bool (*ch346_chunk_handler_fn)(const uint8_t *data, size_t len, void *user_data);

void ch346_chunk_parser_init(ch346_chunk_parser_t *parser);
bool ch346_chunk_parser_consume(ch346_chunk_parser_t *parser, const uint8_t *data, size_t len,
                                ch346_chunk_handler_fn handler, void *user_data);

#endif
