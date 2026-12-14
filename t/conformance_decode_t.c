#ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
#endif

#include "canonical_text.h"
#include "maxminddb_test_helper.h"

static void test_vector(const char *line);
static char *decode_address(MMDB_s *mmdb, const char *address);

// Each line of the vectors file has a database, an address, the name of the
// case, and the canonical text of the value that the address has. The text is
// "error" if a reader must reject the data. The MaxMind-DB repository
// describes the file in conformance/README.md.
int main(void) {
    char *path = conformance_decode_path("vectors.jsonl");
    FILE *file = fopen(path, "r");
    free(path);
    if (file == NULL) {
        plan(SKIP_ALL, "the test data submodule has no conformance vectors");
    }

    plan(NO_PLAN);

    int count = 0;
    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, file) > 0) {
        test_vector(line);
        count++;
    }
    free(line);
    fclose(file);

    ok(count > 0, "the vectors file has vectors");

    done_testing();
}

static void test_vector(const char *line) {
    // No field is longer than the line.
    size_t size = strlen(line) + 1;
    char *database = malloc(size);
    char *address = malloc(size);
    char *name = malloc(size);
    char *want = malloc(size);
    if (database == NULL || address == NULL || name == NULL || want == NULL) {
        BAIL_OUT("could not allocate memory for a vector");
    }
    if (!vector_string_field(line, "database", database, size) ||
        !vector_string_field(line, "address", address, size) ||
        !vector_string_field(line, "case", name, size) ||
        !vector_string_field(line, "dump", want, size)) {
        BAIL_OUT("could not parse a vector for %s", database);
    }

    char *path = conformance_decode_path(database);
    MMDB_s mmdb;
    int status = MMDB_open(path, MMDB_MODE_MMAP, &mmdb);
    free(path);
    cmp_ok(status, "==", MMDB_SUCCESS, "MMDB_open opens %s", database);
    if (status == MMDB_SUCCESS) {
        char *got = decode_address(&mmdb, address);
        // The text can be long, so the test does not print it.
        ok(strcmp(got, want) == 0, "%s %s: %s", database, address, name);
        free(got);
        MMDB_close(&mmdb);
    }

    free(database);
    free(address);
    free(name);
    free(want);
}

// Returns the canonical text of the value for the address, or "error" if the
// library reports an error or finds no entry. The caller must free the text.
static char *decode_address(MMDB_s *mmdb, const char *address) {
    char *text = NULL;
    size_t text_size = 0;
    FILE *stream = open_memstream(&text, &text_size);
    if (stream == NULL) {
        BAIL_OUT("could not open a memory stream");
    }

    int gai_error, mmdb_error;
    MMDB_lookup_result_s result =
        MMDB_lookup_string(mmdb, address, &gai_error, &mmdb_error);

    MMDB_entry_data_list_s *list = NULL;
    if (gai_error == 0 && mmdb_error == MMDB_SUCCESS && result.found_entry &&
        MMDB_get_entry_data_list(&result.entry, &list) == MMDB_SUCCESS) {
        canonical_text_list(stream, list);
    } else {
        fprintf(stream, "error");
    }
    MMDB_free_entry_data_list(list);

    if (fclose(stream) != 0) {
        BAIL_OUT("could not close the memory stream");
    }
    return text;
}
