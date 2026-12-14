#ifndef CANONICAL_TEXT_H
#define CANONICAL_TEXT_H

// The canonical text of a value: a text form that keeps the type of each
// value. The MaxMind-DB repository describes it in conformance/README.md. The
// functions are static so that a test program and the model adapter can use
// them without a change to the build.

#include "maxminddb.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static MMDB_entry_data_list_s *
canonical_text_list(FILE *stream, MMDB_entry_data_list_s *list);
static void canonical_text_scalar(FILE *stream, const MMDB_entry_data_s *value);
static void
canonical_text_hex(FILE *stream, const uint8_t *bytes, uint32_t size);

// Prints the value that starts at list and returns the entry after it.
static MMDB_entry_data_list_s *
canonical_text_list(FILE *stream, MMDB_entry_data_list_s *list) {
    if (list == NULL) {
        fprintf(stream, "?short");
        return NULL;
    }

    uint32_t size = list->entry_data.data_size;
    if (list->entry_data.type == MMDB_DATA_TYPE_MAP) {
        fprintf(stream, "m{");
        list = list->next;
        for (uint32_t i = 0; i < size; i++) {
            fprintf(stream, i ? "," : "");
            if (list == NULL) {
                fprintf(stream, "?short");
                return NULL;
            }
            canonical_text_scalar(stream, &list->entry_data);
            fprintf(stream, "=");
            list = canonical_text_list(stream, list->next);
        }
        fprintf(stream, "}");
        return list;
    }
    if (list->entry_data.type == MMDB_DATA_TYPE_ARRAY) {
        fprintf(stream, "a[");
        list = list->next;
        for (uint32_t i = 0; i < size; i++) {
            fprintf(stream, i ? "," : "");
            list = canonical_text_list(stream, list);
        }
        fprintf(stream, "]");
        return list;
    }

    canonical_text_scalar(stream, &list->entry_data);
    return list->next;
}

static void canonical_text_scalar(FILE *stream,
                                  const MMDB_entry_data_s *value) {
    switch (value->type) {
        case MMDB_DATA_TYPE_UTF8_STRING:
            fprintf(stream, "s:");
            canonical_text_hex(
                stream, (const uint8_t *)value->utf8_string, value->data_size);
            break;
        case MMDB_DATA_TYPE_BYTES:
            fprintf(stream, "y:");
            canonical_text_hex(stream, value->bytes, value->data_size);
            break;
        case MMDB_DATA_TYPE_DOUBLE: {
            uint64_t bits;
            memcpy(&bits, &value->double_value, 8);
            fprintf(stream, "d:%016" PRIx64, bits);
        } break;
        case MMDB_DATA_TYPE_FLOAT: {
            uint32_t bits;
            memcpy(&bits, &value->float_value, 4);
            fprintf(stream, "f:%08" PRIx32, bits);
        } break;
        case MMDB_DATA_TYPE_UINT16:
            fprintf(stream, "u16:%u", value->uint16);
            break;
        case MMDB_DATA_TYPE_UINT32:
            fprintf(stream, "u32:%u", value->uint32);
            break;
        case MMDB_DATA_TYPE_INT32:
            fprintf(stream, "i32:%d", value->int32);
            break;
        case MMDB_DATA_TYPE_UINT64:
            fprintf(stream, "u64:%" PRIu64, value->uint64);
            break;
        case MMDB_DATA_TYPE_UINT128:
#if MMDB_UINT128_IS_BYTE_ARRAY
            fprintf(stream, "u128:");
            canonical_text_hex(stream, value->uint128, 16);
#else
            fprintf(stream,
                    "u128:%016" PRIx64 "%016" PRIx64,
                    (uint64_t)(value->uint128 >> 64),
                    (uint64_t)value->uint128);
#endif
            break;
        case MMDB_DATA_TYPE_BOOLEAN:
            fprintf(stream, "b:%d", value->boolean ? 1 : 0);
            break;
        default:
            fprintf(stream, "?type%u", value->type);
    }
}

static void
canonical_text_hex(FILE *stream, const uint8_t *bytes, uint32_t size) {
    for (uint32_t i = 0; i < size; i++) {
        fprintf(stream, "%02x", bytes[i]);
    }
}

#endif /* CANONICAL_TEXT_H */
