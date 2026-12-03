#include "maxminddb_test_helper.h"

static void test_entry_data_list(void);
static void test_metadata_as_entry_data_list(void);
static void test_skipped_map(void);
static void test_bad_data_files(void);
static void check_entry_data_list(const char *section,
                                  size_t size,
                                  int expected_status,
                                  const char *message);
static void check_skipped_map(const char *section,
                              size_t size,
                              int expected_status,
                              const char *message);
static void check_record(const char *filename, const char *path_element);

#define CHECK_ENTRY_DATA_LIST(section, status, message)                        \
    check_entry_data_list(section, sizeof(section) - 1, status, message)

#define CHECK_SKIPPED_MAP(section, status, message)                            \
    check_skipped_map(section, sizeof(section) - 1, status, message)

int main(void) {
    plan(NO_PLAN);
    test_entry_data_list();
    test_metadata_as_entry_data_list();
    test_skipped_map();
    test_bad_data_files();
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

// Each record has the key "b" after a nested map, so a lookup of "b" skips
// that map.
static void test_skipped_map(void) {
    // {"a": {"k": "x"}, "b": "z"}
    CHECK_SKIPPED_MAP("\xE2"
                      "\x41"
                      "a"
                      "\xE1"
                      "\x41"
                      "k"
                      "\x41"
                      "x"
                      "\x41"
                      "b"
                      "\x41"
                      "z",
                      MMDB_SUCCESS,
                      "a skipped map with a string key is accepted");

    // {"a": {1: "x"}, "b": "z"}, where the key 1 is a uint16.
    CHECK_SKIPPED_MAP("\xE2"
                      "\x41"
                      "a"
                      "\xE1"
                      "\xA1\x01"
                      "\x41"
                      "x"
                      "\x41"
                      "b"
                      "\x41"
                      "z",
                      MMDB_INVALID_DATA_ERROR,
                      "a skipped map with a uint16 key is rejected");

    // {"a": {true: "x"}, "b": "z"}
    CHECK_SKIPPED_MAP("\xE2"
                      "\x41"
                      "a"
                      "\xE1"
                      "\x01\x07"
                      "\x41"
                      "x"
                      "\x41"
                      "b"
                      "\x41"
                      "z",
                      MMDB_INVALID_DATA_ERROR,
                      "a skipped map with a boolean key is rejected");

    // The skip does not follow a pointer key, so it accepts both of the next
    // records. The key of the nested map is a pointer to offset 12, which
    // holds the string "k".
    CHECK_SKIPPED_MAP("\xE2"
                      "\x41"
                      "a"
                      "\xE1"
                      "\x20\x0C"
                      "\x41"
                      "x"
                      "\x41"
                      "b"
                      "\x41"
                      "z"
                      "\x41"
                      "k",
                      MMDB_SUCCESS,
                      "a skipped map with a pointer to a string key is "
                      "accepted");

    // As above, but offset 12 holds the uint16 1.
    CHECK_SKIPPED_MAP("\xE2"
                      "\x41"
                      "a"
                      "\xE1"
                      "\x20\x0C"
                      "\x41"
                      "x"
                      "\x41"
                      "b"
                      "\x41"
                      "z"
                      "\xA1\x01",
                      MMDB_SUCCESS,
                      "a skipped map with a pointer to a uint16 key is "
                      "accepted");
}

// The non-string-key databases from MaxMind-DB.
static void test_bad_data_files(void) {
    // The data record is {1: "test"}, where the key is a uint16.
    check_record("libmaxminddb-non-string-map-key.mmdb", "ip");

    // The data record is a map with one key, which is the bytes value "ip".
    check_record("libmaxminddb-non-string-bytes-map-key.mmdb", "ip");

    // The data record is {"map": {1: "test"}, "after": "test"}. The lookup
    // of "after" skips the nested map.
    check_record("libmaxminddb-non-string-nested-map-key.mmdb", "after");

    // The data record is a map with one key, which is a pointer to a uint16.
    check_record("libmaxminddb-non-string-pointer-map-key.mmdb", "ip");

    // The description metadata is {1: "Test"}.
    bad_database_open_fails("libmaxminddb-non-string-description-key.mmdb",
                            MMDB_INVALID_DATA_ERROR);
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

// Looks up the key "b" in the record in section.
static void check_skipped_map(const char *section,
                              size_t size,
                              int expected_status,
                              const char *message) {
    uint8_t *data = make_section(section, size);
    MMDB_s mmdb = {.data_section = data, .data_section_size = (uint32_t)size};
    MMDB_entry_s entry = {.mmdb = &mmdb, .offset = 0};
    MMDB_entry_data_s entry_data;

    int status = MMDB_get_value(&entry, &entry_data, "b", NULL);
    cmp_ok(status, "==", expected_status, "status: %s", message);
    if (expected_status == MMDB_SUCCESS && status == MMDB_SUCCESS) {
        ok(entry_data.type == MMDB_DATA_TYPE_UTF8_STRING &&
               entry_data.data_size == 1 && entry_data.utf8_string[0] == 'z',
           "value: %s",
           message);
    }

    free(data);
}

// Checks that the database opens, that a lookup finds the record, and that
// both MMDB_get_entry_data_list() and a lookup of path_element in the record
// return MMDB_INVALID_DATA_ERROR.
static void check_record(const char *filename, const char *path_element) {
    char *path = bad_database_path(filename);
    MMDB_s mmdb;
    int status = MMDB_open(path, MMDB_MODE_MMAP, &mmdb);
    free(path);
    cmp_ok(status, "==", MMDB_SUCCESS, "MMDB_open opens %s", filename);
    if (status != MMDB_SUCCESS) {
        return;
    }

    int gai_error, mmdb_error;
    MMDB_lookup_result_s result =
        MMDB_lookup_string(&mmdb, "1.1.1.1", &gai_error, &mmdb_error);
    // With no record, the entry has offset 0, and the checks below would
    // decode the data at that offset.
    if (!ok(gai_error == 0 && mmdb_error == MMDB_SUCCESS && result.found_entry,
            "lookup found the record in %s",
            filename)) {
        MMDB_close(&mmdb);
        return;
    }

    MMDB_entry_data_list_s *entry_data_list = NULL;
    status = MMDB_get_entry_data_list(&result.entry, &entry_data_list);
    cmp_ok(status,
           "==",
           MMDB_INVALID_DATA_ERROR,
           "MMDB_get_entry_data_list rejects the record in %s",
           filename);
    ok(entry_data_list == NULL, "the record list is NULL for %s", filename);
    MMDB_free_entry_data_list(entry_data_list);

    MMDB_entry_data_s entry_data;
    status = MMDB_get_value(&result.entry, &entry_data, path_element, NULL);
    cmp_ok(status,
           "==",
           MMDB_INVALID_DATA_ERROR,
           "MMDB_get_value rejects a lookup of %s in %s",
           path_element,
           filename);

    MMDB_close(&mmdb);
}
