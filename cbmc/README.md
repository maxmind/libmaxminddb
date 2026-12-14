# CBMC harnesses

[CBMC](https://www.cprover.org/cbmc/) is a bounded model checker for C. It
checks a property for each possible input, up to a bound on the number of times
that each loop runs. It does not run the code with test inputs.

`harness.c` includes `src/maxminddb.c` and checks functions of the search tree
code against the
[MaxMind DB specification](https://maxmind.github.io/MaxMind-DB/). Each expected
result in the harness is written from the specification, not from the library
code.

In each harness, CBMC also checks that the code does not read outside a buffer,
does not use a bad pointer, and has no signed integer overflow.

## The harnesses

| Harness                | What it checks                                                                                                                                       | Inputs                                                                                  |
| ---------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------- |
| `check_record_getters` | The getters for 24, 28 and 32 bit records give the records of the "Node Layout" section.                                                             | Each node                                                                               |
| `check_record_info`    | The library selects the getters and the place of the right record that fit the node size, and it selects none for a node size that it does not know. | Each node size                                                                          |
| `check_record_type`    | The classification of a record value, and the data section offset of a data record.                                                                  | Each node count above 0, each data section size, each record value                      |
| `check_get_ptr_from`   | The value of a pointer in the data section, for the four pointer sizes.                                                                              | Each control byte and each group of pointer bytes                                       |
| `check_read_node`      | `MMDB_read_node()` reads the records of the node with the given number, and it reads only bytes of the search tree.                                  | Each tree of 1 to 3 nodes, each record size, each node number, each content of the file |
| `check_lookup_24`      | A lookup gives the result of the "Search Lookup Algorithm" section.                                                                                  | Each tree of 2 nodes, a data section of 4 bytes, each address of 16 bits                |
| `check_lookup_28`      | The same for 28-bit records.                                                                                                                         | The same                                                                                |
| `check_lookup_32`      | The same for 32-bit records.                                                                                                                         | The same                                                                                |

The first four harnesses have no bound. Their results hold for each input.

`check_read_node` and the lookup harnesses have a bound on the size of the tree.
The lookup harnesses also use an address of 16 bits, not 32 or 128. CBMC needs
much more time for larger sizes: with 32 bits, a lookup harness needs minutes
for 24-bit and 32-bit records, and it did not finish in 5 minutes for 28-bit
records.

## How to run them

Install CBMC 6. The harnesses were written with CBMC 6.11.0. Then run:

```sh
./cbmc/run.sh
```

Each harness prints `VERIFICATION SUCCESSFUL`. The script stops at the first
harness that fails and prints the log, which has the inputs that break the
property.

## How to add a harness

- Write the expected result from the specification. A harness that copies the
  expression from the library proves nothing.
- Keep each `__CPROVER_assume()` small, and say in the table above what the
  inputs are. An assumption that is too strong makes the harness pass for no
  input.
- Plant a bug in the library and make sure that the harness fails.
- Add the name of the harness to `run.sh`.
