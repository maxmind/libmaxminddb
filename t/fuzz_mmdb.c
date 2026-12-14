#ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
#endif

#include "maxminddb-compat-util.h"
#include "maxminddb.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define kMinInputLength 2
#define kMaxInputLength (256 * 1024)

// These bound the work for one input.
#define kMaxAddresses 8
#define kMaxEntries 16
#define kMaxKeys 8
#define kMaxKeyLength 64
#define kMaxNodeSteps 256

typedef struct fuzz_state_s {
    // The data section offsets of the entries that were checked.
    uint32_t seen[kMaxEntries];
    size_t seen_count;
} fuzz_state_s;

extern int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
static void
exercise_database(MMDB_s *const mmdb, const uint8_t *data, size_t size);
static void check_metadata(const MMDB_s *const mmdb);
static void check_strings(const MMDB_s *const mmdb, fuzz_state_s *const state);
static void check_nodes(const MMDB_s *const mmdb,
                        fuzz_state_s *const state,
                        const uint8_t *data,
                        size_t size);
static void check_addresses(const MMDB_s *const mmdb,
                            fuzz_state_s *const state,
                            const uint8_t *data,
                            size_t size);
static void check_address(const MMDB_s *const mmdb,
                          fuzz_state_s *const state,
                          const uint8_t *const address);
static MMDB_lookup_result_s lookup_sockaddr(const MMDB_s *const mmdb,
                                            fuzz_state_s *const state,
                                            const struct sockaddr *const sa,
                                            int *const mmdb_error);
static void check_entry(fuzz_state_s *const state, MMDB_entry_s *const entry);
static size_t collect_keys(MMDB_entry_data_list_s *list, char **const keys);
static void
check_paths(MMDB_entry_s *const entry, char **const keys, size_t key_count);
static void check_path(MMDB_entry_s *const entry,
                       const char *const *const path);
static FILE *sink(void);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    int status;
    MMDB_s mmdb;
    char filename[] = "/tmp/libfuzzer.XXXXXX";

    if (size < kMinInputLength || size > kMaxInputLength) {
        return 0;
    }

    int const fd = mkstemp(filename);
    if (fd == -1) {
        abort();
    }
    FILE *const fp = fdopen(fd, "wb");
    if (!fp) {
        close(fd);
        unlink(filename);
        abort();
    }

    size_t const written = fwrite(data, sizeof(uint8_t), size, fp);
    int const close_status = fclose(fp);
    if (written != size || close_status != 0) {
        unlink(filename);
        abort();
    }

    status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    (void)MMDB_strerror(status);
    if (status == MMDB_SUCCESS) {
        exercise_database(&mmdb, data, size);
        MMDB_close(&mmdb);
    }

    if (unlink(filename) != 0) {
        abort();
    }
    return 0;
}

static void
exercise_database(MMDB_s *const mmdb, const uint8_t *data, size_t size) {
    fuzz_state_s state = {.seen_count = 0};

    check_metadata(mmdb);
    check_strings(mmdb, &state);
    check_nodes(mmdb, &state, data, size);
    check_addresses(mmdb, &state, data, size);
}

static void check_metadata(const MMDB_s *const mmdb) {
    MMDB_entry_data_list_s *list = NULL;
    if (MMDB_get_metadata_as_entry_data_list(mmdb, &list) != MMDB_SUCCESS) {
        return;
    }
    MMDB_dump_entry_data_list(sink(), list, 2);
    MMDB_free_entry_data_list(list);
}

static void check_strings(const MMDB_s *const mmdb, fuzz_state_s *const state) {
    static const char *const strings[] = {
        "1.1.1.1", "::1.1.1.1", "::ffff:1.1.1.1", "2001:db8::1", "not an IP"};

    for (size_t i = 0; i < sizeof(strings) / sizeof(strings[0]); i++) {
        int gai_error, mmdb_error;
        MMDB_lookup_result_s result =
            MMDB_lookup_string(mmdb, strings[i], &gai_error, &mmdb_error);
        if (gai_error == 0 && mmdb_error == MMDB_SUCCESS &&
            result.found_entry) {
            check_entry(state, &result.entry);
        }
    }
}

// Walks down the search tree. The input selects the side at each node. This
// reaches data records that the fixed addresses do not reach.
static void check_nodes(const MMDB_s *const mmdb,
                        fuzz_state_s *const state,
                        const uint8_t *data,
                        size_t size) {
    MMDB_search_node_s node;

    // The first is not a node number. The second is the last node.
    MMDB_read_node(mmdb, mmdb->metadata.node_count, &node);
    MMDB_read_node(mmdb, mmdb->metadata.node_count - 1, &node);

    uint32_t node_number = 0;
    for (size_t step = 0; step < kMaxNodeSteps; step++) {
        if (MMDB_read_node(mmdb, node_number, &node) != MMDB_SUCCESS) {
            return;
        }

        if (node.left_record_type == MMDB_RECORD_TYPE_DATA) {
            check_entry(state, &node.left_record_entry);
        }
        if (node.right_record_type == MMDB_RECORD_TYPE_DATA) {
            check_entry(state, &node.right_record_entry);
        }

        bool right = (data[(step / 8) % size] >> (step % 8)) & 1;
        bool left_is_node =
            node.left_record_type == MMDB_RECORD_TYPE_SEARCH_NODE;
        bool right_is_node =
            node.right_record_type == MMDB_RECORD_TYPE_SEARCH_NODE;
        if (right_is_node && (right || !left_is_node)) {
            node_number = (uint32_t)node.right_record;
        } else if (left_is_node) {
            node_number = (uint32_t)node.left_record;
        } else {
            return;
        }
    }
}

static void check_addresses(const MMDB_s *const mmdb,
                            fuzz_state_s *const state,
                            const uint8_t *data,
                            size_t size) {
    // The library must reject an address family that it does not know.
    struct sockaddr unknown_family = {.sa_family = AF_UNSPEC};
    int mmdb_error;
    lookup_sockaddr(mmdb, state, &unknown_family, &mmdb_error);

    uint8_t address[16];
    memset(address, 0, sizeof(address));
    check_address(mmdb, state, address);
    memset(address, 0xff, sizeof(address));
    check_address(mmdb, state, address);

    // Take the other addresses from places across the input.
    for (size_t i = 0; i < kMaxAddresses; i++) {
        size_t start = i * (size / kMaxAddresses);
        for (size_t j = 0; j < sizeof(address); j++) {
            address[j] = data[(start + j) % size];
        }
        check_address(mmdb, state, address);
    }
}

// Looks up the 16 bytes as an IPv6 address and the last 4 bytes as an IPv4
// address.
static void check_address(const MMDB_s *const mmdb,
                          fuzz_state_s *const state,
                          const uint8_t *const address) {
    int error;
    struct sockaddr_in6 ipv6 = {.sin6_family = AF_INET6};
    memcpy(ipv6.sin6_addr.s6_addr, address, 16);
    lookup_sockaddr(mmdb, state, (const struct sockaddr *)&ipv6, &error);

    int ipv4_error;
    struct sockaddr_in ipv4 = {.sin_family = AF_INET};
    memcpy(&ipv4.sin_addr.s_addr, address + 12, 4);
    MMDB_lookup_result_s ipv4_result = lookup_sockaddr(
        mmdb, state, (const struct sockaddr *)&ipv4, &ipv4_error);

    if (mmdb->metadata.ip_version != 6) {
        return;
    }

    // In an IPv6 database, the lookup of an IPv4 address starts at a cached
    // node. It must give the same result as the lookup of the same address in
    // ::/96, which starts at the root.
    int embedded_error;
    struct sockaddr_in6 embedded = {.sin6_family = AF_INET6};
    memcpy(embedded.sin6_addr.s6_addr + 12, address + 12, 4);
    MMDB_lookup_result_s embedded_result = lookup_sockaddr(
        mmdb, state, (const struct sockaddr *)&embedded, &embedded_error);

    if (ipv4_error != embedded_error) {
        abort();
    }
    if (ipv4_error != MMDB_SUCCESS) {
        return;
    }
    if (ipv4_result.found_entry != embedded_result.found_entry) {
        abort();
    }
    if (ipv4_result.found_entry &&
        (ipv4_result.netmask != embedded_result.netmask ||
         ipv4_result.entry.offset != embedded_result.entry.offset)) {
        abort();
    }
}

static MMDB_lookup_result_s lookup_sockaddr(const MMDB_s *const mmdb,
                                            fuzz_state_s *const state,
                                            const struct sockaddr *const sa,
                                            int *const mmdb_error) {
    MMDB_lookup_result_s result = MMDB_lookup_sockaddr(mmdb, sa, mmdb_error);
    if (*mmdb_error == MMDB_SUCCESS && result.found_entry) {
        check_entry(state, &result.entry);
    }
    return result;
}

// Decodes the whole entry, and then looks up paths in it. It checks each
// entry one time, and at most kMaxEntries entries for one input.
static void check_entry(fuzz_state_s *const state, MMDB_entry_s *const entry) {
    for (size_t i = 0; i < state->seen_count; i++) {
        if (state->seen[i] == entry->offset) {
            return;
        }
    }
    if (state->seen_count == kMaxEntries) {
        return;
    }
    state->seen[state->seen_count++] = entry->offset;

    char *keys[kMaxKeys];
    size_t key_count = 0;

    MMDB_entry_data_list_s *list = NULL;
    if (MMDB_get_entry_data_list(entry, &list) == MMDB_SUCCESS) {
        MMDB_dump_entry_data_list(sink(), list, 2);
        key_count = collect_keys(list, keys);
        MMDB_free_entry_data_list(list);
    }

    // The path functions decode only a part of the entry. Call them also when
    // the full decode fails.
    check_paths(entry, keys, key_count);

    for (size_t i = 0; i < key_count; i++) {
        free(keys[i]);
    }
}

// Copies the first short strings of the entry. Most of them are map keys.
static size_t collect_keys(MMDB_entry_data_list_s *list, char **const keys) {
    size_t key_count = 0;
    for (; list != NULL && key_count < kMaxKeys; list = list->next) {
        const MMDB_entry_data_s *const value = &list->entry_data;
        if (value->type != MMDB_DATA_TYPE_UTF8_STRING ||
            value->data_size == 0 || value->data_size > kMaxKeyLength ||
            memchr(value->utf8_string, '\0', value->data_size) != NULL) {
            continue;
        }
        char *key = mmdb_strndup(value->utf8_string, value->data_size);
        if (key == NULL) {
            abort();
        }
        keys[key_count++] = key;
    }
    return key_count;
}

static void
check_paths(MMDB_entry_s *const entry, char **const keys, size_t key_count) {
    static const char *const fixed[] = {"0", "1", "-1", "no such key"};
    size_t const fixed_count = sizeof(fixed) / sizeof(fixed[0]);

    for (size_t i = 0; i < fixed_count; i++) {
        const char *const path[] = {fixed[i], NULL};
        check_path(entry, path);
    }

    for (size_t i = 0; i < key_count; i++) {
        const char *const path[] = {keys[i], NULL};
        check_path(entry, path);

        for (size_t j = 0; j < fixed_count; j++) {
            const char *const nested_path[] = {keys[i], fixed[j], NULL};
            check_path(entry, nested_path);
        }
        if (i + 1 < key_count) {
            const char *const nested_path[] = {keys[i], keys[i + 1], NULL};
            check_path(entry, nested_path);
        }
    }

    // MMDB_get_value() and MMDB_vget_value() build the path for
    // MMDB_aget_value().
    MMDB_entry_data_s value;
    MMDB_get_value(entry, &value, key_count > 0 ? keys[0] : "0", NULL);
}

static void check_path(MMDB_entry_s *const entry,
                       const char *const *const path) {
    MMDB_entry_data_s value;
    int status = MMDB_aget_value(entry, &value, path);
    // The function has data for the caller only when it succeeds.
    if ((status == MMDB_SUCCESS) != value.has_data) {
        abort();
    }
}

static FILE *sink(void) {
    static FILE *stream = NULL;
    if (stream == NULL) {
        stream = fopen("/dev/null", "w");
        if (stream == NULL) {
            abort();
        }
    }
    return stream;
}
