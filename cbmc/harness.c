// CBMC harnesses for the search tree code of libmaxminddb.
//
// This file includes the library source, so that the harnesses can call its
// static functions. Each harness is a function that CBMC runs on its own. It
// takes its inputs from the nondet_ functions, which stand for each possible
// value, and it states the expected result with assert().
//
// Each expected result is written from the MaxMind DB specification, not from
// the library code.
#include "maxminddb.c"

#include <assert.h>

uint8_t nondet_uint8(void);
uint16_t nondet_uint16(void);
uint32_t nondet_uint32(void);

// The number of address bits in the lookup harnesses. CBMC needs much more
// time for 32 bits. With 16 bits, the lookup takes its bits from two bytes of
// the address.
#define LOOKUP_ADDRESS_BITS 16

void check_record_getters(void);
void check_record_info(void);
void check_record_type(void);
void check_get_ptr_from(void);
void check_read_node(void);
void check_lookup_24(void);
void check_lookup_28(void);
void check_lookup_32(void);
static void check_lookup(uint16_t node_bytes);
static uint8_t *make_database(MMDB_s *const mmdb,
                              uint32_t node_count,
                              uint16_t node_bytes,
                              uint32_t data_size);
static bool record_is_valid(const MMDB_s *const mmdb, uint64_t record);
static uint32_t
spec_record(const uint8_t *node, uint16_t node_bytes, bool right);
static uint32_t big_endian(const uint8_t *bytes, int count);

// The getters give the records of the "Node Layout" section, for each node.
void check_record_getters(void) {
    uint8_t node[8];
    for (int i = 0; i < 8; i++) {
        node[i] = nondet_uint8();
    }

    assert(get_uint24(node) == spec_record(node, 6, false));
    assert(get_uint24(node + 3) == spec_record(node, 6, true));

    assert(get_left_28_bit_record(node) == spec_record(node, 7, false));
    assert(get_right_28_bit_record(node + 3) == spec_record(node, 7, true));

    assert(get_uint32(node) == spec_record(node, 8, false));
    assert(get_uint32(node + 4) == spec_record(node, 8, true));
}

// The library selects getters only for nodes of 6, 7 and 8 bytes, and it
// selects the getters and the place of the right record that fit that size.
void check_record_info(void) {
    MMDB_s mmdb = {0};
    mmdb.full_record_byte_size = nondet_uint16();

    record_info_s info = record_info_for_database(&mmdb);

    switch (mmdb.full_record_byte_size) {
        case 6:
            assert(info.record_length == 6 && info.right_record_offset == 3);
            assert(info.left_record_getter == &get_uint24);
            assert(info.right_record_getter == &get_uint24);
            break;
        case 7:
            assert(info.record_length == 7 && info.right_record_offset == 3);
            assert(info.left_record_getter == &get_left_28_bit_record);
            assert(info.right_record_getter == &get_right_28_bit_record);
            break;
        case 8:
            assert(info.record_length == 8 && info.right_record_offset == 4);
            assert(info.left_record_getter == &get_uint32);
            assert(info.right_record_getter == &get_uint32);
            break;
        default:
            // The callers take 0 to mean that the size is not supported.
            assert(info.right_record_offset == 0);
    }
}

// The four kinds of record value, for each node count, each data section size
// and each record value. MMDB_read_node() uses this classification for the
// records of a node, where the value 0 is not valid.
void check_record_type(void) {
    MMDB_s mmdb = {0};
    uint64_t node_count = mmdb.metadata.node_count = nondet_uint32();
    uint64_t data_size = mmdb.data_section_size = nondet_uint32();
    uint64_t record = nondet_uint32();
    __CPROVER_assume(node_count > 0);

    uint8_t type = record_type(&mmdb, record);

    assert((type == MMDB_RECORD_TYPE_SEARCH_NODE) ==
           (0 < record && record < node_count));
    assert((type == MMDB_RECORD_TYPE_EMPTY) == (record == node_count));
    assert((type == MMDB_RECORD_TYPE_DATA) ==
           (node_count + 16 <= record && record < node_count + 16 + data_size));
    assert((type == MMDB_RECORD_TYPE_INVALID) ==
           (record == 0 || (node_count < record && record < node_count + 16) ||
            record >= node_count + 16 + data_size));

    if (type == MMDB_RECORD_TYPE_DATA) {
        // "$data_section_offset = ( $record_value - $node_count ) - 16"
        uint32_t offset = data_section_offset_for_record(&mmdb, record);
        assert(offset < data_size);
        assert(node_count + 16 + offset == record);
    }
}

// The pointer value of the "Pointers" section, for each control byte and each
// group of pointer bytes.
void check_get_ptr_from(void) {
    uint8_t ctrl = nondet_uint8();
    uint8_t bytes[4];
    for (int i = 0; i < 4; i++) {
        bytes[i] = nondet_uint8();
    }
    uint32_t low_bits = ctrl & 7;

    // "appending the next byte to the last three bits to produce an 11-bit
    // value"
    assert(get_ptr_from(ctrl, bytes, 1) ==
           ((low_bits << 8) | big_endian(bytes, 1)));
    // "a 19-bit value + 2048"
    assert(get_ptr_from(ctrl, bytes, 2) ==
           ((low_bits << 16) | big_endian(bytes, 2)) + 2048);
    // "a 27-bit value + 526336"
    assert(get_ptr_from(ctrl, bytes, 3) ==
           ((low_bits << 24) | big_endian(bytes, 3)) + 526336);
    // "the pointer's value is contained in the next four bytes as a 32-bit
    // value. In this case, the last three bits of the control byte are
    // ignored."
    assert(get_ptr_from(ctrl, bytes, 4) == big_endian(bytes, 4));
}

// MMDB_read_node() reads the two records of the node with the given number,
// and it reads only bytes of the search tree. This holds for each tree of up
// to 3 nodes, each record size, and each node number.
void check_read_node(void) {
    uint32_t node_count = nondet_uint32();
    uint16_t node_bytes = nondet_uint16();
    uint32_t data_size = nondet_uint32();
    __CPROVER_assume(1 <= node_count && node_count <= 3);
    __CPROVER_assume(node_bytes == 6 || node_bytes == 7 || node_bytes == 8);
    __CPROVER_assume(data_size <= 4);

    MMDB_s mmdb;
    uint8_t *file = make_database(&mmdb, node_count, node_bytes, data_size);
    uint32_t node_number = nondet_uint32();

    MMDB_search_node_s node;
    int status = MMDB_read_node(&mmdb, node_number, &node);

    if (node_number >= node_count) {
        assert(status == MMDB_INVALID_NODE_NUMBER_ERROR);
        return;
    }

    const uint8_t *bytes =
        file + (size_t)node_number * mmdb.full_record_byte_size;
    uint32_t left = spec_record(bytes, mmdb.full_record_byte_size, false);
    uint32_t right = spec_record(bytes, mmdb.full_record_byte_size, true);
    assert(node.left_record == left);
    assert(node.right_record == right);

    if (record_is_valid(&mmdb, left) && record_is_valid(&mmdb, right)) {
        assert(status == MMDB_SUCCESS);
    } else {
        assert(status == MMDB_CORRUPT_SEARCH_TREE_ERROR);
    }
}

void check_lookup_24(void) { check_lookup(6); }

void check_lookup_28(void) { check_lookup(7); }

void check_lookup_32(void) { check_lookup(8); }

// A lookup gives the result of the "Search Lookup Algorithm" section. This
// holds for each tree of 2 nodes with the given node size, a data section of 4
// bytes, and each address of LOOKUP_ADDRESS_BITS bits. The sizes are fixed
// because CBMC needs much more time when they can vary. The loop below is the
// algorithm of the specification.
static void check_lookup(uint16_t node_bytes) {
    MMDB_s mmdb;
    uint8_t *file = make_database(&mmdb, 2, node_bytes, 4);
    mmdb.metadata.ip_version = 4;
    mmdb.depth = LOOKUP_ADDRESS_BITS;
    uint64_t node_count = mmdb.metadata.node_count;
    uint64_t data_size = mmdb.data_section_size;

    uint8_t address[LOOKUP_ADDRESS_BITS / 8];
    for (int i = 0; i < LOOKUP_ADDRESS_BITS / 8; i++) {
        address[i] = nondet_uint8();
    }

    MMDB_lookup_result_s result = {0};
    int status = find_address_in_search_tree(&mmdb, address, AF_INET, &result);

    uint32_t address_bits = big_endian(address, LOOKUP_ADDRESS_BITS / 8);
    uint64_t record = 0;
    uint16_t depth = 0;
    while (depth < LOOKUP_ADDRESS_BITS && record < node_count) {
        // "The leftmost bit corresponds to the first node in the search
        // tree. For each bit, a value of 0 means we choose the left record
        // in a node, and a value of 1 means we choose the right record."
        bool right = (address_bits >> (LOOKUP_ADDRESS_BITS - 1 - depth)) & 1;
        record =
            spec_record(file + (size_t)record * node_bytes, node_bytes, right);
        depth++;
    }

    if (record == node_count) {
        assert(status == MMDB_SUCCESS);
        assert(!result.found_entry);
    } else if (node_count + 16 <= record &&
               record < node_count + 16 + data_size) {
        assert(status == MMDB_SUCCESS);
        assert(result.found_entry);
        assert(result.netmask == depth);
        assert(result.entry.offset == record - node_count - 16);
    } else {
        // The record is not valid, or it is a node number after the last
        // bit of the address.
        assert(status == MMDB_CORRUPT_SEARCH_TREE_ERROR);
    }
}

// Sets up mmdb as MMDB_open() does for a file that has a search tree, the
// separator, and a data section. Each byte of the file can have each value.
// The buffer has the exact size of the file, so CBMC reports a read after its
// end.
static uint8_t *make_database(MMDB_s *const mmdb,
                              uint32_t node_count,
                              uint16_t node_bytes,
                              uint32_t data_size) {
    size_t tree_size = (size_t)node_count * node_bytes;
    size_t file_size = tree_size + MMDB_DATA_SECTION_SEPARATOR + data_size;
    uint8_t *file = malloc(file_size);
    __CPROVER_assume(file != NULL);
    __CPROVER_havoc_object(file);

    *mmdb = (MMDB_s){0};
    mmdb->file_content = file;
    mmdb->file_size = (ssize_t)file_size;
    mmdb->data_section = file + tree_size + MMDB_DATA_SECTION_SEPARATOR;
    mmdb->data_section_size = data_size;
    mmdb->metadata.node_count = node_count;
    mmdb->metadata.record_size = (uint16_t)(node_bytes * 4);
    mmdb->full_record_byte_size = node_bytes;

    return file;
}

// The rule of MMDB_read_node() for a record of a node: a node number other
// than 0, the node count, or a value that points into the data section.
static bool record_is_valid(const MMDB_s *const mmdb, uint64_t record) {
    uint64_t node_count = mmdb->metadata.node_count;
    if (record == 0) {
        return false;
    }
    if (record <= node_count) {
        return true;
    }
    return node_count + 16 <= record &&
           record < node_count + 16 + mmdb->data_section_size;
}

// The left or the right record of a node of 6, 7 or 8 bytes, as the "Node
// Layout" section of the specification gives it.
static uint32_t
spec_record(const uint8_t *node, uint16_t node_bytes, bool right) {
    if (node_bytes == 6) {
        return big_endian(right ? node + 3 : node, 3);
    }
    if (node_bytes == 7) {
        // "4 bits of each pointer are combined into the middle byte. For
        // both records, they are prepended and end up in the most
        // significant position."
        uint32_t high_bits = right ? node[3] & 0x0f : node[3] >> 4;
        return (high_bits << 24) | big_endian(right ? node + 4 : node, 3);
    }
    return big_endian(right ? node + 4 : node, 4);
}

static uint32_t big_endian(const uint8_t *bytes, int count) {
    uint32_t value = 0;
    for (int i = 0; i < count; i++) {
        value = (value << 8) | bytes[i];
    }
    return value;
}
