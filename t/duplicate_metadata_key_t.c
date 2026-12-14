#define _XOPEN_SOURCE 700

#include "maxminddb_test_helper.h"

#include <stdbool.h>
#include <stdlib.h>

// One IPv4 node whose 24-bit records both mark "no data", the data section
// separator, and the metadata marker.
#define DB_PREFIX                                                              \
    "\x00\x00\x01\x00\x00\x01"                                                 \
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"         \
    "\xAB\xCD\xEF"                                                             \
    "MaxMind.com"

// The metadata keys that MMDB_open requires before languages, without the map
// header. The record_size value starts at metadata offset 0x1A, and
// database_type starts at 0x29.
#define REQUIRED_KEYS_BEFORE_LANGUAGES                                         \
    "\x4A"                                                                     \
    "node_count"                                                               \
    "\xC1\x01"                                                                 \
    "\x4B"                                                                     \
    "record_size"                                                              \
    "\xA1\x18"                                                                 \
    "\x4A"                                                                     \
    "ip_version"                                                               \
    "\xA1\x04"                                                                 \
    "\x4D"                                                                     \
    "database_type"                                                            \
    "\x44"                                                                     \
    "Test"

// The metadata keys that MMDB_open requires between languages and
// description.
#define REQUIRED_KEYS_AFTER_LANGUAGES                                          \
    "\x5B"                                                                     \
    "binary_format_major_version"                                              \
    "\xA1\x02"                                                                 \
    "\x5B"                                                                     \
    "binary_format_minor_version"                                              \
    "\xA0"                                                                     \
    "\x4B"                                                                     \
    "build_epoch"                                                              \
    "\x01\x02\x01"

// The metadata keys that MMDB_open requires, except description, without the
// map header.
#define REQUIRED_KEYS_BEFORE_DESCRIPTION                                       \
    REQUIRED_KEYS_BEFORE_LANGUAGES                                             \
    "\x49"                                                                     \
    "languages"                                                                \
    "\x00\x04" REQUIRED_KEYS_AFTER_LANGUAGES

// The nine metadata keys that MMDB_open requires, without the map header.
#define REQUIRED_METADATA_KEYS                                                 \
    REQUIRED_KEYS_BEFORE_DESCRIPTION                                           \
    "\x4B"                                                                     \
    "description"                                                              \
    "\xE0"

#define TEST_OPEN(db, expected, message)                                       \
    test_open(db, sizeof(db) - 1, expected, message)

// Writes db to a new file in TMPDIR, or /tmp, and puts its path in filename.
static void write_temp_db(const char *db,
                          size_t size,
                          char *filename,
                          size_t filename_size) {
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    int length = snprintf(
        filename, filename_size, "%s/duplicate_metadata_key_t_XXXXXX", tmpdir);
    if (length < 0 || (size_t)length >= filename_size) {
        BAIL_OUT("TMPDIR is too long");
    }
    int fd = mkstemp(filename);
    if (fd == -1) {
        BAIL_OUT("could not create a temporary file in %s", tmpdir);
    }
    FILE *fp = fdopen(fd, "wb");
    if (fp == NULL) {
        BAIL_OUT("could not open %s for writing", filename);
    }
    size_t written = fwrite(db, 1, size, fp);
    if (fclose(fp) != 0 || written != size) {
        BAIL_OUT("could not write %s", filename);
    }
}

static void
test_open(const char *db, size_t size, int expected, const char *message) {
    char filename[4096];
    write_temp_db(db, size, filename, sizeof(filename));

    MMDB_s mmdb;
    int status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    cmp_ok(status, "==", expected, message);
    if (status == MMDB_SUCCESS) {
        MMDB_close(&mmdb);
    }

    if (remove(filename) != 0) {
        BAIL_OUT("could not remove %s", filename);
    }
}

#ifndef MAXIMUM_DATA_STRUCTURE_DEPTH
    #define MAXIMUM_DATA_STRUCTURE_DEPTH 512
#endif

// An extra key whose value is a chain of `arrays` nested one-element arrays
// around a uint16. The value is at depth 1, and the uint16 is at depth
// arrays + 1.
// MMDB_get_metadata_as_entry_data_list fails when a value reaches
// MAXIMUM_DATA_STRUCTURE_DEPTH, and MMDB_open must agree with it.
static void test_deep_extra_value(size_t arrays, int expected) {
    const char head[] = DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                                  "extra";
    const size_t head_size = sizeof(head) - 1;
    size_t size = head_size + arrays * 2 + 1;
    char *db = malloc(size);
    if (db == NULL) {
        BAIL_OUT("could not allocate the deep test database");
    }
    memcpy(db, head, head_size);
    for (size_t i = 0; i < arrays; i++) {
        db[head_size + i * 2] = '\x01';
        db[head_size + i * 2 + 1] = '\x04';
    }
    db[size - 1] = '\xA0';

    char filename[4096];
    write_temp_db(db, size, filename, sizeof(filename));
    free(db);

    MMDB_s mmdb;
    int status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    cmp_ok(status,
           "==",
           expected,
           "MMDB_open status for an extra value with %zu nested arrays",
           arrays);
    if (status == MMDB_SUCCESS) {
        MMDB_entry_data_list_s *list = NULL;
        status = MMDB_get_metadata_as_entry_data_list(&mmdb, &list);
        cmp_ok(status,
               "==",
               MMDB_SUCCESS,
               "MMDB_get_metadata_as_entry_data_list reads the same metadata");
        MMDB_free_entry_data_list(list);
        MMDB_close(&mmdb);
    }

    if (remove(filename) != 0) {
        BAIL_OUT("could not remove %s", filename);
    }
}

#ifndef MAXIMUM_DATA_STRUCTURE_BYTES
    #define MAXIMUM_DATA_STRUCTURE_BYTES (1U << 21)
#endif

// Writes a map header for count pairs and returns its size.
static size_t write_map_header(char *buf, size_t count) {
    if (count <= 28) {
        buf[0] = (char)(0xE0 | count);
        return 1;
    }
    if (count <= 284) {
        buf[0] = '\xFD';
        buf[1] = (char)(count - 29);
        return 2;
    }
    buf[0] = '\xFE';
    buf[1] = (char)((count - 285) >> 8);
    buf[2] = (char)((count - 285) & 0xFF);
    return 3;
}

// Pointer keys into a run of 0x5E bytes. The key at run offset j is a
// 24,443-byte string that starts with key_count - j bytes of 0x5E, so the keys
// are distinct, but together they exceed MAXIMUM_DATA_STRUCTURE_BYTES.
static void test_long_pointer_keys(void) {
    const size_t key_size = 285 + 0x5E5E;
    const size_t key_count = MAXIMUM_DATA_STRUCTURE_BYTES / key_size + 1;
    // The keys must fit the map key cap, and each pointer has a one-byte
    // offset payload.
    skip(key_count > 1000,
         1,
         "MAXIMUM_DATA_STRUCTURE_BYTES is too large for this fixture");

    const size_t run = key_count + 3;
    const size_t blob_size = run + key_size;
    const char keys[] = REQUIRED_METADATA_KEYS "\x44"
                                               "blob"
                                               "\x5E";
    const size_t prefix_size = sizeof(DB_PREFIX) - 1;
    const size_t keys_size = sizeof(keys) - 1;

    size_t size = prefix_size + 3 + keys_size + 2 + blob_size + key_count * 3;
    char *db = malloc(size);
    if (db == NULL) {
        BAIL_OUT("could not allocate the long-key test database");
    }
    memcpy(db, DB_PREFIX, prefix_size);
    size_t pos = prefix_size;
    pos += write_map_header(db + pos, 10 + key_count);
    memcpy(db + pos, keys, keys_size);
    pos += keys_size;
    db[pos++] = (char)((blob_size - 285) >> 8);
    db[pos++] = (char)((blob_size - 285) & 0xFF);
    // The metadata offset of the blob content.
    const size_t blob_offset = pos - prefix_size;
    memset(db + pos, 0x5E, run);
    memset(db + pos + run, 'a', key_size);
    pos += blob_size;
    for (size_t j = 0; j < key_count; j++) {
        size_t target = blob_offset + j;
        db[pos++] = (char)(0x20 | (target >> 8));
        db[pos++] = (char)(target & 0xFF);
        db[pos++] = '\xA0';
    }

    test_open(db,
              pos,
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects metadata keys past the payload budget");
    free(db);

    end_skip;
}

// Builds metadata with count distinct keys, either in the top-level map
// (counting the nine required keys) or in the description map, and checks
// the MMDB_open status. count must be at least 285.
static void test_key_count(bool in_description,
                           size_t count,
                           int expected,
                           const char *message) {
    const char required[] = REQUIRED_METADATA_KEYS;
    const char before_description[] =
        REQUIRED_KEYS_BEFORE_DESCRIPTION "\x4B"
                                         "description";
    size_t size = sizeof(DB_PREFIX) + sizeof(required) + 3 + count * 8;
    char *db = malloc(size);
    if (db == NULL) {
        BAIL_OUT("could not allocate the key-count test database");
    }
    size_t pos = sizeof(DB_PREFIX) - 1;
    memcpy(db, DB_PREFIX, pos);
    size_t keys = count;
    if (in_description) {
        db[pos++] = '\xE9';
        memcpy(db + pos, before_description, sizeof(before_description) - 1);
        pos += sizeof(before_description) - 1;
    } else {
        keys = count - 9;
    }
    // A map header with the 2-byte size form, for 285 through 65,820.
    db[pos++] = '\xFE';
    db[pos++] = (char)((count - 285) >> 8);
    db[pos++] = (char)((count - 285) & 0xFF);
    if (!in_description) {
        memcpy(db + pos, required, sizeof(required) - 1);
        pos += sizeof(required) - 1;
    }
    for (size_t i = 0; i < keys; i++) {
        char key[24];
        snprintf(key, sizeof(key), "k%04zu", i);
        db[pos++] = '\x45';
        memcpy(db + pos, key, 5);
        pos += 5;
        db[pos++] = '\x41';
        db[pos++] = 'x';
    }

    test_open(db, pos, expected, message);
    free(db);
}

// A record {"a": {["x"]: "y"}, "b": "z"}. Both search-tree records point to
// it. Looking up "b" skips the value of "a", which has an array key.
static void test_lookup_after_array_key(void) {
    const char db[] = "\x00\x00\x11\x00\x00\x11"
                      "\x00\x00\x00\x00\x00\x00\x00\x00"
                      "\x00\x00\x00\x00\x00\x00\x00\x00"
                      "\xE2"
                      "\x41"
                      "a"
                      "\xE1"
                      "\x01\x04"
                      "\x41"
                      "x"
                      "\x41"
                      "y"
                      "\x41"
                      "b"
                      "\x41"
                      "z"
                      "\xAB\xCD\xEF"
                      "MaxMind.com"
                      "\xE9" REQUIRED_METADATA_KEYS;
    char filename[4096];
    write_temp_db(db, sizeof(db) - 1, filename, sizeof(filename));

    MMDB_s mmdb;
    int status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    cmp_ok(status, "==", MMDB_SUCCESS, "MMDB_open opens the array-key record");
    if (status == MMDB_SUCCESS) {
        int gai_error, mmdb_error;
        MMDB_lookup_result_s result =
            MMDB_lookup_string(&mmdb, "1.1.1.1", &gai_error, &mmdb_error);
        cmp_ok(mmdb_error, "==", MMDB_SUCCESS, "lookup succeeded");
        ok(result.found_entry, "lookup found the record");
        MMDB_entry_data_s data;
        status = MMDB_get_value(&result.entry, &data, "b", NULL);
        cmp_ok(status,
               "==",
               MMDB_INVALID_DATA_ERROR,
               "MMDB_get_value rejects a nested map key that is an array");
        MMDB_close(&mmdb);
    }

    if (remove(filename) != 0) {
        BAIL_OUT("could not remove %s", filename);
    }
}

// Major version 3 metadata with an extra value that this version cannot
// decode. MMDB_open must report the unknown format, not the bad value.
// Changes the major version in db from 2 to the given value.
static void set_major_version(char *db, size_t size, char major_version) {
    const char key[] = "binary_format_major_version";
    size_t version = 0;
    for (size_t i = 0; i + sizeof(key) + 1 < size; i++) {
        if (memcmp(db + i, key, sizeof(key) - 1) == 0) {
            version = i + sizeof(key) - 1 + 1;
            break;
        }
    }
    if (version == 0 || db[version] != '\x02') {
        BAIL_OUT("could not find binary_format_major_version in the fixture");
    }
    db[version] = major_version;
}

static void test_newer_major_version(void) {
    char db[] = DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                          "extra"
                          "\x44"
                          "ab";
    size_t size = sizeof(db) - 1;
    set_major_version(db, size, '\x03');

    test_open(db,
              size,
              MMDB_UNKNOWN_DATABASE_FORMAT_ERROR,
              "MMDB_open reports a newer major version before bad metadata");

    // The MaxMind-DB database has major version 3. Before the version key,
    // the value of "new" has extended type byte 9, which this version cannot
    // decode.
    char *path = bad_database_path("libmaxminddb-major-version-3.mmdb");
    MMDB_s mmdb;
    int status = MMDB_open(path, MMDB_MODE_MMAP, &mmdb);
    free(path);
    cmp_ok(status,
           "==",
           MMDB_UNKNOWN_DATABASE_FORMAT_ERROR,
           "MMDB_open reports a newer major version after a value of an "
           "unknown type");
    if (status == MMDB_SUCCESS) {
        MMDB_close(&mmdb);
    }

    // The same metadata with major version 2 is invalid data.
    TEST_OPEN(DB_PREFIX "\xEA"
                        "\x43"
                        "new"
                        "\x02\x09"
                        "ab" REQUIRED_METADATA_KEYS,
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open reports invalid data for major version 2 with a "
              "value of an unknown type");

    // With major version 0, the same metadata is not version 2.
    char zero[] = DB_PREFIX "\xEA"
                            "\x43"
                            "new"
                            "\x02\x09"
                            "ab" REQUIRED_METADATA_KEYS;
    set_major_version(zero, sizeof(zero) - 1, '\x00');
    test_open(zero,
              sizeof(zero) - 1,
              MMDB_UNKNOWN_DATABASE_FORMAT_ERROR,
              "MMDB_open reports an unknown format for major version 0 with "
              "a value of an unknown type");
}

// The languages array in REQUIRED_METADATA_KEYS is empty.
static void test_empty_languages(void) {
    const char db[] = DB_PREFIX "\xE9" REQUIRED_METADATA_KEYS;
    char filename[4096];
    write_temp_db(db, sizeof(db) - 1, filename, sizeof(filename));

    MMDB_s mmdb;
    int status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    cmp_ok(status,
           "==",
           MMDB_SUCCESS,
           "MMDB_open opens a database with an empty languages array");
    if (status == MMDB_SUCCESS) {
        ok(mmdb.metadata.languages.count == 0, "the languages count is 0");
        ok(mmdb.metadata.languages.names == NULL, "the languages are NULL");
        MMDB_close(&mmdb);
    }

    if (remove(filename) != 0) {
        BAIL_OUT("could not remove %s", filename);
    }
}

// The languages and description keys are optional.
static void test_missing_optional_keys(void) {
    const char db[] = DB_PREFIX
        "\xE7" REQUIRED_KEYS_BEFORE_LANGUAGES REQUIRED_KEYS_AFTER_LANGUAGES;
    char filename[4096];
    write_temp_db(db, sizeof(db) - 1, filename, sizeof(filename));

    MMDB_s mmdb;
    int status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    cmp_ok(status,
           "==",
           MMDB_SUCCESS,
           "MMDB_open opens a database without languages and description");
    if (status == MMDB_SUCCESS) {
        ok(mmdb.metadata.languages.count == 0, "the languages count is 0");
        ok(mmdb.metadata.languages.names == NULL, "the languages are NULL");
        ok(mmdb.metadata.description.count == 0, "the description count is 0");
        ok(mmdb.metadata.description.descriptions == NULL,
           "the descriptions are NULL");

        MMDB_entry_data_list_s *list = NULL;
        status = MMDB_get_metadata_as_entry_data_list(&mmdb, &list);
        cmp_ok(status,
               "==",
               MMDB_SUCCESS,
               "MMDB_get_metadata_as_entry_data_list reads the metadata");
        if (status == MMDB_SUCCESS) {
            cmp_ok(list->entry_data.data_size,
                   "==",
                   7,
                   "the metadata map has the 7 required keys");
        }
        MMDB_free_entry_data_list(list);
        MMDB_close(&mmdb);
    }

    if (remove(filename) != 0) {
        BAIL_OUT("could not remove %s", filename);
    }

    TEST_OPEN(
        DB_PREFIX
        "\xE8" REQUIRED_KEYS_BEFORE_LANGUAGES REQUIRED_KEYS_AFTER_LANGUAGES
        "\x4B"
        "description"
        "\xE0",
        MMDB_SUCCESS,
        "MMDB_open opens a database without languages");
    TEST_OPEN(DB_PREFIX "\xE8" REQUIRED_KEYS_BEFORE_DESCRIPTION,
              MMDB_SUCCESS,
              "MMDB_open opens a database without description");
}

// A build_epoch of 0 has no payload bytes.
static void test_zero_build_epoch(void) {
    const char db[] = DB_PREFIX "\xE9" REQUIRED_KEYS_BEFORE_LANGUAGES "\x49"
                                "languages"
                                "\x00\x04"
                                "\x5B"
                                "binary_format_major_version"
                                "\xA1\x02"
                                "\x5B"
                                "binary_format_minor_version"
                                "\xA0"
                                "\x4B"
                                "build_epoch"
                                "\x00\x02"
                                "\x4B"
                                "description"
                                "\xE0";
    char filename[4096];
    write_temp_db(db, sizeof(db) - 1, filename, sizeof(filename));

    MMDB_s mmdb;
    int status = MMDB_open(filename, MMDB_MODE_MMAP, &mmdb);
    cmp_ok(status,
           "==",
           MMDB_SUCCESS,
           "MMDB_open opens a database with a build_epoch of 0");
    if (status == MMDB_SUCCESS) {
        ok(mmdb.metadata.build_epoch == 0, "the build_epoch is 0");
        MMDB_close(&mmdb);
    }

    if (remove(filename) != 0) {
        BAIL_OUT("could not remove %s", filename);
    }
}

int main(void) {
    plan(NO_PLAN);

    TEST_OPEN(DB_PREFIX "\xE9" REQUIRED_METADATA_KEYS,
              MMDB_SUCCESS,
              "MMDB_open accepts metadata without repeated keys");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                        "extra"
                        "\xA1\x05",
              MMDB_SUCCESS,
              "MMDB_open accepts an extra distinct metadata key");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                        "extra"
                        "\x00\x09",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects an extra key with extended type byte 9");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                        "extra"
                        "\x00\x05",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects an extra key with extended type byte 5");

    // The key points at the database_type value, "Test", at offset 0x37.
    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x20\x37"
                        "\xA1\x05",
              MMDB_SUCCESS,
              "MMDB_open accepts a distinct key reached through a pointer");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x4D"
                        "database_type"
                        "\xA1\x05",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects a repeated database_type key");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x4B"
                        "description"
                        "\xE0",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects a repeated description key");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x20\x29"
                        "\xA1\x05",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects a repeated key reached through a pointer");

    TEST_OPEN(DB_PREFIX "\xE9" REQUIRED_KEYS_BEFORE_DESCRIPTION "\x4B"
                        "description"
                        "\xE2"
                        "\x42"
                        "en"
                        "\x41"
                        "A"
                        "\x42"
                        "en"
                        "\x41"
                        "B",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects a repeated key in the description map");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x4F"
                        "database_type\x00"
                        "x"
                        "\x44"
                        "Evil",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects top-level keys that differ only after a NUL");

    TEST_OPEN(DB_PREFIX "\xE9" REQUIRED_KEYS_BEFORE_DESCRIPTION "\x4B"
                        "description"
                        "\xE2"
                        "\x42"
                        "en"
                        "\x41"
                        "A"
                        "\x44"
                        "en\x00"
                        "x"
                        "\x41"
                        "B",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects description keys that differ only after a "
              "NUL");

    TEST_OPEN(DB_PREFIX "\xE9" REQUIRED_KEYS_BEFORE_DESCRIPTION "\x4B"
                        "description"
                        "\xE2"
                        "\x42"
                        "en"
                        "\x41"
                        "A"
                        "\xA1\x01"
                        "\x41"
                        "B",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a non-string key in the description map");

    // The key points at the record_size value, a uint16, at offset 0x1A.
    TEST_OPEN(DB_PREFIX "\xE9" REQUIRED_KEYS_BEFORE_DESCRIPTION "\x4B"
                        "description"
                        "\xE1"
                        "\x20\x1A"
                        "\x41"
                        "B",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a description key that points to a uint16");

    // languages is an array with one map. The key of the map points at the
    // record_size value, a uint16, at offset 0x1A. The lookup of the next
    // metadata keys skips this map, and the skip does not follow the pointer.
    TEST_OPEN(DB_PREFIX "\xE9" REQUIRED_KEYS_BEFORE_LANGUAGES "\x49"
                        "languages"
                        "\x01\x04"
                        "\xE1"
                        "\x20\x1A"
                        "\x41"
                        "x" REQUIRED_KEYS_AFTER_LANGUAGES "\x4B"
                        "description"
                        "\xE0",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a key that points to a uint16 in a map in "
              "languages");

    TEST_OPEN(DB_PREFIX "\xEB" REQUIRED_METADATA_KEYS,
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a metadata map count larger than its entries");

    TEST_OPEN(DB_PREFIX "\xFE\x00\x00" REQUIRED_METADATA_KEYS,
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a metadata map count larger than the section");

    TEST_OPEN(DB_PREFIX "\xA1\x05",
              MMDB_INVALID_METADATA_ERROR,
              "MMDB_open rejects metadata whose root is not a map");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\xA1\x05"
                        "\xA1\x05",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a non-string key after the required keys");

    // The extra value is {1: "x"}, where the key is a uint16.
    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                        "extra"
                        "\xE1"
                        "\xA1\x01"
                        "\x41"
                        "x",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a uint16 key in a map that it skips");

    TEST_OPEN(DB_PREFIX "\xEA" REQUIRED_METADATA_KEYS "\x45"
                        "extra"
                        "\x44"
                        "ab",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a truncated value after the required keys");

    // The extra value is {["x"]: "fake"}. Skipping only the header of the
    // array key would make the walk read "fake" as a top-level key and miss
    // the repeated database_type.
    TEST_OPEN(DB_PREFIX "\xEB" REQUIRED_METADATA_KEYS "\x45"
                        "extra"
                        "\xE1"
                        "\x01\x04"
                        "\x41"
                        "x"
                        "\x44"
                        "fake"
                        "\x4D"
                        "database_type"
                        "\x44"
                        "Evil",
              MMDB_INVALID_DATA_ERROR,
              "MMDB_open rejects a nested map key that is an array");

    test_deep_extra_value(MAXIMUM_DATA_STRUCTURE_DEPTH - 2, MMDB_SUCCESS);
    test_deep_extra_value(MAXIMUM_DATA_STRUCTURE_DEPTH - 1,
                          MMDB_INVALID_METADATA_ERROR);
    test_long_pointer_keys();
    test_key_count(false,
                   1024,
                   MMDB_SUCCESS,
                   "MMDB_open accepts 1,024 top-level metadata keys");
    test_key_count(false,
                   1025,
                   MMDB_INVALID_METADATA_ERROR,
                   "MMDB_open rejects 1,025 top-level metadata keys");
    test_key_count(true,
                   1024,
                   MMDB_SUCCESS,
                   "MMDB_open accepts 1,024 description languages");
    test_key_count(true,
                   1025,
                   MMDB_INVALID_METADATA_ERROR,
                   "MMDB_open rejects 1,025 description languages");

    test_lookup_after_array_key();
    test_newer_major_version();
    test_empty_languages();
    test_missing_optional_keys();
    test_zero_build_epoch();

    done_testing();
}
