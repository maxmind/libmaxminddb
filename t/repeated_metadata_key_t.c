#include "maxminddb_test_helper.h"

// The repeated-key databases from MaxMind-DB. This test needs no temporary
// file, so it also runs on Windows.
int main(void) {
    plan(NO_PLAN);
    bad_database_open_fails("libmaxminddb-repeated-metadata-key.mmdb",
                            MMDB_INVALID_METADATA_ERROR);
    bad_database_open_fails("libmaxminddb-repeated-description-key.mmdb",
                            MMDB_INVALID_METADATA_ERROR);
    bad_database_open_fails("libmaxminddb-repeated-node-count.mmdb",
                            MMDB_INVALID_METADATA_ERROR);
    bad_database_open_fails("libmaxminddb-repeated-pointer-key.mmdb",
                            MMDB_INVALID_METADATA_ERROR);
    done_testing();
}
