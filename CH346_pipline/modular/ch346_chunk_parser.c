#include <string.h>
#include "ch346_chunk_parser.h"

#define CH346_MAX_CHUNK_LEN 512u

static uint32_t read_le32(const uint8_t *data)
{
    return ((uint32_t)data[0]) |
           ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) |
           ((uint32_t)data[3] << 24u);
}

void ch346_chunk_parser_init(ch346_chunk_parser_t *parser)
{
    memset(parser, 0, sizeof(*parser));
}

bool ch346_chunk_parser_consume(ch346_chunk_parser_t *parser, const uint8_t *data, size_t len,
                                ch346_chunk_handler_fn handler, void *user_data)
{
    size_t offset = 0;

    while (offset < len) {
        if (!parser->reading_chunk) {
            while (parser->header_bytes < sizeof(parser->header) && offset < len)
                parser->header[parser->header_bytes++] = data[offset++];

            if (parser->header_bytes < sizeof(parser->header))
                break;

            parser->chunk_length = read_le32(parser->header);
            parser->header_bytes = 0;
            parser->chunk_bytes_read = 0;
            if (parser->chunk_length == 0 || parser->chunk_length > CH346_MAX_CHUNK_LEN) {
                parser->invalid_headers++;
                return false;
            }
            parser->reading_chunk = true;
        }

        if (parser->reading_chunk) {
            uint32_t remaining = parser->chunk_length - parser->chunk_bytes_read;
            size_t to_emit = (size_t)remaining;

            if (to_emit > (len - offset))
                to_emit = len - offset;

            if (to_emit > 0 && !handler(data + offset, to_emit, user_data))
                return false;

            offset += to_emit;
            parser->chunk_bytes_read += (uint32_t)to_emit;

            if (parser->chunk_bytes_read == parser->chunk_length) {
                parser->reading_chunk = false;
                parser->chunks_emitted++;
            }
        }
    }

    return true;
}
