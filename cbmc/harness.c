// CBMC harnesses for the search tree code and the data section code of
// libmaxminddb.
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

// A field of a section, as the "Data Field Format" section of the
// specification gives it.
typedef struct spec_field_s {
    // False if the bytes at the offset are not a field of this version of the
    // format, or if the field does not end in the section.
    bool valid;
    // The type number, 1 through 15.
    uint32_t type;
    // For a pointer, the value of the pointer.
    uint32_t pointer;
    // The size of the payload in bytes. For a map or an array, the number of
    // entries. For a boolean, the value.
    uint64_t size;
    // The offset of the payload, or of the first entry of a map or an array.
    uint64_t payload;
    // The offset after the field. For a map or an array, this is the offset
    // of the first entry.
    uint64_t end;
} spec_field_s;

// The number of address bits in the harnesses for a lookup from the top node:
// the bits of an IPv4 address.
#ifndef LOOKUP_ADDRESS_BITS
    #define LOOKUP_ADDRESS_BITS 32
#endif

// The largest number of address bits in the harnesses that start a lookup at
// each state. With 128, a harness covers each lookup in an IPv6 tree, and it
// needs several minutes.
#ifndef LOOKUP_WINDOW_BITS
    #define LOOKUP_WINDOW_BITS 32
#endif

// The largest section in the decode_one() harness. The default is the limit
// of the format: "the data section size for the database is limited to 4GB".
#ifndef DECODE_SECTION_SIZE
    #define DECODE_SECTION_SIZE UINT32_MAX
#endif

// The size of the section in the skip harness. CBMC needs much more time for
// a larger section.
#ifndef SKIP_SECTION_SIZE
    #define SKIP_SECTION_SIZE 6
#endif

void check_record_getters(void);
void check_record_info(void);
void check_record_type(void);
void check_get_ptr_from(void);
void check_read_node(void);
void check_lookup_24(void);
void check_lookup_28(void);
void check_lookup_32(void);
void check_lookup_window_24(void);
void check_lookup_window_28(void);
void check_lookup_window_32(void);
void check_ipv4_start_node_24(void);
void check_ipv4_start_node_28(void);
void check_ipv4_start_node_32(void);
void check_decode_one(void);
void check_skip(void);
static void check_lookup(uint16_t node_bytes);
static void check_lookup_window(uint16_t node_bytes);
static void check_ipv4_start_node(uint16_t node_bytes);
static void check_lookup_result(const MMDB_s *const mmdb,
                                int status,
                                const MMDB_lookup_result_s *const result,
                                uint64_t record,
                                uint16_t depth);
static void check_decoded_payload(const MMDB_entry_data_s *const entry,
                                  const uint8_t *payload,
                                  uint32_t type,
                                  uint64_t size);
static int spec_skip(const uint8_t *section,
                     uint64_t section_size,
                     uint64_t offset,
                     int depth,
                     uint64_t *end);
static spec_field_s
spec_field(const uint8_t *section, uint64_t section_size, uint64_t offset);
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

// A lookup from the top node gives the result of the "Search Lookup
// Algorithm" section. This holds for each tree of 2 nodes with the given node
// size, a data section of 4 bytes, and each address of LOOKUP_ADDRESS_BITS
// bits. The sizes are fixed because CBMC needs much more time when they can
// vary. The loop below is the algorithm of the specification.
static void check_lookup(uint16_t node_bytes) {
    MMDB_s mmdb;
    uint8_t *file = make_database(&mmdb, 2, node_bytes, 4);
    mmdb.metadata.ip_version = 4;
    mmdb.depth = LOOKUP_ADDRESS_BITS;
    uint64_t node_count = mmdb.metadata.node_count;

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

    check_lookup_result(&mmdb, status, &result, record, depth);
}

void check_lookup_window_24(void) { check_lookup_window(6); }

void check_lookup_window_28(void) { check_lookup_window(7); }

void check_lookup_window_32(void) { check_lookup_window(8); }

// A lookup that starts at each state and uses up to LOOKUP_WINDOW_BITS bits
// at each place of an address of 128 bits gives the result of the "Search
// Lookup Algorithm" section. The state is a record value and the number of
// bits that the search has used.
//
// The library starts the lookup of an IPv4 address in an IPv6 tree from a
// saved state, so the harness can give it each state. The tree has 2 nodes of
// the given size, and the data section has 4 bytes.
static void check_lookup_window(uint16_t node_bytes) {
    MMDB_s mmdb;
    uint8_t *file = make_database(&mmdb, 2, node_bytes, 4);
    mmdb.metadata.ip_version = 6;
    uint64_t node_count = mmdb.metadata.node_count;

    uint16_t start_bit = nondet_uint16();
    uint16_t end_bit = nondet_uint16();
    __CPROVER_assume(start_bit <= end_bit && end_bit <= 128);
    __CPROVER_assume(end_bit - start_bit <= LOOKUP_WINDOW_BITS);
    mmdb.ipv4_start_node.node_value = nondet_uint32();
    mmdb.ipv4_start_node.netmask = start_bit;
    mmdb.depth = end_bit;

    uint8_t address[16];
    for (int i = 0; i < 16; i++) {
        address[i] = nondet_uint8();
    }

    MMDB_lookup_result_s result = {0};
    int status = find_address_in_search_tree(&mmdb, address, AF_INET, &result);

    uint64_t record = mmdb.ipv4_start_node.node_value;
    uint16_t depth = start_bit;
    while (depth < end_bit && record < node_count) {
        // The bits of the address, the most significant bit of each byte
        // first.
        bool right = (address[depth / 8] >> (7 - depth % 8)) & 1;
        record =
            spec_record(file + (size_t)record * node_bytes, node_bytes, right);
        depth++;
    }

    check_lookup_result(&mmdb, status, &result, record, depth);
}

void check_ipv4_start_node_24(void) { check_ipv4_start_node(6); }

void check_ipv4_start_node_28(void) { check_ipv4_start_node(7); }

void check_ipv4_start_node_32(void) { check_ipv4_start_node(8); }

static void check_ipv4_start_node(uint16_t node_bytes) {
    MMDB_s mmdb;
    uint8_t *file = make_database(&mmdb, 2, node_bytes, 4);
    mmdb.metadata.ip_version = 6;
    mmdb.depth = 128;
    uint64_t node_count = mmdb.metadata.node_count;

    int status = find_ipv4_start_node(&mmdb);

    uint64_t record = 0;
    uint16_t depth = 0;
    while (depth < 96 && record < node_count) {
        record =
            spec_record(file + (size_t)record * node_bytes, node_bytes, false);
        depth++;
    }

    assert(status == MMDB_SUCCESS);
    assert(mmdb.ipv4_start_node.node_value == record);
    assert(mmdb.ipv4_start_node.netmask == depth);
}

// The result of a lookup that ended at a record after depth bits.
static void check_lookup_result(const MMDB_s *const mmdb,
                                int status,
                                const MMDB_lookup_result_s *const result,
                                uint64_t record,
                                uint16_t depth) {
    uint64_t node_count = mmdb->metadata.node_count;
    uint64_t data_size = mmdb->data_section_size;

    if (record == node_count) {
        assert(status == MMDB_SUCCESS);
        assert(!result->found_entry);
    } else if (node_count + 16 <= record &&
               record < node_count + 16 + data_size) {
        assert(status == MMDB_SUCCESS);
        assert(result->found_entry);
        assert(result->netmask == depth);
        assert(result->entry.offset == record - node_count - 16);
    } else {
        // The record is not valid, or it is a node number after the last
        // bit of the address.
        assert(status == MMDB_CORRUPT_SEARCH_TREE_ERROR);
    }
}

// decode_one() reads the field at an offset of a section, and it reads only
// bytes of the section. This holds for each section size up to
// DECODE_SECTION_SIZE, each content of the section, and each offset. The
// expected result is the "Data Field Format" section of the specification.
void check_decode_one(void) {
    uint32_t section_size = nondet_uint32();
    __CPROVER_assume(section_size <= DECODE_SECTION_SIZE);
    // The buffer has the exact size of the section, so CBMC reports a read
    // after its end.
    uint8_t *section = malloc(section_size);
    __CPROVER_assume(section != NULL);

    MMDB_s mmdb = {0};
    mmdb.data_section = section;
    mmdb.data_section_size = section_size;

    uint32_t offset = nondet_uint32();
    MMDB_entry_data_s entry = {0};
    int status = decode_one(&mmdb, offset, &entry);

    spec_field_s field = spec_field(section, section_size, offset);
    if (!field.valid) {
        assert(status == MMDB_INVALID_DATA_ERROR);
        return;
    }

    assert(status == MMDB_SUCCESS);
    assert(entry.has_data && entry.offset == offset);
    assert(entry.type == field.type);
    assert(entry.offset_to_next == field.end);

    switch (field.type) {
        case MMDB_DATA_TYPE_POINTER:
            assert(entry.pointer == field.pointer);
            break;
        case MMDB_DATA_TYPE_MAP:
        case MMDB_DATA_TYPE_ARRAY:
            assert(entry.data_size == field.size);
            break;
        case MMDB_DATA_TYPE_BOOLEAN:
            assert(entry.boolean == (field.size == 1));
            break;
        default:
            check_decoded_payload(
                &entry, section + field.payload, field.type, field.size);
    }
}

// The value of a field with a payload of size bytes. Numbers are big-endian.
static void check_decoded_payload(const MMDB_entry_data_s *const entry,
                                  const uint8_t *payload,
                                  uint32_t type,
                                  uint64_t size) {
    uint64_t number = 0;
    uint64_t high = 0;
    for (uint64_t i = 0; i < size && i < 16; i++) {
        high = (high << 8) | (number >> 56);
        number = (number << 8) | payload[i];
    }

    switch (type) {
        case MMDB_DATA_TYPE_UTF8_STRING:
            assert(entry->data_size == size);
            // An empty string has no bytes to point to.
            assert(size == 0 || (const uint8_t *)entry->utf8_string == payload);
            break;
        case MMDB_DATA_TYPE_BYTES:
            assert(entry->data_size == size);
            assert(entry->bytes == payload);
            break;
        case MMDB_DATA_TYPE_UINT16:
            assert(entry->uint16 == number);
            break;
        case MMDB_DATA_TYPE_UINT32:
            assert(entry->uint32 == number);
            break;
        case MMDB_DATA_TYPE_INT32:
            // "The signed 32-bit integers are stored using the 2's
            // complement representation."
            assert((uint32_t)entry->int32 == number);
            break;
        case MMDB_DATA_TYPE_UINT64:
            assert(entry->uint64 == number);
            break;
        case MMDB_DATA_TYPE_UINT128:
            assert((uint64_t)entry->uint128 == number);
            assert((uint64_t)(entry->uint128 >> 64) == high);
            break;
        case MMDB_DATA_TYPE_FLOAT: {
            uint32_t bits;
            memcpy(&bits, &entry->float_value, sizeof(bits));
            assert(bits == number);
        } break;
        case MMDB_DATA_TYPE_DOUBLE: {
            uint64_t bits;
            memcpy(&bits, &entry->double_value, sizeof(bits));
            assert(bits == number);
        } break;
        default:
            assert(false);
    }
}

// A reader that looks for one key of a map skips each other field, and it
// does not follow the pointers in them. The library decodes the header of a
// field with decode_one() and then skips its entries with
// skip_map_or_array(). The two end at the offset after the field, and they
// read only bytes of the section. They fail exactly when the field, or a
// field inside it, is not valid, or when the field is deeper than the limit
// of the library. This holds for a section of SKIP_SECTION_SIZE bytes, each
// content, and each offset.
//
// run.sh sets MAXIMUM_DATA_STRUCTURE_DEPTH to a small number for this
// harness. The recursion then ends early, and CBMC can do the check.
void check_skip(void) {
    // The size is fixed, because CBMC needs much more time when it can vary.
    // The field can start at each offset, so it can have each number of
    // bytes up to the size before the end of the section.
    uint32_t section_size = SKIP_SECTION_SIZE;
    uint8_t *section = malloc(section_size);
    __CPROVER_assume(section != NULL);

    MMDB_s mmdb = {0};
    mmdb.data_section = section;
    mmdb.data_section_size = section_size;

    uint32_t offset = nondet_uint32();
    MMDB_entry_data_s entry = {0};
    int status = decode_one(&mmdb, offset, &entry);
    if (status == MMDB_SUCCESS) {
        status = skip_map_or_array(&mmdb, &entry, 0);
    }

    uint64_t end;
    int expected = spec_skip(section, section_size, offset, 0, &end);
    assert(status == expected);
    if (expected == MMDB_SUCCESS) {
        assert(entry.offset_to_next == end);
    }
}

// Gives the offset after the field at the offset, with its entries. A pointer
// ends after its own bytes. Returns MMDB_INVALID_DATA_ERROR if the field, or
// a field inside it, is not valid. "The keys are always UTF-8 strings": a key
// is a string, or a pointer, which this function does not follow.
//
// depth is the number of maps and arrays that the field is in. The library
// stops with MMDB_DECODER_LIMIT_ERROR at a field whose depth is
// MAXIMUM_DATA_STRUCTURE_DEPTH. The specification leaves this limit to the
// reader.
static int spec_skip(const uint8_t *section,
                     uint64_t section_size,
                     uint64_t offset,
                     int depth,
                     uint64_t *end) {
    spec_field_s field = spec_field(section, section_size, offset);
    if (!field.valid) {
        return MMDB_INVALID_DATA_ERROR;
    }
    if (depth >= MAXIMUM_DATA_STRUCTURE_DEPTH) {
        return MMDB_DECODER_LIMIT_ERROR;
    }
    *end = field.end;

    if (field.type == MMDB_DATA_TYPE_MAP) {
        for (uint64_t i = 0; i < field.size; i++) {
            spec_field_s key = spec_field(section, section_size, *end);
            if (!key.valid || (key.type != MMDB_DATA_TYPE_UTF8_STRING &&
                               key.type != MMDB_DATA_TYPE_POINTER)) {
                return MMDB_INVALID_DATA_ERROR;
            }
            int status =
                spec_skip(section, section_size, key.end, depth + 1, end);
            if (status != MMDB_SUCCESS) {
                return status;
            }
        }
    } else if (field.type == MMDB_DATA_TYPE_ARRAY) {
        for (uint64_t i = 0; i < field.size; i++) {
            int status = spec_skip(section, section_size, *end, depth + 1, end);
            if (status != MMDB_SUCCESS) {
                return status;
            }
        }
    }
    return MMDB_SUCCESS;
}

static spec_field_s
spec_field(const uint8_t *section, uint64_t section_size, uint64_t offset) {
    spec_field_s field = {0};

    // "Each field starts with a control byte."
    if (offset >= section_size) {
        return field;
    }
    uint8_t ctrl = section[offset];
    // The position in the section. It has 64 bits, so that it cannot wrap.
    uint64_t position = offset + 1;

    // "The first three bits of the control byte tell you what type the field
    // is. If these bits are all 0, then this is an "extended" type, which
    // means that the next byte contains the actual type."
    field.type = ctrl >> 5;
    if (field.type == 0) {
        if (position >= section_size) {
            return field;
        }
        uint8_t extended = section[position];
        position++;
        // The types 8 through 15. The types 12 and 13 are deprecated.
        if (extended < 1 || extended > 8 || extended == 5 || extended == 6) {
            return field;
        }
        field.type = 7 + extended;
    }

    if (field.type == MMDB_DATA_TYPE_POINTER) {
        // "The first two bits indicate the size."
        uint32_t pointer_bytes = ((ctrl >> 3) & 3) + 1;
        if (position + pointer_bytes > section_size) {
            return field;
        }
        uint32_t low_bits = ctrl & 7;
        uint32_t raw = big_endian(section + position, (int)pointer_bytes);
        field.pointer = pointer_bytes == 1   ? ((low_bits << 8) | raw)
                        : pointer_bytes == 2 ? ((low_bits << 16) | raw) + 2048
                        : pointer_bytes == 3 ? ((low_bits << 24) | raw) + 526336
                                             : raw;
        field.size = pointer_bytes;
        field.payload = position;
        field.end = position + pointer_bytes;
        field.valid = true;
        return field;
    }

    // "If the five bits are smaller than 29, then those bits are the payload
    // size in bytes." For 29, 30 and 31, the size is in the next 1, 2 or 3
    // bytes.
    field.size = ctrl & 31;
    if (field.size >= 29) {
        int size_bytes = (int)field.size - 28;
        if (position + (uint64_t)size_bytes > section_size) {
            return field;
        }
        uint32_t base = field.size == 29 ? 29 : field.size == 30 ? 285 : 65821;
        field.size =
            (uint64_t)base + big_endian(section + position, size_bytes);
        position += (uint64_t)size_bytes;
    }
    field.payload = position;

    // "the length information for maps indicates how many key/value pairs it
    // contains, not its length in bytes."
    if (field.type == MMDB_DATA_TYPE_MAP ||
        field.type == MMDB_DATA_TYPE_ARRAY) {
        field.end = position;
        field.valid = true;
        return field;
    }

    // "The length information for a boolean type will always be 0 or 1,
    // indicating the value. There is no payload for this field."
    if (field.type == MMDB_DATA_TYPE_BOOLEAN) {
        field.end = position;
        field.valid = field.size <= 1;
        return field;
    }

    // The payload must be in the section, and a number must not be longer
    // than its type.
    uint64_t max_size = field.type == MMDB_DATA_TYPE_UINT16    ? 2
                        : field.type == MMDB_DATA_TYPE_UINT32  ? 4
                        : field.type == MMDB_DATA_TYPE_INT32   ? 4
                        : field.type == MMDB_DATA_TYPE_UINT64  ? 8
                        : field.type == MMDB_DATA_TYPE_UINT128 ? 16
                                                               : UINT64_MAX;
    bool bad_fixed_size =
        (field.type == MMDB_DATA_TYPE_FLOAT && field.size != 4) ||
        (field.type == MMDB_DATA_TYPE_DOUBLE && field.size != 8);
    field.end = position + field.size;
    field.valid =
        field.end <= section_size && field.size <= max_size && !bad_fixed_size;
    return field;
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
