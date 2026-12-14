#include "maxminddb_test_helper.h"

// One line of the vectors file. The MaxMind-DB repository describes the file
// in conformance/README.md.
typedef struct vector_s {
    char database[100];
    char address[100];
    char result[16];
    long depth;
    long offset;
} vector_s;

static bool parse_vector(const char *line, vector_s *vector);
static bool
string_field(const char *line, const char *key, char *value, size_t size);
static bool int_field(const char *line, const char *key, long *value);
static const char *field(const char *line, const char *key);
static void test_vector(const vector_s *vector);

int main(void) {
    char *path = conformance_lookup_path("vectors.jsonl");
    FILE *file = fopen(path, "r");
    free(path);
    if (file == NULL) {
        plan(SKIP_ALL, "the test data submodule has no conformance vectors");
    }

    plan(NO_PLAN);

    int count = 0;
    char line[1024];
    while (fgets(line, sizeof(line), file) != NULL) {
        vector_s vector;
        if (!parse_vector(line, &vector)) {
            BAIL_OUT("could not parse the vector: %s", line);
        }
        test_vector(&vector);
        count++;
    }
    fclose(file);

    ok(count > 0, "the vectors file has vectors");

    done_testing();
}

static bool parse_vector(const char *line, vector_s *vector) {
    vector->depth = 0;
    vector->offset = 0;

    if (!string_field(
            line, "database", vector->database, sizeof(vector->database)) ||
        !string_field(
            line, "address", vector->address, sizeof(vector->address)) ||
        !string_field(line, "result", vector->result, sizeof(vector->result))) {
        return false;
    }

    if (strcmp(vector->result, "error") == 0) {
        return true;
    }
    if (!int_field(line, "depth", &vector->depth)) {
        return false;
    }
    if (strcmp(vector->result, "empty") == 0) {
        return true;
    }
    return strcmp(vector->result, "data") == 0 &&
           int_field(line, "offset", &vector->offset);
}

static bool
string_field(const char *line, const char *key, char *value, size_t size) {
    const char *start = field(line, key);
    if (start == NULL || *start != '"') {
        return false;
    }
    start++;
    const char *end = strchr(start, '"');
    if (end == NULL || (size_t)(end - start) >= size) {
        return false;
    }
    memcpy(value, start, (size_t)(end - start));
    value[end - start] = '\0';
    return true;
}

static bool int_field(const char *line, const char *key, long *value) {
    const char *start = field(line, key);
    if (start == NULL) {
        return false;
    }
    char *end;
    *value = strtol(start, &end, 10);
    return end != start;
}

// Returns the text after the key in line, or NULL if line does not have the
// key. Each line is one JSON object. Its values are strings without escape
// sequences and integers, so a search for the key is sufficient.
static const char *field(const char *line, const char *key) {
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *found = strstr(line, pattern);
    if (found == NULL) {
        return NULL;
    }
    return found + strlen(pattern);
}

static void test_vector(const vector_s *vector) {
    char *path = conformance_lookup_path(vector->database);
    MMDB_s mmdb;
    int status = MMDB_open(path, MMDB_MODE_MMAP, &mmdb);
    free(path);
    cmp_ok(status, "==", MMDB_SUCCESS, "MMDB_open opens %s", vector->database);
    if (status != MMDB_SUCCESS) {
        return;
    }

    int gai_error, mmdb_error;
    MMDB_lookup_result_s result =
        MMDB_lookup_string(&mmdb, vector->address, &gai_error, &mmdb_error);
    cmp_ok(gai_error,
           "==",
           0,
           "%s %s: getaddrinfo reads the address",
           vector->database,
           vector->address);

    if (strcmp(vector->result, "error") == 0) {
        ok(mmdb_error != MMDB_SUCCESS,
           "%s %s: the lookup reports an error",
           vector->database,
           vector->address);
        MMDB_close(&mmdb);
        return;
    }

    cmp_ok(mmdb_error,
           "==",
           MMDB_SUCCESS,
           "%s %s: the lookup reports no error",
           vector->database,
           vector->address);

    bool want_entry = strcmp(vector->result, "data") == 0;
    ok(result.found_entry == want_entry,
       "%s %s: found_entry is %s",
       vector->database,
       vector->address,
       want_entry ? "true" : "false");

    // The library gives the netmask a meaning only when it finds an entry.
    if (want_entry && result.found_entry) {
        cmp_ok(result.netmask,
               "==",
               vector->depth,
               "%s %s: the netmask is the depth",
               vector->database,
               vector->address);
        cmp_ok(result.entry.offset,
               "==",
               vector->offset,
               "%s %s: the entry has the offset",
               vector->database,
               vector->address);
    }

    MMDB_close(&mmdb);
}
