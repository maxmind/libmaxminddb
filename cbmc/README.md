# CBMC harnesses

[CBMC](https://www.cprover.org/cbmc/) is a bounded model checker for C. It
checks a property for each possible input, up to a bound on the number of times
that each loop runs. It does not run the code with test inputs.

`harness.c` includes `src/maxminddb.c` and checks functions for the search tree
and for the data section against the
[MaxMind DB specification](https://maxmind.github.io/MaxMind-DB/). Each expected
result in the harness is written from the specification, not from the library
code.

In each harness, CBMC also checks that the code does not read outside a buffer,
does not use a bad pointer, and has no signed integer overflow.

## The harnesses

The search tree:

| Harness                            | What it checks                                                                                                                                       | Inputs                                                                                              |
| ---------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------- |
| `check_record_getters`             | The getters for 24, 28 and 32 bit records give the records of the "Node Layout" section.                                                             | Each node                                                                                           |
| `check_record_info`                | The library selects the getters and the place of the right record that fit the node size, and it selects none for a node size that it does not know. | Each node size                                                                                      |
| `check_record_type`                | The classification of a record value, and the data section offset of a data record.                                                                  | Each node count above 0, each data section size, each record value                                  |
| `check_read_node`                  | `MMDB_read_node()` reads the records of the node with the given number, and it reads only bytes of the search tree.                                  | Each tree of 1 to 3 nodes, each record size, each node number, each content of the file             |
| `check_lookup_{24,28,32}`          | A lookup from the top node gives the result of the "Search Lookup Algorithm" section.                                                                | Each tree of 2 nodes, a data section of 4 bytes, each address of 32 bits                            |
| `check_lookup_window_{24,28,32}`   | A lookup that starts at each state gives the result of that algorithm. A state is a record value and a number of bits that the search has used.      | Each tree of 2 nodes, each start state, each address of 128 bits, up to 32 or 128 steps (see below) |
| `check_ipv4_start_node_{24,28,32}` | `find_ipv4_start_node()` saves the state after the 96 zero bits that are before an IPv4 address in an IPv6 tree.                                     | Each tree of 2 nodes                                                                                |

The data section:

| Harness              | What it checks                                                                                                                                                                                      | Inputs                                                              |
| -------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------- |
| `check_get_ptr_from` | The value of a pointer, for the four pointer sizes.                                                                                                                                                 | Each control byte and each group of pointer bytes                   |
| `check_decode_one`   | `decode_one()` reads the field at an offset as the "Data Field Format" section says, it rejects each field that is not valid, and it reads only bytes of the section.                               | Each section size up to 4 GiB, each content, each offset            |
| `check_skip`         | `decode_one()` and `skip_map_or_array()` end at the offset after a field and its entries, without following pointers. They reject a field that is not valid or that has an entry that is not valid. | A section of 6 bytes, each content, each offset, a depth limit of 2 |

### What has a bound and what does not

`check_record_getters`, `check_record_info`, `check_record_type`,
`check_get_ptr_from` and `check_decode_one` have no bound. Their results hold
for each input that the library can get.

`check_decode_one` covers each section size because CBMC handles the section as
an array of unknown size. A test cannot do this: a test database with a section
of 4 GiB does not exist.

The other harnesses have a bound:

- The tree harnesses use a tree of 2 or 3 nodes and a data section of 4 bytes.
  CBMC needs much more time for a larger tree.
- `check_lookup_window_{24,28,32}` use up to 32 steps of a lookup, at each place
  in an address of 128 bits and from each start state. With
  `LOOKUP_WINDOW_BITS=128`, they cover each lookup in an IPv6 tree, and they
  need 3 to 8 minutes for each record size. The weekly CI run does this.
- `check_skip` uses a section of 6 bytes and a depth limit of 2. With a higher
  limit or a larger section, CBMC did not finish in 9 minutes. The library has
  the same code for each limit.

The harnesses do not cover `MMDB_open()`, the metadata, the lookup of a path in
a value, or `MMDB_get_entry_data_list()`.

## How to run them

Install CBMC 6. The harnesses were written with CBMC 6.11.0. Then run:

```sh
./cbmc/run.sh
```

Each harness prints `VERIFICATION SUCCESSFUL`. The script stops at the first
harness that fails and prints the log, which has the inputs that break the
property. The script needs about 9 minutes.

A harness that does not finish in 30 minutes is also a failure. A bug can make a
harness need much more time than usual. For example, with an off-by-one error in
the depth limit, `check_skip` does not finish, because the recursion goes one
level deeper. Set `CBMC_TIME_LIMIT` to change the limit, in seconds.

To check a lookup with each bit of an IPv6 address:

```sh
LOOKUP_WINDOW_BITS=128 ./cbmc/run.sh
```

`run.sh` uses the CaDiCaL solver of CBMC for the lookup harnesses. With the
default solver, a lookup harness needs minutes and not seconds.

## How to add a harness

- Write the expected result from the specification. A harness that copies the
  expression from the library proves nothing.
- Keep each `__CPROVER_assume()` small, and say in the table above what the
  inputs are. An assumption that is too strong makes the harness pass for no
  input.
- Write the expected result of a field with `spec_field()`, which is the "Data
  Field Format" section as one function.
- Plant a bug in the library and make sure that the harness fails.
- Add the harness to `run.sh`, with a bound for its loops.
