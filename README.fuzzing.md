# Fuzzing libmaxminddb

These tests are only meant to be run on GNU/Linux.

## Build maxminddb fuzzer using libFuzzer.

### Export flags for fuzzing.

Note that in `CFLAGS` and `CXXFLAGS`, any type of sanitizers can be added.

- [AddressSanitizer](https://clang.llvm.org/docs/AddressSanitizer.html),
  [ThreadSanitizer](https://clang.llvm.org/docs/ThreadSanitizer.html),
  [MemorySanitizer](https://clang.llvm.org/docs/MemorySanitizer.html),
  [UndefinedBehaviorSanitizer](https://clang.llvm.org/docs/UndefinedBehaviorSanitizer.html),
  [LeakSanitizer](https://clang.llvm.org/docs/LeakSanitizer.html).

```shell
$ export CC=clang
$ export CXX=clang++
$ export CFLAGS="-g -DFUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION -fsanitize=address,undefined -fsanitize=fuzzer-no-link"
$ export CXXFLAGS="-g -DFUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION -fsanitize=address,undefined -fsanitize=fuzzer-no-link"
$ export LIB_FUZZING_ENGINE="-fsanitize=fuzzer"
```

### Build maxminddb for fuzzing.

```shell
$ mkdir -p build && cd build
$ cmake -DBUILD_FUZZING=ON ../.
$ cmake --build . -j$(nproc)
```

### Running fuzzer.

```shell
$ mkdir -p fuzz_mmdb_seed fuzz_mmdb_seed_corpus
$ find ../t/maxmind-db/test-data/ -type f -size -256k -exec cp {} ./fuzz_mmdb_seed_corpus/ \;
$ ./t/fuzz_mmdb fuzz_mmdb_seed/ fuzz_mmdb_seed_corpus/
```

Here is more information about
[LibFuzzer](https://llvm.org/docs/LibFuzzer.html).

## What the fuzzer does

The fuzz target `t/fuzz_mmdb.c` opens each input as a database. If the open
succeeds, it does these steps:

- It decodes and dumps the metadata.
- It looks up fixed address strings with `MMDB_lookup_string()`.
- It walks down the search tree with `MMDB_read_node()`. The input selects the
  side at each node.
- It looks up addresses from the input with `MMDB_lookup_sockaddr()`, as IPv4
  and as IPv6.
- For each entry that it finds, it decodes and dumps the whole entry. It then
  looks up paths in the entry with `MMDB_aget_value()` and `MMDB_get_value()`.
  It takes the path elements from the strings in the entry.

The target stops with `abort()` in these two conditions, in addition to the
errors that the sanitizers find:

- In an IPv6 database, the lookup of an IPv4 address and the lookup of the same
  address in `::/96` give different results.
- `MMDB_aget_value()` returns `MMDB_SUCCESS` without data, or returns an error
  with data.
