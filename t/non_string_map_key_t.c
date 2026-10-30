#include "maxminddb_test_helper.h"

static void test_entry_data_list(void);
static void test_metadata_as_entry_data_list(void);
static void check_entry_data_list(const char *section,
                                  size_t size,
                                  int expected_status,
                                  const char *message);

#define CHECK_ENTRY_DATA_LIST(section, status, message)                        \
    check_entry_data_list(section, sizeof(section) - 1, status, message)

int main(void) {
    plan(NO_PLAN);
    test_entry_data_list();
    test_metadata_as_entry_data_list();
    done_testing();
}

static void test_entry_data_list(void) {
    // {"k": "x"}
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x41"
                          "k"
                          "\x41"
                          "x",
                          MMDB_SUCCESS,
                          "a string key is accepted");

    // {1: "x"}, where the key is a uint16.
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\xA1\x01"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "a uint16 key is rejected");

    // A map whose key is a pointer to offset 5, followed by the value "x".
    // Offset 5 holds the string "k".
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x20\x05"
                          "\x41"
                          "x"
                          "\x41"
                          "k",
                          MMDB_SUCCESS,
                          "a key that points to a string is accepted");

    // As above, but offset 5 holds the uint16 1.
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x20\x05"
                          "\x41"
                          "x"
                          "\xA1\x01",
                          MMDB_INVALID_DATA_ERROR,
                          "a key that points to a uint16 is rejected");

    // {1: "x"}, where the key is a one-byte bytes value.
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x81\x01"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "a bytes key is rejected");

    // {true: "x"}
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x01\x07"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "a boolean key is rejected");

    // {{}: "x"}
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\xE0"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "a map key is rejected");

    // {[]: "x"}
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x00\x04"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "an array key is rejected");

    // {"k": {1: "x"}}
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x41"
                          "k"
                          "\xE1"
                          "\xA1\x01"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "a uint16 key in a nested map is rejected");

    // {"k": [{1: "x"}]}
    CHECK_ENTRY_DATA_LIST("\xE1"
                          "\x41"
                          "k"
                          "\x01\x04"
                          "\xE1"
                          "\xA1\x01"
                          "\x41"
                          "x",
                          MMDB_INVALID_DATA_ERROR,
                          "a uint16 key in a map in an array is rejected");
}

static void test_metadata_as_entry_data_list(void) {
    // {1: "x"}, where the key is a uint16.
    uint8_t metadata[] = {0xE1, 0xA1, 0x01, 0x41, 'x'};
    MMDB_s mmdb = {.metadata_section = metadata,
                   .metadata_section_size = sizeof(metadata)};
    MMDB_entry_data_list_s *entry_data_list = NULL;

    int status = MMDB_get_metadata_as_entry_data_list(&mmdb, &entry_data_list);
    cmp_ok(status,
           "==",
           MMDB_INVALID_DATA_ERROR,
           "MMDB_get_metadata_as_entry_data_list rejects a uint16 key");
    ok(entry_data_list == NULL, "the metadata list is NULL");
    MMDB_free_entry_data_list(entry_data_list);
}

static void check_entry_data_list(const char *section,
                                  size_t size,
                                  int expected_status,
                                  const char *message) {
    uint8_t *data = make_section(section, size);
    MMDB_s mmdb = {.data_section = data, .data_section_size = (uint32_t)size};
    MMDB_entry_s entry = {.mmdb = &mmdb, .offset = 0};
    MMDB_entry_data_list_s *entry_data_list = NULL;

    int status = MMDB_get_entry_data_list(&entry, &entry_data_list);
    cmp_ok(status, "==", expected_status, "status: %s", message);
    if (status == MMDB_SUCCESS) {
        MMDB_entry_data_list_s *key = entry_data_list->next;
        if (cmp_ok(key->entry_data.type,
                   "==",
                   MMDB_DATA_TYPE_UTF8_STRING,
                   "key type: %s",
                   message)) {
            ok(key->entry_data.data_size == 1 &&
                   key->entry_data.utf8_string[0] == 'k',
               "key value: %s",
               message);
        }
    } else {
        ok(entry_data_list == NULL, "list is NULL: %s", message);
    }

    MMDB_free_entry_data_list(entry_data_list);
    free(data);
}
