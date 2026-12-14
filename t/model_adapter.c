// Prints what libmaxminddb returns for a database, in the text form that the
// model of the MaxMind DB specification also prints. A comparison of the two
// outputs shows each place where the library and the model differ. The
// MaxMind-DB repository has the model and the program that compares the
// outputs. Its file conformance/README.md describes the commands and the
// output lines.
//
// The build systems do not build this program. To build it, compile this file
// with src/maxminddb.c and src/data-pool.c. Use the include directories
// include and src and the directory of maxminddb_config.h, and define
// PACKAGE_VERSION.
//
// Usage: model_adapter <database>, with the commands on the standard input:
//
//   L <address>                 look up the address and decode the whole entry
//   P <address> <hex key>...    look up the address, and then look up the path
//                               with MMDB_aget_value()
#ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
#endif

#include "canonical_text.h"
#include "maxminddb.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_metadata(MMDB_s *mmdb);
static void run_command(MMDB_s *mmdb, char *line);
static void print_entry(MMDB_entry_s *entry);
static char *unhex(const char *hex);
static const char *error_class(int status);

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: model_adapter <database>\n");
        return 2;
    }

    MMDB_s mmdb;
    int status = MMDB_open(argv[1], MMDB_MODE_MMAP, &mmdb);
    if (status != MMDB_SUCCESS) {
        printf("OPEN err %s\n", error_class(status));
        return 0;
    }
    printf("OPEN ok\n");
    print_metadata(&mmdb);

    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, stdin) > 0) {
        line[strcspn(line, "\n")] = '\0';
        run_command(&mmdb, line);
    }
    free(line);

    MMDB_close(&mmdb);
    return 0;
}

static void print_metadata(MMDB_s *mmdb) {
    const MMDB_metadata_s *metadata = &mmdb->metadata;

    printf("META nc=%u rs=%u ipv=%u type=",
           metadata->node_count,
           metadata->record_size,
           metadata->ip_version);
    canonical_text_hex(stdout,
                       (const uint8_t *)metadata->database_type,
                       (uint32_t)strlen(metadata->database_type));
    printf(" langs=");
    for (size_t i = 0; i < metadata->languages.count; i++) {
        printf(i ? "," : "");
        canonical_text_hex(stdout,
                           (const uint8_t *)metadata->languages.names[i],
                           (uint32_t)strlen(metadata->languages.names[i]));
    }
    printf(" major=%u minor=%u epoch=%" PRIu64 " desc=",
           metadata->binary_format_major_version,
           metadata->binary_format_minor_version,
           metadata->build_epoch);
    for (size_t i = 0; i < metadata->description.count; i++) {
        const MMDB_description_s *description =
            metadata->description.descriptions[i];
        printf(i ? "," : "");
        canonical_text_hex(stdout,
                           (const uint8_t *)description->language,
                           (uint32_t)strlen(description->language));
        printf("=");
        canonical_text_hex(stdout,
                           (const uint8_t *)description->description,
                           (uint32_t)strlen(description->description));
    }
    printf("\n");

    printf("METALIST ");
    MMDB_entry_data_list_s *list = NULL;
    int status = MMDB_get_metadata_as_entry_data_list(mmdb, &list);
    if (status != MMDB_SUCCESS) {
        printf("err %s\n", error_class(status));
        return;
    }
    printf("ok ");
    canonical_text_list(stdout, list);
    printf("\n");
    MMDB_free_entry_data_list(list);
}

static void run_command(MMDB_s *mmdb, char *line) {
    char *save = NULL;
    char *command = strtok_r(line, " ", &save);
    char *address = strtok_r(NULL, " ", &save);
    if (command == NULL || address == NULL) {
        return;
    }
    printf("%s %s", command, address);

    char *path[64] = {0};
    int path_length = 0;
    char *element;
    while (path_length < 63 && (element = strtok_r(NULL, " ", &save)) != NULL) {
        printf(" %s", element);
        path[path_length++] = unhex(element);
    }

    int gai_error = 0, mmdb_error = 0;
    MMDB_lookup_result_s result =
        MMDB_lookup_string(mmdb, address, &gai_error, &mmdb_error);
    if (gai_error != 0) {
        printf(" gaierr\n");
    } else if (mmdb_error != MMDB_SUCCESS) {
        printf(" err %s\n", error_class(mmdb_error));
    } else if (!result.found_entry) {
        printf(" notfound %u\n", result.netmask);
    } else if (command[0] == 'L') {
        printf(" found %u %u ", result.netmask, result.entry.offset);
        print_entry(&result.entry);
        printf("\n");
    } else {
        MMDB_entry_data_s value;
        int status =
            MMDB_aget_value(&result.entry, &value, (const char *const *)path);
        printf(" -> ");
        if (status != MMDB_SUCCESS) {
            printf("err %s\n", error_class(status));
        } else if (value.type == MMDB_DATA_TYPE_MAP ||
                   value.type == MMDB_DATA_TYPE_ARRAY) {
            MMDB_entry_s entry = {.mmdb = mmdb, .offset = value.offset};
            print_entry(&entry);
            printf("\n");
        } else {
            printf("ok ");
            canonical_text_scalar(stdout, &value);
            printf("\n");
        }
    }

    for (int i = 0; i < path_length; i++) {
        free(path[i]);
    }
}

static void print_entry(MMDB_entry_s *entry) {
    MMDB_entry_data_list_s *list = NULL;
    int status = MMDB_get_entry_data_list(entry, &list);
    if (status != MMDB_SUCCESS) {
        printf("err %s", error_class(status));
        return;
    }
    printf("ok ");
    canonical_text_list(stdout, list);
    MMDB_free_entry_data_list(list);
}

// Returns the bytes that hex gives, with a NUL byte after them. The caller
// must free the result.
static char *unhex(const char *hex) {
    size_t size = strlen(hex) / 2;
    char *bytes = calloc(size + 1, 1);
    if (bytes == NULL) {
        abort();
    }
    for (size_t i = 0; i < size; i++) {
        unsigned byte;
        if (sscanf(hex + 2 * i, "%2x", &byte) != 1) {
            abort();
        }
        bytes[i] = (char)byte;
    }
    return bytes;
}

static const char *error_class(int status) {
    static char other[32];
    switch (status) {
        case MMDB_CORRUPT_SEARCH_TREE_ERROR:
            return "tree";
        case MMDB_INVALID_METADATA_ERROR:
            return "metadata";
        case MMDB_UNKNOWN_DATABASE_FORMAT_ERROR:
            return "format";
        case MMDB_INVALID_DATA_ERROR:
            return "data";
        case MMDB_DECODER_LIMIT_ERROR:
            return "limit";
        case MMDB_LOOKUP_PATH_DOES_NOT_MATCH_DATA_ERROR:
            return "nomatch";
        case MMDB_IPV6_LOOKUP_IN_IPV4_DATABASE_ERROR:
            return "v6in4";
        default:
            snprintf(other, sizeof(other), "c%d", status);
            return other;
    }
}
