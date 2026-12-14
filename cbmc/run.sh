#!/bin/sh
# Runs each CBMC harness in harness.c. Run it from this directory.
# It needs CBMC 6. See README.md.
set -e

here=$(cd "$(dirname "$0")" && pwd)
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT

sed 's/#undef MMDB_UINT128_IS_BYTE_ARRAY/#define MMDB_UINT128_IS_BYTE_ARRAY 0/' \
    "$here/../include/maxminddb_config.h.in" > "$build/maxminddb_config.h"

# The loops in the harnesses and in the lookup run at most 16 times. With
# --unwinding-assertions, CBMC fails if a loop can run more times than the
# bound, so a bound that is too low cannot hide a path.
for harness in check_record_getters check_record_info check_record_type \
    check_get_ptr_from check_read_node check_lookup_24 check_lookup_28 \
    check_lookup_32; do
    echo "== $harness"
    cbmc "$here/harness.c" \
        -I "$build" -I "$here/../include" -I "$here/../src" \
        -DPACKAGE_VERSION='"cbmc"' \
        --function "$harness" \
        --unwind 17 --unwinding-assertions \
        --drop-unused-functions \
        > "$build/$harness.log" 2>&1 || {
        cat "$build/$harness.log"
        exit 1
    }
    grep -E '^\*\* [0-9]+ of [0-9]+ failed|^VERIFICATION' "$build/$harness.log"
done
