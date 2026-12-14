#!/bin/sh
# Runs each CBMC harness in harness.c. Run it from this directory.
# It needs CBMC 6. See README.md.
set -e

here=$(cd "$(dirname "$0")" && pwd)
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT

sed 's/#undef MMDB_UINT128_IS_BYTE_ARRAY/#define MMDB_UINT128_IS_BYTE_ARRAY 0/' \
    "$here/../include/maxminddb_config.h.in" > "$build/maxminddb_config.h"

# run HARNESS [OPTION...] runs one harness. Each harness gets a bound for the
# number of times that a loop can run. With --unwinding-assertions, CBMC fails
# if a loop can run more times than the bound, so a bound that is too low
# cannot hide a path.
run() {
    harness=$1
    shift
    echo "== $harness $*"
    status=0
    timeout "$time_limit" cbmc "$here/harness.c" \
        -I "$build" -I "$here/../include" -I "$here/../src" \
        -DPACKAGE_VERSION='"cbmc"' \
        --function "$harness" \
        --unwinding-assertions \
        --drop-unused-functions \
        "$@" \
        > "$build/$harness.log" 2>&1 || status=$?
    if [ "$status" -eq 124 ]; then
        echo "error: $harness did not finish in $time_limit seconds" >&2
        exit 1
    elif [ "$status" -ne 0 ]; then
        cat "$build/$harness.log"
        exit 1
    fi
    grep -E '^\*\* [0-9]+ of [0-9]+ failed|^VERIFICATION' "$build/$harness.log"
}

# The time limit for one harness, in seconds. A bug can make a harness need
# much more time than usual. For example, a wrong depth limit lets the
# recursion of the skip harness go deeper.
time_limit=${CBMC_TIME_LIMIT:-1800}

# The number of address bits in the harnesses that start a lookup at each
# state. 128 covers each lookup in an IPv6 tree, and it needs several minutes
# for each record size.
window=${LOOKUP_WINDOW_BITS:-32}

run check_record_getters --unwind 9
run check_record_info --unwind 9
run check_record_type --unwind 9
run check_get_ptr_from --unwind 9
run check_read_node --unwind 9

# The CaDiCaL solver is much faster than the default solver for the lookups.
for size in 24 28 32; do
    run "check_lookup_$size" --unwind 33 --sat-solver cadical
    run "check_lookup_window_$size" "-DLOOKUP_WINDOW_BITS=$window" \
        --unwind $((window + 1)) --sat-solver cadical
    run "check_ipv4_start_node_$size" --unwind 97 --sat-solver cadical
done

run check_decode_one --unwind 17

# The depth limit of 2 makes the recursion end early. The library has the
# same code for each limit.
run check_skip -DMAXIMUM_DATA_STRUCTURE_DEPTH=2 --unwind 8 --object-bits 12
