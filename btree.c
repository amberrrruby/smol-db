#include "btree.h"
#include "wal.h"

// general btree layout
enum {
	NODE_TYPE_OFFSET = 0,
	NODE_TYPE_SIZE = sizeof(uint8_t),
	PARENT_OFFSET = NODE_TYPE_OFFSET + NODE_TYPE_SIZE,
	PARENT_SIZE = sizeof(uint32_t),
	PAGE_LSN_OFFSET = PARENT_OFFSET + PARENT_SIZE,
	PAGE_LSN_SIZE = sizeof(uint64_t),
	COMMON_HEADER_SIZE = PAGE_LSN_OFFSET + PAGE_LSN_SIZE,


	CATALOG_PASSWORD_OFFSET = COMMON_HEADER_SIZE,
	CATALOG_PASSWORD_SIZE = sizeof(uint64_t),
	CATALOG_NUM_PAGES_OFFSET = CATALOG_PASSWORD_OFFSET + CATALOG_PASSWORD_SIZE,
	CATALOG_NUM_PAGES_SIZE = sizeof(uint32_t),
	CATALOG_FREE_LIST_HEAD_OFFSET = CATALOG_NUM_PAGES_OFFSET + CATALOG_NUM_PAGES_SIZE,
	CATALOG_FREE_LIST_HEAD_SIZE = sizeof(uint32_t),
	CATALOG_NUM_ENTRIES_OFFSET = CATALOG_FREE_LIST_HEAD_OFFSET + CATALOG_FREE_LIST_HEAD_SIZE,
	CATALOG_NUM_ENTRIES_SIZE = sizeof(uint8_t), // calculation done in btree.h, this is enough
	CATALOG_HEADER_SIZE = CATALOG_NUM_ENTRIES_OFFSET + CATALOG_NUM_ENTRIES_SIZE,


	INTERNAL_NUM_CELLS_OFFSET = COMMON_HEADER_SIZE,
	INTERNAL_NUM_CELLS_SIZE = sizeof(uint32_t),
	INTERNAL_HEADER_SIZE =
		INTERNAL_NUM_CELLS_OFFSET +
		INTERNAL_NUM_CELLS_SIZE,


	INTERNAL_PTR_SIZE = sizeof(uint32_t),
	INTERNAL_KEY_SIZE = sizeof(IdType),
	INTERNAL_PAIR_SIZE = INTERNAL_PTR_SIZE + INTERNAL_KEY_SIZE,


	LEAF_NUM_CELLS_OFFSET = COMMON_HEADER_SIZE,
	LEAF_NUM_CELLS_SIZE = sizeof(uint32_t),
	LEAF_NEXT_PAGE_OFFSET =
		LEAF_NUM_CELLS_OFFSET +
		LEAF_NUM_CELLS_SIZE,
	LEAF_NEXT_PAGE_SIZE = sizeof(uint32_t),
	LEAF_PREVIOUS_PAGE_OFFSET =
		LEAF_NEXT_PAGE_OFFSET +
		LEAF_NEXT_PAGE_SIZE,
	LEAF_PREVIOUS_PAGE_SIZE = sizeof(uint32_t),
	LEAF_HEADER_SIZE =
		LEAF_PREVIOUS_PAGE_OFFSET +
		LEAF_PREVIOUS_PAGE_SIZE
};

// row data
// enum {
// 	LEAF_CELL_ID_SIZE = sizeof(uint32_t),
// 	LEAF_CELL_USERNAME_OFFSET = LEAF_CELL_ID_SIZE,
// 	LEAF_CELL_USERNAME_SIZE = sizeof(char) * 32,
// 	LEAF_CELL_EMAIL_OFFSET =
// 		LEAF_CELL_USERNAME_OFFSET +
// 		LEAF_CELL_USERNAME_SIZE,
// 	LEAF_CELL_EMAIL_SIZE = sizeof(char) * 255,
//
// 	CELL_SIZE = LEAF_CELL_ID_SIZE + LEAF_CELL_USERNAME_SIZE + LEAF_CELL_EMAIL_SIZE,
// };
// internal: 8, 32
// leaf: 8, 32, 32
// to index the 2nd cell's username, (assuming I'm on the right page, ) I do:
// leaf header offset + 2 * (leaf cell size) + leaf cell username offset.


typedef uint8_t Page;

// struct Pager {
//     int fd;
//     uint32_t num_pages;
//     Page* pages[TABLE_MAX_PAGES];
// }; // argh, good bye

struct BTree {
	Pager* pager;
	CatalogEntry* ce; // points to the on-page entry
};

// typedef enum {
// 	NODE_INTERNAL = 0,
// 	NODE_LEAF = 1
// } NodeType;

size_t column_byte_size(ColumnDefinition* const cd) {
	switch (cd->type) {
		case COL_INTEGER:
		case COL_REAL:
			return 8;
		case COL_BOOLEAN:
			return 1;
		case COL_VARCHAR:
			return cd->max_length;
	}
	fatal("[column_definition] got type other than the 4 enums?\n");
}

size_t table_row_size(TableDefinition* const td) {
	size_t result = 0;
	for (uint16_t i = 0; i < td->column_count; i++) {
		result += column_byte_size(&td->columns[i]);
	}
	return result;
}


// Page header utils
NodeType page_get_node_type(Page* page) {
	return (NodeType) page[NODE_TYPE_OFFSET];
}

void page_set_node_type(Page* page, NodeType type) {
	page[NODE_TYPE_OFFSET] = (uint8_t) type;
}

uint32_t page_get_parent_page_num(Page* page) {
	return *(uint32_t*)(page + PARENT_OFFSET);
}

void page_set_parent(Page* page, uint32_t parent_page_number) {
	*(uint32_t*)(page + PARENT_OFFSET) = parent_page_number;
}

uint64_t page_get_lsn(Page* page) {
	uint64_t lsn;
	memcpy(&lsn, page + PAGE_LSN_OFFSET, PAGE_LSN_SIZE);
	return lsn;
}

void page_set_lsn(Page* page, uint64_t lsn) {
	memcpy(page + PAGE_LSN_OFFSET, &lsn, PAGE_LSN_SIZE);
}

uint32_t leaf_page_get_cell_count(Page* page) {
	return *(uint32_t*)(page + LEAF_NUM_CELLS_OFFSET);
}

void leaf_page_set_cell_count(Page* page, uint32_t n) {
	*(uint32_t*) (page + LEAF_NUM_CELLS_OFFSET) = n;
}

uint32_t leaf_page_get_next_page_num(Page* page) {
	return *(uint32_t*)(page + LEAF_NEXT_PAGE_OFFSET);
}

void leaf_page_set_next_page_num(Page* page, uint32_t next_page_num) {
	*(uint32_t*) (page + LEAF_NEXT_PAGE_OFFSET) = next_page_num;
}

uint32_t leaf_page_get_previous_page_num(Page* page) {
	return *(uint32_t*)(page + LEAF_PREVIOUS_PAGE_OFFSET);
}

void leaf_page_set_previous_page_num(Page* page, uint32_t previous_page_num) {
	*(uint32_t*) (page + LEAF_PREVIOUS_PAGE_OFFSET) = previous_page_num;
}

void* leaf_page_get_cell(Page* page, uint32_t n) {
	return page
		+ LEAF_HEADER_SIZE
		+ n * CELL_SIZE;
}


uint32_t internal_page_get_key_count(Page* page) {
	return *(uint32_t*)(page + INTERNAL_NUM_CELLS_OFFSET);
}

void internal_page_set_key_count(Page* page, uint32_t n) {
	*(uint32_t*)(page + INTERNAL_NUM_CELLS_OFFSET) = n;
}

uint32_t internal_page_get_ptr(Page* page, uint32_t i) {
	return *(uint32_t*) (page + INTERNAL_HEADER_SIZE + i * INTERNAL_PAIR_SIZE);
}

void* internal_page_get_ptr_star(Page* page, uint32_t i) {
	return (void*) (page + INTERNAL_HEADER_SIZE + i * INTERNAL_PAIR_SIZE);
} // I messed up, these are needed for stage 10+

void internal_page_set_ptr(Page* page, uint32_t i, uint32_t new_ptr) {
	*(uint32_t*) (page + INTERNAL_HEADER_SIZE + i * INTERNAL_PAIR_SIZE) = new_ptr;
}

IdType internal_page_get_key(Page* page, IdType i) {
	return *(IdType*) (page + INTERNAL_HEADER_SIZE + i * INTERNAL_PAIR_SIZE + INTERNAL_PTR_SIZE);
}

void* internal_page_get_key_star(Page* page, IdType i) {
	return (void*) (page + INTERNAL_HEADER_SIZE + i * INTERNAL_PAIR_SIZE + INTERNAL_PTR_SIZE);
} // I messed up, these are needed for stage 10+

void internal_page_set_key(Page* page, uint32_t i, IdType new_key) {
	*(IdType*) (page + INTERNAL_HEADER_SIZE + i * INTERNAL_PAIR_SIZE + INTERNAL_PTR_SIZE) = new_key;
}

static uint32_t catalog_page_get_table_index(Page* catalog_page, const char* name) {
	size_t entry_index = 0;
	while (entry_index < CATALOG_PAGE_MAX_ENTRY_COUNT
		&& strncmp(
			(char*) &(catalog_page_get_entry_star(catalog_page, entry_index)->td.name),
			name,
			64
		)) {
		entry_index++;
	}
	if (entry_index == CATALOG_PAGE_MAX_ENTRY_COUNT) {
		fprintf(stderr, "[WARNING] tried to find table with the name %s but it didn't exist. 0xFFFFFFFF returned\n", name);
		return TABLE_NOT_FOUND_SENTINEL;
	}
	return entry_index;
}

static int is_catalog_entry_empty(CatalogEntry* entry) {
	for (uint32_t i = 0; i < 64; i++) {
		if (entry->td.name[i]) { return 0; }
	}
	return 1;
}

uint64_t catalog_page_get_password(Page* page) {
    uint64_t password;
    memcpy(&password, page + CATALOG_PASSWORD_OFFSET, CATALOG_PASSWORD_SIZE);
    return password;
}

void catalog_page_set_password(Page* page, uint64_t password) {
    memcpy(page + CATALOG_PASSWORD_OFFSET, &password, CATALOG_PASSWORD_SIZE);
}

uint32_t catalog_page_get_num_pages(Page* page) {
	uint32_t num_pages;
	memcpy(&num_pages, page + CATALOG_NUM_PAGES_OFFSET, CATALOG_NUM_PAGES_SIZE);
	return num_pages;
}

void catalog_page_set_num_pages(Page* page, uint32_t num_pages) {
	memcpy(page + CATALOG_NUM_PAGES_OFFSET, &num_pages, CATALOG_NUM_PAGES_SIZE);
}

uint32_t catalog_page_get_free_list_head(Page* page) {
    uint32_t head;
    memcpy(&head, page + CATALOG_FREE_LIST_HEAD_OFFSET, CATALOG_FREE_LIST_HEAD_SIZE);
    return head;
}

void catalog_page_set_free_list_head(Page* page, uint32_t head) {
    memcpy(page + CATALOG_FREE_LIST_HEAD_OFFSET, &head, CATALOG_FREE_LIST_HEAD_SIZE);
}

uint8_t catalog_page_get_num_entries(Page* page) {
	uint8_t num_entries;
	memcpy(&num_entries, page + CATALOG_NUM_ENTRIES_OFFSET, CATALOG_NUM_ENTRIES_SIZE);
	return num_entries;
}

void catalog_page_set_num_entries(Page* page, uint8_t num_entries) { // previously u32. IS THIS WHY???
	memcpy(page + CATALOG_NUM_ENTRIES_OFFSET, &num_entries, CATALOG_NUM_ENTRIES_SIZE);
}

CatalogEntry* catalog_page_get_entry_star(Page* catalog_page, size_t entry_index) {
	if (entry_index >= CATALOG_PAGE_MAX_ENTRY_COUNT) {
		fprintf(stderr, "[WARNING] tried to access table with entry index %llx which is OOB. NULL returned\n", entry_index);
		return NULL;
	}
	return (CatalogEntry*) (catalog_page + CATALOG_HEADER_SIZE + (entry_index * CATALOG_ENTRY_SIZE));
}

void catalog_page_set_entry(Page* catalog_page, CatalogEntry* ce, size_t entry_index) {
	if (entry_index >= CATALOG_PAGE_MAX_ENTRY_COUNT) {
		fatal("[catalog] tried to set an OOB entry_index");
	}
	memcpy(catalog_page + CATALOG_HEADER_SIZE + (entry_index * CATALOG_ENTRY_SIZE), ce, CATALOG_ENTRY_SIZE);
}

void catalog_page_set_root_page_num(CatalogEntry* ce, uint32_t root_page_num) {
	ce->root_page_num = root_page_num;
}


// Returns NULL if not found
CatalogEntry* catalog_find_entry(Pager* pager, const char* name) {
	Page* catalog_page = global_catalog_page;

	// uint8_t n = catalog_page_get_num_entries(catalog_page); // WRONG! [0, 1] -> [x, 1] -> fails to search 1.
	for (uint8_t i = 0; i < CATALOG_PAGE_MAX_ENTRY_COUNT; i++) {
		CatalogEntry* ce = catalog_page_get_entry_star(catalog_page, i);
		if (strncmp(ce->td.name, name, MAX_TABLE_NAME_LENGTH) == 0) {
			return ce;
		}
	}
	return NULL;
}


// Bootstrap function for initializing the Pager for B+-tree use.
void btree_init(Pager* pgr) {
	if (pgr->num_pages != 0) {
		fatal("[pager] a non-empty pager is given for bootstrapping a B+-tree contexted pager");
	}

	uint8_t zeros[PAGE_SIZE] = { 0 };
	if (pwrite_compat(pgr->fd, zeros, PAGE_SIZE, 0) == -1) {
		fatal("[btree_init] failed to write catalog page");
	}
	pgr->num_pages = 1;
	// Then catalog_init() must be called by caller to pin the catalog page for the session.
}

static Page* global_catalog_page = NULL;

void catalog_init() {
	if (global_catalog_page != NULL) {
		fprintf("[catalog] tried to init global catalog page singleton ptr which is not null");
		return;
	}
	FrameId fid = bp_pin(0);
	global_catalog_page = bp_get_page(fid); // bumps it permanantly to > 0.
}

static BTree* btree_open(
	Pager* pgr,
	CatalogEntry* ce,
	uint32_t root_page_num
) {
	BTree* btr = calloc(1, sizeof(BTree));
	if (btr == NULL) {
		fatal("[btree] malloc failed allocating btree");
	}
	btr->pager = pgr;
	btr->ce = ce;
	btree_set_root_page_num(btr, root_page_num);
	return btr;
}

TableDefinition* btree_get_table_definition(BTree* btr) {
	return &(btr->ce->td);
}

uint8_t btree_height(BTree* btr) {
	// Page* traversal = pager_get_page(
	// 	btr->pager,
	// 	btr->ce->root_page_num
	// );

	FrameId traversal_fid = bp_pin(btr->ce->root_page_num);
	Page* traversal = bp_get_page(traversal_fid);

	uint8_t height = 1;
	while (page_get_node_type(traversal) == NODE_INTERNAL) {
		// traversal = pager_get_page(btr->pager, internal_page_get_ptr(traversal, 0));
		uint32_t ptr = internal_page_get_ptr(traversal, 0);
		bp_unpin(traversal_fid, false);
		traversal_fid = bp_pin(ptr);
		traversal = bp_get_page(traversal_fid);
		++height;
	}
	return height;
}

static void btree_close(BTree* btr) {
	if (btr == NULL) { fatal("[btree] NULL given while trying to close btree"); }
	// TODO: change if btree owns the pager
	// pager_close(btr->pager);
	btr->pager = NULL;
	free(btr);
}


Pager* btree_get_pager(BTree* btr) {
	return btr->pager;
}

uint32_t btree_get_root_page_num(BTree* btr) {
	return btr->ce->root_page_num;
}

void btree_set_root_page_num(BTree* btr, uint32_t new_root_page_num) {
	Page* catalog_page = global_catalog_page;
	// WAL: WRITE STARTS HERE (CATALOG PAGE)
	catalog_page_set_root_page_num(btr->ce, new_root_page_num);
	// WAL: WRITE ENDS HERE (CATALOG PAGE)

	uint64_t lsn = wal_begin_write(0, page_get_lsn(catalog_page), catalog_page);
	page_set_lsn(catalog_page, lsn);
}

// Checking if `td` can fit within the 291 byte cell limit.
bool table_definition_size_limit_ok(TableDefinition const* const td) {
	uint16_t accumulated_size = 0;
	for (uint16_t i = 0; i < td->column_count; i++) {
		accumulated_size += td->columns[i].max_length + (i != 0); // +1 for is_null? byte. first column: id hardcode, cannot be null
		if (accumulated_size > CELL_SIZE) {
			return false;
		}
	}
	return true;
}

BTree* table_create(Pager* pager, TableDefinition const* const td) {
	if (!table_definition_size_limit_ok(td)) {
		fatal("[catalog] requested table definition too big, can't fit 291 bytes (sorry)\n");
	}
	// For creating not-yet on-disk tables.
	Page* catalog_page = global_catalog_page;
	size_t entry_index = 0;
	CatalogEntry* ce;
	uint32_t num_entries = catalog_page_get_num_entries(catalog_page);

	if (num_entries >= CATALOG_PAGE_MAX_ENTRY_COUNT) {
		fatal("[catalog] tried to create a table but catalog is already full (sorry)\n");
	}
	while (entry_index < CATALOG_PAGE_MAX_ENTRY_COUNT) {
		ce = catalog_page_get_entry_star(catalog_page, entry_index);
		if (is_catalog_entry_empty(ce)) { break; }
		if (!strncmp(ce->td.name, td->name, 64)) { fatal("[catalog] tried to create a table with an existing name. If you're trying to reopen the table, use `table_open`\n"); }
		entry_index++;
	}
	if (entry_index >= CATALOG_PAGE_MAX_ENTRY_COUNT) {
		fatal("[catalog] tried to create a table while catalog page entries are full\n");
	}
	// Else, found an empty entry.
	
	uint32_t new_root_page_num;
	pager_alloc_page(pager, &new_root_page_num);
	fprintf(stderr, "new_root_page_num: %d\n", new_root_page_num);

	// Page* new_root_page = pager_get_page(pager, new_root_page_num);
	FrameId new_root_page_fid = bp_pin(new_root_page_num);
	Page* new_root_page = bp_get_page(new_root_page_fid);

	page_set_node_type(new_root_page, NODE_LEAF);
	page_set_parent(new_root_page, PAGER_SENTINEL);
	leaf_page_set_next_page_num(new_root_page, PAGER_SENTINEL);
	leaf_page_set_previous_page_num(new_root_page, PAGER_SENTINEL);

	bp_unpin(new_root_page_fid, true);

	// WAL: WRITE STARTS HERE (CATALOG PAGE)
	memset(ce, 0, CATALOG_ENTRY_SIZE);
	strncpy(ce->td.name, td->name, 64);
	ce->td.column_count = td->column_count;
	memcpy(ce->td.columns, td->columns, sizeof(ColumnDefinition) * td->column_count);
	ce->root_page_num = new_root_page_num;
	catalog_page_set_num_entries(catalog_page, 1 + num_entries);
	// WAL: WRITE ENDS HERE (CATALOG PAGE)

	uint64_t lsn = wal_begin_write(0, page_get_lsn(catalog_page), catalog_page);
	page_set_lsn(catalog_page, lsn);

	return btree_open(pager, ce, new_root_page_num);
}

BTree* table_open(Pager* pager, const TableDefinition* const td) {
	// For reopening on-disk tables.
    Page* catalog_page = global_catalog_page;
    uint32_t idx = catalog_page_get_table_index(catalog_page, td->name);
    if (idx == TABLE_NOT_FOUND_SENTINEL) {
		return NULL;
	}
    CatalogEntry* ce = catalog_page_get_entry_star(catalog_page, idx);
    return btree_open(pager, ce, ce->root_page_num);
}

void table_drop(BTree* btree) {
	Pager* pager = btree->pager;
	Page* catalog_page = global_catalog_page;
	TableDefinition* td_on_page = &(btree->ce->td);
	_pager_free_page_recursive(pager, btree->ce->root_page_num);

	// Clear the entry in the catalog page.
	// WAL: WRITE STARTS HERE (CATALOG PAGE)
	memset(td_on_page, 0, CATALOG_ENTRY_SIZE);
	catalog_page_set_num_entries(
		catalog_page,
		catalog_page_get_num_entries(catalog_page) - 1
	);
	// WAL: WRITE ENDS HERE (CATALOG PAGE)

	uint64_t lsn = wal_begin_write(0, page_get_lsn(catalog_page), catalog_page);
	page_set_lsn(catalog_page, lsn);

	btree_close(btree);
}

void table_close(BTree* btree) {
	// For closing the execution context resource.
	btree_close(btree);
}

// Page* pager_get_page(Pager* pgr, uint32_t page_num) {
// 	// fprintf(stderr, "get_page %u\n", page_num);
// 	if (page_num >= pgr->num_pages) {
// 		fprintf(stderr, "tried to fetch a page that doesn't exist: %d, pager has %d pages", page_num, pgr->num_pages);
// 		fprintf(stderr, "did you do btree_init to initialize the pager for B+-tree use?");
// 		exit(EXIT_FAILURE);
// 	} else {
// 		if (pgr->pages[page_num] == NULL) { // Cache miss
// 			pgr->pages[page_num] = (Page*) malloc(PAGE_SIZE);
// 			ssize_t n = pread_compat(
// 				pgr->fd,
// 				pgr->pages[page_num],
// 				PAGE_SIZE,
// 				(off_t) page_num * PAGE_SIZE
// 			);
// 			if (n == -1) { fatal("[pager] pread_compat failed"); }
// 		}
// 	}
//
// 	return pgr->pages[page_num];
// }

// void pager_close(Pager* pgr) {
// 	for (uint32_t i = 0; i < pgr->num_pages; ++i) {
// 		if (pgr->pages[i] == NULL) {
// 			continue;
// 		}
// 		if (pwrite_compat(
// 			pgr->fd,
// 			pgr->pages[i],
// 			PAGE_SIZE,
// 			(off_t) i * PAGE_SIZE
// 		) == -1) { fatal("[pager] pwrite_compat failed"); }
// 		free(pgr->pages[i]);
// 		pgr->pages[i] = NULL;
// 	}
//
// 	fsync(pgr->fd);
// 	close(pgr->fd);
// 	free(pgr);
//
// 	wal_close(); // ... enough? "close WAL, then delete WAL"?
// }

void serialize_row(
	TableDefinition* td,
	Value* const values,
	uint8_t dest[CELL_SIZE]
) {
	memset(dest, 0, 1 * CELL_SIZE);
	size_t offset = 0;
	for (uint16_t i = 0; i < td->column_count; i++) {
		size_t size = column_byte_size(&td->columns[i]);
		switch (td->columns[i].type) {
			case COL_INTEGER:
				memcpy(dest + offset, &values[i].as_integer, size);
				break;
			case COL_REAL:
				memcpy(dest + offset, &values[i].as_real, size);
				break;
			case COL_BOOLEAN:
				memcpy(dest + offset, &values[i].as_boolean, size);
				break;
			case COL_VARCHAR:
				memcpy(dest + offset, &values[i].as_string, strnlen_compat(values[i].as_string, size));
				break;
			default:
				fatal("[serialize_row] got type other than the 4 enums?\n");
		}
		offset += size;
	}
}

void deserialize_row(
	TableDefinition* td,
	Value values[MAX_COLS],
	uint8_t* src
) {
	memset(values, 0, sizeof(Value) * MAX_COLS);
	size_t offset = 0;
	for (uint16_t i = 0; i < td->column_count; i++) {
		size_t size = column_byte_size(&td->columns[i]);
		switch (td->columns[i].type) {
			case COL_INTEGER:
				memcpy(&values[i].as_integer, src + offset, size);
				break;
			case COL_REAL:
				memcpy(&values[i].as_real, src + offset, size);
				break;
			case COL_BOOLEAN:
				memcpy(&values[i].as_boolean, src + offset, size);
				break;
			case COL_VARCHAR:
				memcpy(&values[i].as_string, src + offset, strnlen_compat(values[i].as_string, size));
				break;
			default:
				fatal("[serialize_row] got type other than the 4 enums?\n");
		}
		offset += size;
	}
}

void btree_insert(BTree* btr, void* row) {
	IdType key = *(IdType*) row;
	// Page* current_page = pager_get_page(btr->pager, btr->ce->root_page_num);
	FrameId current_page_fid = bp_pin(btr->ce->root_page_num);
	Page* current_page = bp_get_page(current_page_fid);
	uint32_t current_page_number = btr->ce->root_page_num;

	while (page_get_node_type(current_page) == NODE_INTERNAL) {
		// Binary search routine - exclusive bounds.
		uint32_t left = 0;
		uint32_t right = internal_page_get_key_count(current_page);

		while (left < right) {
			uint32_t mid = left + ((right - left) >> 1);
			IdType curr = internal_page_get_key(current_page, mid);
			if (curr < key) { left = mid + 1; }
			else { right = mid; }
		}
		current_page_number = internal_page_get_ptr(current_page, right);
		// current_page = pager_get_page(btr->pager, current_page_number);
		bp_unpin(current_page_fid, false);
		current_page_fid = bp_pin(current_page_number);
		current_page = bp_get_page(current_page_fid);
	}

	// Case when cell is full: do leaf split-and-insert
	// This guarantees that if we do shifting, it'll always be safe and will never run OOB.
	uint32_t cell_count = leaf_page_get_cell_count(current_page);
	if (cell_count == PAGE_MAX_CELL_COUNT) {
		leaf_split_and_insert(btr, current_page, current_page_number, row);
		bp_unpin(current_page_fid, true);
		return;
	}

	// Else, case when cell is not full. Normal insert.
	// We've made it to the leaf page.
	// Binary search routine - exclusive bounds.
	uint32_t left = 0;
	uint32_t right = leaf_page_get_cell_count(current_page);

	while (left < right) {
		uint32_t mid = left + ((right - left) >> 1);
		void* cell_ptr = leaf_page_get_cell(current_page, mid);
		IdType curr = *(IdType*) cell_ptr;
		if (curr < key) { left = mid + 1; }
		else { right = mid; }
	}
	void* insertion_point_on_page = leaf_page_get_cell(current_page, right);

	// WAL: WRITE STARTS HERE
	memmove(
		insertion_point_on_page + CELL_SIZE,
		insertion_point_on_page,
		CELL_SIZE * (cell_count - right)
	);

	memcpy(insertion_point_on_page, row, CELL_SIZE);

	leaf_page_set_cell_count(current_page, cell_count + 1);

	// WAL: WRITE ENDS HERE
	uint64_t lsn = wal_begin_write(
		current_page_number,
		page_get_lsn(current_page),
		current_page
	);
	page_set_lsn(current_page, lsn);
	bp_unpin(current_page_fid, true);
}

uint32_t btree_scan(BTree* btr, void* out, uint32_t max_rows) {
	// Page* current_page = pager_get_page(btr->pager, btr->ce->root_page_num);
	FrameId current_page_fid = bp_pin(btr->ce->root_page_num);
	Page* current_page = bp_get_page(current_page_fid);
	
	while (page_get_node_type(current_page) == NODE_INTERNAL) {
		// current_page = pager_get_page(
		// 	btr->pager,
		// 	internal_page_get_ptr(current_page, 0)
		// );
		uint32_t ptr = internal_page_get_ptr(current_page, 0);
		bp_unpin(current_page_fid, false);
		current_page_fid = bp_pin(ptr);
		current_page = bp_get_page(current_page_fid);
	}

	// uint32_t num_rows_written = leaf_page_get_cell_count(the_only_page);
	// num_rows_written = max_rows < num_rows_written ? max_rows : num_rows_written; // ugly min()
	uint32_t num_rows_on_page = leaf_page_get_cell_count(current_page);
	uint32_t page_row_cursor = 0;
	uint32_t i = 0;

	while (i < max_rows) {
		if (page_row_cursor == num_rows_on_page) {
			if (leaf_page_get_next_page_num(current_page) == PAGER_SENTINEL) { break; }
			// current_page = pager_get_page(
			// 	btr->pager,
			// 	leaf_page_get_next_page_num(current_page)
			// );
			uint32_t ptr = leaf_page_get_next_page_num(current_page);
			bp_unpin(current_page_fid, false);
			current_page_fid = bp_pin(ptr);
			current_page = bp_get_page(current_page_fid);

			num_rows_on_page = leaf_page_get_cell_count(current_page);
			page_row_cursor = 0;
		}
		memcpy(
			(uint8_t*) out + (i * CELL_SIZE),
			leaf_page_get_cell(current_page, page_row_cursor),
			CELL_SIZE
		);
		++page_row_cursor;
		++i;
	}
	bp_unpin(current_page_fid, false);
	return i;
}

bool btree_lookup(BTree *bt, IdType key, void* out) {
	// Page* current_page = pager_get_page(bt->pager, bt->ce->root_page_num);
	FrameId current_page_fid = bp_pin(bt->ce->root_page_num);
	Page* current_page = bp_get_page(current_page_fid);

	while (page_get_node_type(current_page) == NODE_INTERNAL) {
		// Binary search routine - exclusive bounds.
		uint32_t left = 0;
		uint32_t right = internal_page_get_key_count(current_page);

		while (left < right) {
			uint32_t mid = left + ((right - left) >> 1);
			IdType curr = internal_page_get_key(current_page, mid);
			if (curr < key) { left = mid + 1; }
			else { right = mid; }
		}
		// current_page = pager_get_page(
		// 	bt->pager,
		// 	internal_page_get_ptr(current_page, right)
		// );
		uint32_t ptr = internal_page_get_ptr(current_page, 0);
		bp_unpin(current_page_fid, false);
		current_page_fid = bp_pin(ptr);
		current_page = bp_get_page(current_page_fid);
	}
	
	// We've made it to the leaf page.
	// Binary search routine - exclusive bounds.
	uint32_t left = 0;
	uint32_t right = leaf_page_get_cell_count(current_page);

	while (left < right) {
		uint32_t mid = left + ((right - left) >> 1);
		void* cell_ptr = leaf_page_get_cell(current_page, mid);
		IdType curr = *(IdType*) cell_ptr;
		if (curr == key) {
			memcpy(out, cell_ptr, CELL_SIZE);
			return true;
		}
		else if (curr < key) { left = mid + 1; }
		else { right = mid; }
	}
	bp_unpin(current_page_fid, false);
	return false;
}

void internal_split_and_insert(
	BTree* btr,
	Page* page,
	uint32_t page_number,
	IdType insert_key,
	uint32_t insert_ptr,
	bool wal_has_started
) {
	Pager* pgr = btr->pager;

	// Allocate left, right internal pages
	uint32_t left_page_num;
	uint32_t right_page_num;
	pager_alloc_page(pgr, &left_page_num);
	pager_alloc_page(pgr, &right_page_num);

	// Page* left_page = pager_get_page(pgr, left_page_num);
	// Page* right_page = pager_get_page(pgr, right_page_num);

	FrameId left_page_fid = bp_pin(left_page_num);
	Page* left_page = bp_get_page(left_page_fid);
	FrameId right_page_fid = bp_pin(right_page_num);
	Page* right_page = bp_get_page(right_page_fid);

	uint32_t internal_key_count = internal_page_get_key_count(page);
	uint32_t full_internal_key_ptr_count = 1 + (internal_key_count * 2);
	uint32_t attempted_total_key_ptr_count = full_internal_key_ptr_count + 2;
	uint32_t attempted_total_key_count = (attempted_total_key_ptr_count - 1) / 2;
	uint32_t mid = attempted_total_key_ptr_count / 2;

	IdType   tmp_keys[attempted_total_key_count];
	uint32_t tmp_ptrs[attempted_total_key_count + 1];

	// Fill: copy existing keys/ptrs, inserting the new pair in sorted position
	uint32_t key_idx = 0;
	while (key_idx < internal_key_count) {
		tmp_ptrs[key_idx] = internal_page_get_ptr(page, key_idx);
		IdType curr_key = internal_page_get_key(page, key_idx);
		if (curr_key >= insert_key) break;
		tmp_keys[key_idx] = curr_key;
		key_idx++;
	}
	if (key_idx == internal_key_count) {
		tmp_ptrs[key_idx] = internal_page_get_ptr(page, key_idx);
	}
	tmp_keys[key_idx] = insert_key;
	tmp_ptrs[key_idx + 1] = insert_ptr;
	for (uint32_t i = key_idx; i < internal_key_count; i++) {
		tmp_keys[i + 1] = internal_page_get_key(page, i);
		tmp_ptrs[i + 2] = internal_page_get_ptr(page, i + 1);
	}

	// Distribution — same logic as before, direct substitution
	// WAL: WRITE STARTS HERE (LEFT, RIGHT PAGES)
	for (uint32_t i = 0; i < mid / 2; ++i) {
		internal_page_set_ptr(left_page, i, tmp_ptrs[i]);
		internal_page_set_key(left_page, i, tmp_keys[i]);
	}
	internal_page_set_ptr(left_page, mid / 2, tmp_ptrs[mid / 2]);
	IdType key_to_promote = tmp_keys[mid / 2];
	for (uint32_t i = (mid / 2) + 1; i < attempted_total_key_count; ++i) {
		internal_page_set_ptr(right_page, i - ((mid / 2) + 1), tmp_ptrs[i]);
		internal_page_set_key(right_page, i - ((mid / 2) + 1), tmp_keys[i]);
	}
	internal_page_set_ptr(right_page, attempted_total_key_count / 2, tmp_ptrs[attempted_total_key_count]);
	
	// Housekeeping for the parent page
	


	/**
	 *
	 * I absolutely give up. This "ptr" below will go stale and this problem went stray for months unnoticed.
	 * How did tests not catch this? This absolutely horrifies me.
	 * Maybe I shouldn't let LLMs generate tests ever, like probably never at all. And that I should unit test
	 * every single unit of code, so pedantic I vomit over it and it will still never be enough.
	 * But this bug is surfaced by the same model I followed along to build this. I'm so confused.
	 *
	 */
	uint32_t parent_ptr_of_splitted_page = page_get_parent_page_num(page);



	Page* parent_page; // "unsafe"-ly scoped here, but both branches define these two so it's fine. Needed for housekeeping for the two children internal pages

	if (parent_ptr_of_splitted_page == PAGER_SENTINEL) {
	
		// WAL: WRITE STARTS HERE (SPLITTED INTERNAL PAGE)
		// NOTE: WAL might have already started because in leaf split, we edited
		// [ ... | ptr | ... ] -> [ ... | EDITED_L | ... ] -> [ ... | EDITED_L | new_key | new_ptr | ... ]
		// the second change is done before starting the recursive call. So the WAL has started, so don't touch that
		// Reuse `page` as the new parent node
		// - set node type
		page_set_node_type(page, NODE_INTERNAL);
		// - set parent
		page_set_parent(page, PAGER_SENTINEL);
		// - set internal key count
		internal_page_set_key_count(page, 1);
		// - insert the left page ptr
		internal_page_set_ptr(page, 0, left_page_num);
		// - insert the key to promote
		internal_page_set_key(page, 0, key_to_promote);
		// - insert the right page ptr
		internal_page_set_ptr(page, 1, right_page_num);

		// WAL: WRITE ENDS HERE (SPLITTED INTERNAL PAGE)
		uint64_t page_lsn;
		if (!wal_has_started) {
			page_lsn = wal_begin_write(
				page_number,
				page_get_lsn(page),
				page
			);
			page_set_lsn(page, page_lsn);
		}
		
		parent_ptr_of_splitted_page = page_number;
		parent_page = page;
	} else {

		// parent_page = pager_get_page(pgr, parent_ptr_of_splitted_page);
		FrameId parent_page_fid = bp_pin(parent_ptr_of_splitted_page);
		Page* parent_page = bp_get_page(parent_page_fid);

		if (internal_page_get_key_count(parent_page) == PAGE_MAX_KEY_COUNT) {
			internal_split_and_insert(btr, parent_page, parent_ptr_of_splitted_page, key_to_promote, right_page_num, false);
		} else {
			// void* ptr_slot = The ptr slot to the old page on its parent
			uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);

			// Binary search for the page's ptr slot on its parent page. Exclusive bounds.
			uint32_t left = 0;
			uint32_t right = parent_page_key_count;
			while (left < right) {
				uint32_t mid = left + ((right - left) >> 1);
				IdType curr_key = internal_page_get_key(parent_page, mid);
				if (curr_key < key_to_promote) { left = mid + 1; }
				else { right = mid; }
			}

			// Copied from `internal_page_get_ptr` definition since void* needed instead of uint32_t
			void* ptr_slot = parent_page + INTERNAL_HEADER_SIZE + left * INTERNAL_PAIR_SIZE;

			ptr_slot += INTERNAL_PTR_SIZE; // so it points at the original key slot

			// WAL: WRITE STARTS HERE (PARENT OF SPLITTED INTERNAL PAGE)
			// if ptr_slot is not the last ptr of the page
			if (left != parent_page_key_count) {
				// memmove, to right: INTERNAL_PAIR_SIZE bytes,
				// the window from ptr_slot to last existing ptr slot
				memmove(
					ptr_slot + INTERNAL_PAIR_SIZE,
					ptr_slot,
					(parent_page_key_count - left) * INTERNAL_PAIR_SIZE
				);
			}
			// the original ptr slot = left_page_num
			internal_page_set_ptr(parent_page, left, left_page_num);
			// the new ptr slot = right_page_num
			internal_page_set_ptr(parent_page, left + 1, right_page_num);
			// the new key slot = key_to_promote
			internal_page_set_key(parent_page, left, key_to_promote);
			// - set internal num keys (internal cell header)
			internal_page_set_key_count(parent_page, parent_page_key_count + 1);

			// WAL: WRITE ENDS HERE (PARENT OF SPLITTED INTERNAL PAGE)
			uint64_t parent_page_lsn = wal_begin_write(
				parent_ptr_of_splitted_page,
				page_get_lsn(parent_page),
				parent_page
			);
			page_set_lsn(parent_page, parent_page_lsn);

			// FREE LIST: SPLITTED PAGE IS GC-ED
			pager_free_page(pgr, page_number);
		}
		bp_unpin(parent_page_fid, true);
	}

	// Housekeeping for the new pages
	// - set node type
	page_set_node_type(left_page, NODE_INTERNAL);
	page_set_node_type(right_page, NODE_INTERNAL);
	// - set parent
	page_set_parent(left_page, parent_ptr_of_splitted_page);
	page_set_parent(right_page, parent_ptr_of_splitted_page);
	// - set key count
	// ex. max = 4 keys, page can't fit 5. split 2, 2, promote 1.
	// ex. max = 5 keys, page can't fit 6. split 3, 2, promote 1.
	// we have `attempted_total_key_ptr_count` = 1 + 2 * "attempted total key count"
	internal_page_set_key_count(left_page, attempted_total_key_count / 2);
	internal_page_set_key_count(right_page, (attempted_total_key_count - 1) / 2);

	// WAL: WRITE ENDS HERE (LEFT, RIGHT PAGES)
	uint64_t left_page_lsn = wal_begin_write(
		left_page_num,
		page_get_lsn(left_page),
		left_page
	);
	uint64_t right_page_lsn = wal_begin_write(
		right_page_num,
		page_get_lsn(right_page),
		right_page
	);

	page_set_lsn(left_page, left_page_lsn);
	page_set_lsn(right_page, right_page_lsn);

	// Housekeeping for the children of the SPLITTED internal page - change their parent ptrs
	// Upper bound copied from a few lines above. Inclusive upper bound because #ptrs = #keys + 1.
	for (uint32_t i = 0; i <= attempted_total_key_count / 2; ++i) {
		uint32_t child_page_num = internal_page_get_ptr(left_page, i);

		// Page* child_page = pager_get_page(pgr, child_page_num);
		FrameId child_page_fid = bp_pin(child_page_num);
		Page* child_page = bp_get_page(child_page_fid);

		// WAL: WRITE STARTS HERE (CHILD PAGE)
		page_set_parent(child_page, left_page_num);
		// WAL: WRITE ENDS HERE (CHILD PAGE)
		uint64_t child_page_lsn = wal_begin_write(
			child_page_num,
			page_get_lsn(child_page),
			child_page
		);
		page_set_lsn(child_page, child_page_lsn);
		bp_unpin(child_page_fid, true);
	}

	for (uint32_t i = 0; i <= (attempted_total_key_count - 1) / 2; ++i) {
		uint32_t child_page_num = internal_page_get_ptr(right_page, i);

		// Page* child_page = pager_get_page(pgr, child_page_num);
		FrameId child_page_fid = bp_pin(child_page_num);
		Page* child_page = bp_get_page(child_page_fid);

		// WAL: WRITE STARTS HERE (CHILD PAGE)
		page_set_parent(child_page, right_page_num);
		// WAL: WRITE ENDS HERE (CHILD PAGE)
		uint64_t child_page_lsn = wal_begin_write(
			child_page_num,
			page_get_lsn(child_page),
			child_page
		);
		page_set_lsn(child_page, child_page_lsn);
		bp_unpin(child_page_fid, true);
	}

	bp_unpin(left_page_fid, true);
	bp_unpin(right_page_fid, true);
}

/*
 * 4+1 keys (5+1 ptrs)
 * [ ... | ptr0 | key0 | ptr1 | key1 | ptr2 | key2 | ptr3 | key3 | ptr4 ] + key4 + ptr5
 *
 * splits into:
 *
 * left:  [ ... | ptr0 | key0 | ptr1 | key1 | ptr2 | UNUSED ]
 * carry up: key2, ptr_RIGHT
 * right: [ ... | ptr3 | key3 | ptr4 | key4 | ptr5 | UNUSED ]
 *
 *
 * 5+1 keys (6+1 ptrs)
 * [ ... | ptr0 | key0 | ptr1 | key1 | ptr2 | key2 | ptr3 | key3 | ptr4 | key4 | ptr5 ] + key5 + ptr6
 *
 * splits into:
 *
 * left:  [ ... | ptr0 | key0 | ptr1 | key1 | ptr2 | key2 | ptr3 | UNUSED ]
 * carry up: key3, ptr_RIGHT
 * right: [ ... | ptr4 | key4 | ptr5 | key5 | ptr6 | UNUSED ]
 *
 **/

void leaf_split_and_insert(BTree* btr, Page* page, uint32_t page_number, void* row) {
	Pager* pgr = btr->pager;

	// Allocate left, right leaves
	uint32_t left_leaf_page_num;
	uint32_t right_leaf_page_num;
	pager_alloc_page(pgr, &left_leaf_page_num);
	pager_alloc_page(pgr, &right_leaf_page_num);

	// Page* left_leaf_page = pager_get_page(pgr, left_leaf_page_num);
	// Page* right_leaf_page = pager_get_page(pgr, right_leaf_page_num);

	FrameId left_leaf_page_fid = bp_pin(left_leaf_page_num);
	Page* left_leaf_page = bp_get_page(left_leaf_page_fid);
	FrameId right_leaf_page_fid = bp_pin(right_leaf_page_num);
	Page* right_leaf_page = bp_get_page(right_leaf_page_fid);

	// Copy into tmp array so all cells of leaf + to-insert row is in sorted order in that array
	uint32_t attempted_total_cell_count = PAGE_MAX_CELL_COUNT + 1;
	uint8_t tmp[attempted_total_cell_count][CELL_SIZE];
	uint32_t tmp_idx = 0;
	uint32_t mid = attempted_total_cell_count / 2;

	while (tmp_idx < PAGE_MAX_CELL_COUNT) {
		void* cell_i = leaf_page_get_cell(page, tmp_idx);
		if (*(IdType*) cell_i >= *(IdType*) row) {
			break;
		}
		memcpy(&tmp[tmp_idx], cell_i, CELL_SIZE);
		++tmp_idx;
	}
	
	memcpy(&tmp[tmp_idx], (void*) row, CELL_SIZE);
	++tmp_idx;

	while (tmp_idx < attempted_total_cell_count) {
		void* cell_i = leaf_page_get_cell(page, tmp_idx - 1);
		memcpy(&tmp[tmp_idx], cell_i, CELL_SIZE);
		++tmp_idx;
	}

	// WAL: WRITE STARTS HERE (LEFT, RIGHT PAGES)
	// Distribution: 0..=mid go left; mid+1..=end go right
	for (uint32_t i = 0; i <= mid; ++i) {
		void* dest_cell = leaf_page_get_cell(left_leaf_page, i);
		memcpy(dest_cell, &tmp[i], CELL_SIZE);
	}

	for (uint32_t i = mid + 1; i < PAGE_MAX_CELL_COUNT + 1; ++i) {
		void* dest_cell = leaf_page_get_cell(right_leaf_page, i - (mid + 1));
		memcpy(dest_cell, &tmp[i], CELL_SIZE);
	}

	// Capture old "next leaf" pointer
	uint32_t old_page_next_page_num = leaf_page_get_next_page_num(page);
	// Capture old "pref leaf" pointer
	uint32_t old_page_previous_page_num = leaf_page_get_previous_page_num(page);
	uint32_t parent_page_num = page_get_parent_page_num(page);

	// - set parents
	// Set here now so internal_split_and_insert will fix it for us
	if (parent_page_num == PAGER_SENTINEL) {
		page_set_parent(left_leaf_page, page_number);
		page_set_parent(right_leaf_page, page_number);
	} else {
		page_set_parent(left_leaf_page, parent_page_num);
		page_set_parent(right_leaf_page, parent_page_num);
	}

	if (parent_page_num == PAGER_SENTINEL) {
		// Overwrite current page as an internal node:
		// set its key count, promoted key, two child pointers
		
		// NOTE: `page` is NOT unpinned here. proceed with editing, caller unpins with isDirty? = true
		// WAL: WRITE STARTS HERE (SPLITTED LEAF PAGE)
		// Headers:
		// - change node type (common header)
		page_set_node_type(page, NODE_INTERNAL);
		// - cell parent remains the same
		// - set internal num keys (internal cell header)
		internal_page_set_key_count(page, 1);
		// - set ptr_0 to left page's page number
		internal_page_set_ptr(page, 0, left_leaf_page_num);
		// - set key_0 to the mid element's id
		internal_page_set_key(page, 0, *(IdType*) tmp[mid]);
		// - set ptr_1 to right page's page number
		internal_page_set_ptr(page, 1, right_leaf_page_num);

		// WAL: WRITE ENDS HERE (SPLITTED LEAF PAGE)
		uint64_t page_lsn = wal_begin_write(
			page_number,
			page_get_lsn(page),
			page
		);
		page_set_lsn(page, page_lsn);
	} else {
		// Page* parent_page = pager_get_page(pgr, parent_page_num);

		FrameId parent_page_fid = bp_pin(parent_page_num);
		Page* parent_page = bp_get_page(parent_page_fid);

		// void* ptr_slot = The ptr slot to the old page on its parent
		uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);
		// Binary search for the page's ptr slot on its parent page. Exclusive bounds.
		uint32_t left = 0;
		uint32_t right = parent_page_key_count;
		while (left < right) {
			uint32_t mid2 = left + ((right - left) >> 1);
			IdType curr_key = internal_page_get_key(parent_page, mid2);
			if (curr_key < *(IdType*) tmp[mid]) { left = mid2 + 1; }
			else { right = mid2; }
		}

		// WAL: WRITE STARTS HERE (PARENT OF SPLITTED LEAF PAGE)
		// the original ptr slot = left_leaf_page_num
		// ptr[left] being dealt with first, since it's just "replacing the old slot"
		// (The two remaining is dealt with below)
		internal_page_set_ptr(parent_page, left, left_leaf_page_num);

		// fixing pointers: who has next ptr pointing to the original "being-split" page, fix its next-page-ptr.
		uint32_t previous_page_num = leaf_page_get_previous_page_num(page);
		if (previous_page_num != PAGER_SENTINEL) { // if there exists a previous page:
			// Page* previous_page = pager_get_page(pgr, previous_page_num);

			FrameId previous_page_fid = bp_pin(previous_page_num);
			Page* previous_page = bp_get_page(previous_page_fid);

			// WAL: WRITE STARTS HERE (PREVIOUS PAGE OF SPLITTED LEAF PAGE)
			leaf_page_set_next_page_num(previous_page, left_leaf_page_num);
			// WAL: WRITE ENDS HERE (PREVIOUS PAGE OF SPLITTED LEAF PAGE)
			uint64_t previous_page_lsn = wal_begin_write(
				previous_page_num,
				page_get_lsn(previous_page),
				previous_page
			);
			page_set_lsn(previous_page, previous_page_lsn);

			bp_unpin(previous_page_fid, true);
		}

		// fixing pointers: who has prev ptr pointing to the original "being-split" page, fix its prev-page-ptr.
		uint32_t next_page_num = leaf_page_get_next_page_num(page);
		if (next_page_num != PAGER_SENTINEL) { // if there exists a next page:
			// Page* next_page = pager_get_page(pgr, next_page_num);
			FrameId next_page_fid = bp_pin(next_page_num);
			Page* next_page = bp_get_page(next_page_fid);

			// WAL: WRITE STARTS HERE (NEXT PAGE OF SPLITTED LEAF PAGE)
			leaf_page_set_previous_page_num(next_page, right_leaf_page_num);
			// WAL: WRITE ENDS HERE (NEXT PAGE OF SPLITTED LEAF PAGE)
			uint64_t next_page_lsn = wal_begin_write(
				next_page_num,
				page_get_lsn(next_page),
				next_page
			);
			page_set_lsn(next_page, next_page_lsn);
			bp_unpin(next_page_fid, true);
		}

		if (parent_page_key_count == PAGE_MAX_KEY_COUNT) {
			internal_split_and_insert(btr, parent_page, parent_page_num, *(IdType*) tmp[mid], right_leaf_page_num, true);
		} else {
			// Copied from `internal_page_get_ptr` definition since void* needed instead of uint32_t
			void* ptr_slot = parent_page + INTERNAL_HEADER_SIZE + left * INTERNAL_PAIR_SIZE;

			// [ ... | ptr_a | key_a | ptr_b | key_b | ... ]
			// into
			// [ ... | ptr_a | NEWKEYSLOT | NEWPTRSLOT | key_a | ptr_b | key_b | ... ]
			//
			// so point here:
			// [ ... | ptr_a | key_a | ptr_b | key_b | ... ]
			//                 ^   ---shift right--->
			//
			// [ ... | ptr_a | UNUSED ]
			//                 ^   (no shifting needed)
			// into
			// [ ... | ptr_a | NEWKEYSLOT | NEWPTRSLOT | UNUSED ]
			
			ptr_slot += INTERNAL_PTR_SIZE; // so it points at the original key slot
			
			// if ptr_slot is not the last ptr of the page
			if (left != parent_page_key_count) {
				// memmove, to right: INTERNAL_PAIR_SIZE bytes,
				// the window from ptr_slot to last existing ptr slot
				memmove(
					ptr_slot + INTERNAL_PAIR_SIZE,
					ptr_slot,
					(parent_page_key_count - left) * INTERNAL_PAIR_SIZE
				);
			}
			// the new ptr slot = right_leaf_page_num
			internal_page_set_ptr(parent_page, left + 1, right_leaf_page_num);
			// the new key slot = tmp[mid].id
			internal_page_set_key(parent_page, left, *(IdType*) tmp[mid]);
			// - set internal num keys (internal cell header)
			internal_page_set_key_count(parent_page, parent_page_key_count + 1);
		}

		// WAL: WRITE ENDS HERE (PARENT OF SPLITTED LEAF PAGE)
		uint64_t parent_page_lsn = wal_begin_write(
			parent_page_num,
			page_get_lsn(parent_page),
			parent_page
		);
		page_set_lsn(parent_page, parent_page_lsn);

		// FREE LIST: SPLITTED LEAF PAGE IS GC-ED
		pager_free_page(pgr, page_number);

		bp_unpin(parent_page_fid, true);
	}

	// Leaves:
	// - set node type
	page_set_node_type(left_leaf_page, NODE_LEAF);
	page_set_node_type(right_leaf_page, NODE_LEAF);
	// - set cell count
	// ex. max = 5, page can't fit 6. split 3, 3.
	// ex. max = 4, page can't fit 5. split 3, 2.
	leaf_page_set_cell_count(left_leaf_page, (attempted_total_cell_count + 1) / 2);
	leaf_page_set_cell_count(right_leaf_page, attempted_total_cell_count / 2);
	// - set pointers
	leaf_page_set_next_page_num(left_leaf_page, right_leaf_page_num);
	leaf_page_set_next_page_num(right_leaf_page, old_page_next_page_num);
	leaf_page_set_previous_page_num(left_leaf_page, old_page_previous_page_num);
	leaf_page_set_previous_page_num(right_leaf_page, left_leaf_page_num);

	// WAL: WRITE ENDS HERE (LEFT, RIGHT PAGES)
	uint64_t left_leaf_page_lsn = wal_begin_write(
		left_leaf_page_num,
		page_get_lsn(left_leaf_page),
		left_leaf_page
	);
	uint64_t right_leaf_page_lsn = wal_begin_write(
		right_leaf_page_num,
		page_get_lsn(right_leaf_page),
		right_leaf_page
	);

	page_set_lsn(left_leaf_page, left_leaf_page_lsn);
	page_set_lsn(right_leaf_page, right_leaf_page_lsn);

	bp_unpin(left_leaf_page_fid, true);
	bp_unpin(right_leaf_page_fid, true);
}


void internal_page_underflow_check(
	BTree* bt,
	Page* current_page,
	uint32_t current_page_ptr,
	uint32_t current_page_ptr_idx,
	bool wal_has_started
) {
	fprintf(stderr, "\ncurrent_page_ptr: %u; current_page_ptr_idx: %u; internal_page_get_key_count(current_page): %u\n", current_page_ptr, current_page_ptr_idx, internal_page_get_key_count(current_page));
	assert(page_get_node_type(current_page) == NODE_INTERNAL);
	if (page_get_parent_page_num(current_page) == PAGER_SENTINEL
		|| internal_page_get_key_count(current_page) >= (PAGE_MAX_KEY_COUNT + 1) / 2) {
		return;
	}
	uint32_t parent_page_num = page_get_parent_page_num(current_page);

	// Page* parent_page = pager_get_page(bt->pager, parent_page_num);
	FrameId parent_page_fid = bp_pin(parent_page_num);
	Page* parent_page = bp_get_page(parent_page_fid);

	uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);

	uint32_t right_page_ptr_idx = current_page_ptr_idx + 1;
	uint32_t right_page_ptr = current_page_ptr_idx < parent_page_key_count
		? internal_page_get_ptr(parent_page, right_page_ptr_idx)
		: 0;
	// Page* right_page = current_page_ptr_idx < parent_page_key_count // (parent_page_key_count + 1) - 1
	// 	? pager_get_page(bt->pager, right_page_ptr)
	// 	: (Page*) 0; // if condition fails, this won't be accessed
	
	bool right_page_pinned = false;
	FrameId right_page_fid;
	Page* right_page = NULL;
	if (current_page_ptr_idx < parent_page_key_count) {
		right_page_fid = bp_pin(right_page_ptr);
		right_page = bp_get_page(right_page_fid);
		right_page_pinned = true;
	}

	uint32_t left_page_ptr_idx = current_page_ptr_idx - 1;
	uint32_t left_page_ptr = current_page_ptr_idx > 0
		? internal_page_get_ptr(parent_page, left_page_ptr_idx)
		: 0;
	// Page* left_page = current_page_ptr_idx > 0
	// 	? pager_get_page(bt->pager, left_page_ptr)
	// 	: (Page*) 0; // if condition fails, this won't be accessed

	bool left_page_pinned = false;
	FrameId left_page_fid;
	Page* left_page = NULL;

	if (current_page_ptr_idx > 0) {
		left_page_fid = bp_pin(left_page_ptr);
		left_page = bp_get_page(left_page_fid);
		left_page_pinned = true;
	}
	
	// WAL: WRITE STARTS HERE (CURRENT PAGE) SCOPED OUTSIDE THE 4 BIG CASES!
	if (current_page_ptr_idx < parent_page_key_count && internal_page_get_key_count(right_page) > (PAGE_MAX_KEY_COUNT + 1) / 2) {
		// Borrow from right case
		IdType sep_key = internal_page_get_key(parent_page, current_page_ptr_idx);
		uint32_t right_page_first_ptr = internal_page_get_ptr(right_page, 0);
		IdType right_page_first_key = internal_page_get_key(right_page, 0);
		uint32_t current_page_key_count = internal_page_get_key_count(current_page);

		// WAL: WRITE STARTS HERE (PARENT PAGE, RIGHT PAGE, BORROWED PAGE)
		// Page* borrowed_page = pager_get_page(bt->pager, right_page_first_ptr);
		FrameId borrowed_page_fid = bp_pin(right_page_first_ptr);
		Page* borrowed_page = bp_get_page(borrowed_page_fid);
	
		internal_page_set_key_count(current_page, current_page_key_count + 1);
		internal_page_set_key(current_page, current_page_key_count, sep_key);
		internal_page_set_ptr(current_page, current_page_key_count + 1, right_page_first_ptr);
		internal_page_set_key(parent_page, current_page_ptr_idx, right_page_first_key);
		void* right_page_first_ptr_star = internal_page_get_ptr_star(right_page, 0);
		void* right_page_rest_ptr_star = internal_page_get_ptr_star(right_page, 1);
		uint32_t right_page_new_key_count = internal_page_get_key_count(right_page) - 1;
		memmove(
			right_page_first_ptr_star,
			right_page_rest_ptr_star,
			INTERNAL_PAIR_SIZE * right_page_new_key_count + INTERNAL_PTR_SIZE
		);
		internal_page_set_key_count(right_page, right_page_new_key_count);
		page_set_parent(borrowed_page, current_page_ptr);

		// WAL: WRITE ENDS HERE (PARENT PAGE, RIGHT PAGE, BORROWED PAGE)
		uint64_t parent_page_lsn = wal_begin_write(
			parent_page_num,
			page_get_lsn(parent_page),
			parent_page
		);
		uint64_t right_page_lsn = wal_begin_write(
			right_page_ptr,
			page_get_lsn(right_page),
			right_page
		);
		uint64_t borrowed_page_lsn = wal_begin_write(
			right_page_first_ptr,
			page_get_lsn(borrowed_page),
			borrowed_page
		);
		page_set_lsn(parent_page, parent_page_lsn);
		page_set_lsn(right_page, right_page_lsn);
		page_set_lsn(borrowed_page, borrowed_page_lsn);

		bp_unpin(borrowed_page_fid, true);
		bp_unpin(right_page_fid, true);
		if (left_page_pinned) {
			bp_unpin(left_page_fid, false);
		}
		bp_unpin(parent_page_fid, true);

	} else if (current_page_ptr_idx > 0 && internal_page_get_key_count(left_page) > (PAGE_MAX_KEY_COUNT + 1) / 2) {
		// Borrow from left case
		IdType sep_key = internal_page_get_key(parent_page, current_page_ptr_idx - 1);
		void* current_page_first_ptr_star = internal_page_get_ptr_star(current_page, 0);
		void* current_page_second_ptr_star = internal_page_get_ptr_star(current_page, 1);
		uint32_t current_page_key_count = internal_page_get_key_count(current_page);

		uint32_t left_page_key_count = internal_page_get_key_count(left_page);
		uint32_t left_page_last_ptr = internal_page_get_ptr(left_page, left_page_key_count);
		IdType left_page_last_key = internal_page_get_key(left_page, left_page_key_count - 1);

		// WAL: WRITE STARTS HERE (LEFT PAGE, PARENT PAGE, BORROWED PAGE)
		// Page* borrowed_page = pager_get_page(bt->pager, left_page_last_ptr);
		FrameId borrowed_page_fid = bp_pin(left_page_last_ptr);
		Page* borrowed_page = bp_get_page(borrowed_page_fid);

		memmove(
			current_page_second_ptr_star,
			current_page_first_ptr_star,
			INTERNAL_PAIR_SIZE * current_page_key_count + INTERNAL_PTR_SIZE
		);
		internal_page_set_key_count(current_page, current_page_key_count + 1);
		internal_page_set_key_count(left_page, left_page_key_count - 1);
		internal_page_set_ptr(current_page, 0, left_page_last_ptr);
		internal_page_set_key(current_page, 0, sep_key);
		internal_page_set_key(parent_page, current_page_ptr_idx - 1, left_page_last_key);
		page_set_parent(borrowed_page, current_page_ptr);

		// WAL: WRITE ENDS HERE (LEFT PAGE, PARENT PAGE, BORROWED PAGE)
		uint64_t left_page_lsn = wal_begin_write(
			left_page_ptr,
			page_get_lsn(left_page),
			left_page
		);
		uint64_t parent_page_lsn = wal_begin_write(
			parent_page_num,
			page_get_lsn(parent_page),
			parent_page
		);
		uint64_t borrowed_page_lsn = wal_begin_write(
			left_page_last_ptr,
			page_get_lsn(borrowed_page),
			borrowed_page
		);

		page_set_lsn(left_page, left_page_lsn);
		page_set_lsn(parent_page, parent_page_lsn);
		page_set_lsn(borrowed_page, borrowed_page_lsn);

		bp_unpin(borrowed_page_fid, true);
		if (right_page_pinned) {
			bp_unpin(right_page_fid, true);
		}
		bp_unpin(left_page_fid, false);
		bp_unpin(parent_page_fid, true);

	} else {
		// WAL: WRITE STARTS HERE (PARENT PAGE) SCOPED HERE FOR CLOSING RECURSION CASE
		if (current_page_ptr_idx < parent_page_key_count) {
			// Merge from right case
			IdType sep_key = internal_page_get_key(parent_page, current_page_ptr_idx);
			uint32_t current_page_key_count = internal_page_get_key_count(current_page);
			uint32_t right_page_key_count = internal_page_get_key_count(right_page);

			internal_page_set_key_count(current_page, 1 + current_page_key_count + right_page_key_count);
			void* right_page_contents = internal_page_get_ptr_star(right_page, 0);
			for (uint32_t j = 0; j <= right_page_key_count; j++) {
				uint32_t child_page_num = internal_page_get_ptr(right_page, j);

				// Page* child_page = pager_get_page(bt->pager, child_page_num);
				FrameId child_page_fid = bp_pin(child_page_num);
				Page* child_page = bp_get_page(child_page_fid);

				// WAL: WRITE STARTS HERE (RIGHT PAGE CHILDREN)
				page_set_parent(child_page, current_page_ptr);
				// WAL: WRITE ENDS HERE (RIGHT PAGE CHILDREN)
				uint64_t child_page_lsn = wal_begin_write(
					child_page_num,
					page_get_lsn(child_page),
					child_page
				);
				page_set_lsn(child_page, child_page_lsn);

				bp_unpin(child_page_fid, true);
			}
			internal_page_set_key(current_page, current_page_key_count, sep_key);
			void* current_page_after_sep_key_star = internal_page_get_ptr_star(current_page, current_page_key_count + 1);
			memcpy(
				current_page_after_sep_key_star,
				right_page_contents,
				right_page_key_count * INTERNAL_PAIR_SIZE + INTERNAL_PTR_SIZE
			);

			uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);
			if (current_page_ptr_idx < parent_page_key_count) {
				void* parent_page_src = internal_page_get_key_star(parent_page, current_page_ptr_idx + 1);
				void* parent_page_dest = internal_page_get_key_star(parent_page, current_page_ptr_idx);
				memmove(
					parent_page_dest,
					parent_page_src,
					INTERNAL_PAIR_SIZE * (parent_page_key_count - current_page_ptr_idx - 1)
				);
			}
			internal_page_set_key_count(parent_page, parent_page_key_count - 1);

			// FREE LIST: RIGHT PAGE IS GC-ED
			pager_free_page(bt->pager, right_page_ptr);

			if (left_page_pinned) {
				bp_unpin(left_page_fid, false);
			}
			bp_unpin(right_page_fid, false);

		} else if (current_page_ptr_idx > 0) {
			// Merge from left case
			IdType sep_key = internal_page_get_key(parent_page, current_page_ptr_idx - 1);
			uint32_t current_page_key_count = internal_page_get_key_count(current_page);
			void* current_page_first_ptr_star = internal_page_get_ptr_star(current_page, 0);
			uint32_t left_page_key_count = internal_page_get_key_count(left_page);
			size_t size_to_shift = INTERNAL_PAIR_SIZE * current_page_key_count + INTERNAL_PTR_SIZE;
			size_t offset_to_shift = INTERNAL_PAIR_SIZE * (left_page_key_count + 1);

			memmove(
				current_page_first_ptr_star + offset_to_shift,
				current_page_first_ptr_star,
				size_to_shift
			);
			for (uint32_t j = 0; j <= left_page_key_count; j++) {
				uint32_t child_page_num = internal_page_get_ptr(left_page, j);

				// Page* child_page = pager_get_page(bt->pager, child_page_num);
				FrameId child_page_fid = bp_pin(child_page_num);
				Page* child_page = bp_get_page(child_page_fid);

				// WAL: WRITE STARTS HERE (LEFT PAGE CHILDREN)
				page_set_parent(child_page, current_page_ptr);
				// WAL: WRITE ENDS HERE (LEFT PAGE CHILDREN)
				uint64_t child_page_lsn = wal_begin_write(
					child_page_num,
					page_get_lsn(child_page),
					child_page
				);
				page_set_lsn(child_page, child_page_lsn);

				bp_unpin(child_page_fid, true);
			}
			void* left_page_first_ptr_star = internal_page_get_ptr_star(left_page, 0);
			memcpy(
				current_page_first_ptr_star,
				left_page_first_ptr_star,
				INTERNAL_PAIR_SIZE * left_page_key_count + INTERNAL_PTR_SIZE
			);
			internal_page_set_key_count(current_page, 1 + current_page_key_count + left_page_key_count);
			internal_page_set_key(current_page, left_page_key_count, sep_key);
			void* parent_page_src = internal_page_get_ptr_star(parent_page, current_page_ptr_idx);
			void* parent_page_dest = internal_page_get_ptr_star(parent_page, current_page_ptr_idx - 1);
			uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);
			memmove(
				parent_page_dest,
				parent_page_src,
				(parent_page_key_count - current_page_ptr_idx + 1) * INTERNAL_PTR_SIZE + (parent_page_key_count - current_page_ptr_idx) * INTERNAL_KEY_SIZE
			);
			internal_page_set_key_count(parent_page, parent_page_key_count - 1);
			// FREE LIST: LEFT PAGE IS GC-ED
			pager_free_page(bt->pager, left_page_ptr);

			bp_unpin(left_page_fid, false);
			if (right_page_pinned) {
				bp_unpin(right_page_fid, false);
			}
		} else {
			assert(false); // shouldn't happen
		}
		// Binary search exclusive right bound
		uint32_t grandparent_ptr = page_get_parent_page_num(parent_page);
		// root collapse for 0-key parents
		if (grandparent_ptr == PAGER_SENTINEL) {
			if (internal_page_get_key_count(parent_page) == 0) {
				bt->ce->root_page_num = current_page_ptr;
				page_set_parent(current_page, PAGER_SENTINEL); // WARN: WAL: sneaky page edit here too
			}
		} else {
			// Page* grandparent_page = pager_get_page(bt->pager, grandparent_ptr);
			FrameId grandparent_page_fid = bp_pin(grandparent_ptr);
			Page* grandparent_page = bp_get_page(grandparent_page_fid);

			IdType target = internal_page_get_key(parent_page, internal_page_get_key_count(parent_page) - 1);
			uint32_t n = internal_page_get_key_count(grandparent_page);
			uint32_t l = 0, r = n;
			while (l < r) {
				uint32_t m = l + (r - l) / 2;
				IdType bs_key = internal_page_get_key(grandparent_page, m);
				if (bs_key < target) { l = m + 1; }
				else { r = m; }
			}
			uint32_t parent_page_ptr = internal_page_get_ptr(grandparent_page, l);
			bp_unpin(grandparent_page_fid, false);

			internal_page_underflow_check(
				bt,
				parent_page,
				parent_page_ptr,
				l,
				true
			);
		}

		// WAL: WRITE ENDS HERE (PARENT PAGE) ONLY AFTER RECURSIVE CALLS
		uint64_t parent_page_lsn = wal_begin_write(
			parent_page_num,
			page_get_lsn(parent_page),
			parent_page
		);
		page_set_lsn(parent_page, parent_page_lsn);
	}
	
	// WAL: WRITE ENDS HERE (CURRENT PAGE) CLOSE IF LSN IS OWNED BY THIS CALL
	uint64_t current_page_lsn;
	if (!wal_has_started) {
		current_page_lsn = wal_begin_write(
			current_page_ptr,
			page_get_lsn(current_page),
			current_page
		);
	}
	if (!wal_has_started) { page_set_lsn(current_page, current_page_lsn); }
}

bool btree_delete(BTree* bt, IdType key) {
	// Copied and modified from btree_lookup
	// Page* current_page = pager_get_page(bt->pager, bt->ce->root_page_num);
	FrameId current_page_fid = bp_pin(bt->ce->root_page_num);
	Page* current_page = bp_get_page(current_page_fid);
	uint32_t current_page_number = bt->ce->root_page_num;
	uint32_t current_page_ptr_idx;

	FrameId parent_page_fid = INVALID_FRAME;
	Page* parent_page = NULL;
	uint32_t captured_parent_page_number = PAGER_SENTINEL;

	while (page_get_node_type(current_page) == NODE_INTERNAL) {
		// Binary search routine - exclusive bounds.
		uint32_t left = 0;
		uint32_t right = internal_page_get_key_count(current_page);

		while (left < right) {
			uint32_t mid = left + ((right - left) >> 1);
			IdType curr = internal_page_get_key(current_page, mid);
			if (curr < key) { left = mid + 1; }
			else { right = mid; }
		}

		if (parent_page_fid != INVALID_FRAME) {
			bp_unpin(parent_page_fid, false);
		}

		parent_page_fid = current_page_fid;
		parent_page = current_page;
		captured_parent_page_number = current_page_number;

		current_page_number = internal_page_get_ptr(current_page, right);
		current_page_ptr_idx = right;

		// current_page = pager_get_page(bt->pager, current_page_number);
		current_page_fid = bp_pin(current_page_number);
		current_page = bp_get_page(current_page_fid);
	}
	// captured_parent_page_number = page_get_parent_page_num(current_page);
	
	// We've made it to the leaf page.
	// Binary search routine - exclusive bounds.
	uint32_t left = 0;
	uint32_t page_cell_count = leaf_page_get_cell_count(current_page);
	uint32_t right = page_cell_count;
	void* cell_ptr;
	uint32_t mid; // moved out for scope, usage below
	bool ok = 0;
	// NOTE: Stage 8 assertion - leaf deletions are pure. Fixed in Stage 9.
	// assert page_cell_count > ceil(PMCC / 2).
	// assert(page_cell_count > (PAGE_MAX_CELL_COUNT + 1) / 2);

	while (left < right) {
		mid = left + ((right - left) >> 1);
		cell_ptr = leaf_page_get_cell(current_page, mid);
		IdType curr = *(IdType*) cell_ptr;
		if (curr == key) {
			ok = 1;
			// cell_ptr now points to the cell to delete.
			break;
		}
		else if (curr < key) { left = mid + 1; }
		else { right = mid; }
	}
	if (!ok) {
		bp_unpin(current_page_fid, false);
		if (parent_page_fid != INVALID_FRAME) {
			bp_unpin(parent_page_fid, false);
		}
		return false;
	}
	// cell_ptr now points to the cell to delete.
	
	// WAL: WRITE STARTS HERE (CURRENT PAGE)
	memmove(
		cell_ptr,
		leaf_page_get_cell(current_page, mid + 1),
		(page_cell_count - mid - 1) * CELL_SIZE
	);

	// Housekeeping
	leaf_page_set_cell_count(current_page, page_cell_count - 1);
	if (page_get_parent_page_num(current_page) == PAGER_SENTINEL) {
		// WAL: WRITE ENDS HERE (CURRENT PAGE)
		uint64_t current_page_lsn = wal_begin_write(
			current_page_number,
			page_get_lsn(current_page),
			current_page
		);
		page_set_lsn(current_page, current_page_lsn);
		bp_unpin(current_page_fid, true);
		return true; // tree just has one leaf
	}

	// WAL: WRITE STARTS HERE (PARENT PAGE)
	// Update parent cell separator key if what's deleted is the "largest" row, and also that it's not the rightmost page
	if (mid == page_cell_count - 1
		&& current_page_ptr_idx < internal_page_get_key_count(parent_page)) {
		IdType new_key = *(IdType*) leaf_page_get_cell(current_page, mid - 1);
		internal_page_set_key(
			parent_page,
			current_page_ptr_idx,
			new_key
		);
	}
	
	// If underflowed:
	uint32_t minimum_leaf_page_cell_count = (PAGE_MAX_CELL_COUNT + 1) / 2; // ceil(PMCC / 2)
	if (page_cell_count - 1 < minimum_leaf_page_cell_count) {
		// if I can borrow from right:
		
		// Previously `pager_get_page` is EMBEDDED in the AND predicate:
		// if ([pred below] && lpgcc( pager_get_page(...) )) <== short circuiting will mess up pinning logic
		bool has_right_sib = current_page_ptr_idx < internal_page_get_key_count(parent_page);
		uint32_t right_sib_cell_count = 0;
		if (has_right_sib) {
			// Page* tmp_page = pager_get_page(bt->pager, internal_page_get_ptr(parent_page, current_page_ptr_idx + 1));
			FrameId tmp_page_fid = bp_pin(internal_page_get_ptr(parent_page, current_page_ptr_idx + 1));
			Page* tmp_page = bp_get_page(tmp_page_fid);

			right_sib_cell_count = leaf_page_get_cell_count(tmp_page);
			bp_unpin(tmp_page_fid, false); // just a read
		}

		bool has_left_sib = current_page_ptr_idx > 0;
		uint32_t left_sib_cell_count = 0;
		if (has_left_sib) {
			// Page* tmp_page = pager_get_page(bt->pager, internal_page_get_ptr(parent_page, current_page_ptr_idx - 1));
			FrameId tmp_page_fid = bp_pin(internal_page_get_ptr(parent_page, current_page_ptr_idx - 1));
			Page* tmp_page = bp_get_page(tmp_page_fid);

			left_sib_cell_count = leaf_page_get_cell_count(tmp_page);
			bp_unpin(tmp_page_fid, false); // just a read
		}

		if (has_right_sib && right_sib_cell_count > minimum_leaf_page_cell_count) {
			// (borrow from right)
			// right_page = current_page's next page
			uint32_t right_page_num = internal_page_get_ptr(parent_page, current_page_ptr_idx + 1);

			// Page* right_page = pager_get_page(bt->pager, right_page_num);
			FrameId right_page_fid = bp_pin(right_page_num);
			Page* right_page = bp_get_page(right_page_fid);

			// borrowed_row = right_page's first row
			void* borrowed_row = (void*) leaf_page_get_cell(
				right_page,
				0
			);
			IdType borrowed_row_key = *(IdType*) borrowed_row;
			// copy borrowed_row to current_page's last row
			// "there are 3 cells" -> go and point to cells[3] as if "it's there" because we're inserting there
			void* current_page_overlast_cell_pos = leaf_page_get_cell(current_page, page_cell_count - 1);
			memcpy(
				current_page_overlast_cell_pos,
				borrowed_row,
				CELL_SIZE
			);
			// current_page.num cells += 1
			leaf_page_set_cell_count(current_page, page_cell_count);

			// WAL: WRITE STARTS HERE (RIGHT PAGE)
			// shift right_page's second to last row to the left by a cell-size
			uint32_t right_page_cell_count = leaf_page_get_cell_count(right_page);
			memmove(
				leaf_page_get_cell(right_page, 0),
				leaf_page_get_cell(right_page, 1),
				CELL_SIZE * (right_page_cell_count - 1)
			);
			// right_page.num cells -= 1
			leaf_page_set_cell_count(right_page, right_page_cell_count - 1);

			// WAL: WRITE ENDS HERE (RIGHT PAGE)
			uint64_t right_page_lsn = wal_begin_write(
				right_page_num,
				page_get_lsn(right_page),
				right_page
			);
			page_set_lsn(right_page, right_page_lsn);
			
			// the i-th ptr on the parent page points to current_page
			// parent_page.key[i] = borrowed_row.key
			internal_page_set_key(
				parent_page,
				current_page_ptr_idx,
				borrowed_row_key
			);

			bp_unpin(right_page_fid, true);
			// Fallthrough: current_page_fid and parent_page_fid still holding.

		// else if I can borrow from left:
		} else if (has_left_sib && left_sib_cell_count > minimum_leaf_page_cell_count) {
			// (borrow from left)
			// left_page = current_page's previous page
			uint32_t left_page_num = internal_page_get_ptr(parent_page, current_page_ptr_idx - 1);

			// Page* left_page = pager_get_page(bt->pager, left_page_num);
			FrameId left_page_fid = bp_pin(left_page_num);
			Page* left_page = bp_get_page(left_page_fid);

			// Stage 9: Assert left has enough for borrowing. Fixed at stage 10
			assert(leaf_page_get_cell_count(left_page) > (PAGE_MAX_CELL_COUNT + 1) / 2);

			// borrowed_row = left_page's last row
			void* borrowed_row = (void*) leaf_page_get_cell(
				left_page,
				leaf_page_get_cell_count(left_page) - 1
			);
			// second_last_row = left_page's second last row
			void* second_last_row = (void*) leaf_page_get_cell(
				left_page,
				leaf_page_get_cell_count(left_page) - 2
			);
			// shift current_page's all rows to the right by a cell-size
			void* current_page_first_cell_pos = leaf_page_get_cell(current_page, 0);
			memmove(
				leaf_page_get_cell(current_page, 1),
				current_page_first_cell_pos,
				CELL_SIZE * (page_cell_count - 1)
			);
			// copy borrowed_row to current_page's "first" row
			memcpy(
				current_page_first_cell_pos,
				borrowed_row,
				CELL_SIZE
			);
			// current_page.num cells += 1
			leaf_page_set_cell_count(current_page, page_cell_count);

			// WAL: WRITE STARTS HERE (LEFT PAGE)
			// left_page.num cells -= 1
			leaf_page_set_cell_count(
				left_page,
				leaf_page_get_cell_count(left_page) - 1
			);

			// WAL: WRITE ENDS HERE (LEFT PAGE)
			uint64_t left_page_lsn = wal_begin_write(
				left_page_num,
				page_get_lsn(left_page),
				left_page
			);
			page_set_lsn(left_page, left_page_lsn);

			// the i-th ptr on the parent page points to current_page (so i-1 -th ptr points to left_page)
			// parent_page.key[i-1] = second_last_row.key
			internal_page_set_key(parent_page, current_page_ptr_idx - 1, *(IdType*) second_last_row);

			bp_unpin(left_page_fid, true);
			// Fallthrough: current_page_fid and parent_page_fid still holding.

		// all branches below: both neighbours have exactly min cells, or doesn't exist
		// else if I can merge with right:
		} else if (has_right_sib) {
			// (merge with right)
			uint32_t right_page_page_number = internal_page_get_ptr(parent_page, current_page_ptr_idx + 1);

			// Page* right_page = pager_get_page(bt->pager, right_page_page_number);
			FrameId right_page_fid = bp_pin(right_page_page_number);
			Page* right_page = bp_get_page(right_page_fid);

			// (uint32_t current_page_cell_count = right_page.get_cell_count()). This is equal to page_cell_count - 1
			// void* insertion_point = current_page.get_cell(cp_last_cell's idx + 1) -> idx at current_page_cell_count.
			void* insertion_point = leaf_page_get_cell(current_page, page_cell_count - 1);
			// (uint32_t right_page_cell_count = right_page.get_cell_count())
			uint32_t right_page_cell_count = leaf_page_get_cell_count(right_page);
			// memmove(insertion_point, right_page.get_cell(0), CELL_SIZE * RPCC)
			memmove(
				insertion_point,
				leaf_page_get_cell(right_page, 0),
				CELL_SIZE * right_page_cell_count
			);
			// current_page.set_cell_count = CPCC + RPCC
			leaf_page_set_cell_count(current_page, page_cell_count - 1 + right_page_cell_count);
			// current_page.next_page_num = right_page.next_page_num
			uint32_t next_page_of_right_page_number = leaf_page_get_next_page_num(right_page);
			leaf_page_set_next_page_num(
				current_page,
				next_page_of_right_page_number
			);
			if (next_page_of_right_page_number != PAGER_SENTINEL) {
				// next_page_of_right_page.prev_page_num = current_page_num

				// Page* next_page_of_right_page = pager_get_page(bt->pager, next_page_of_right_page_number);
				FrameId next_page_of_right_page_fid = bp_pin(next_page_of_right_page_number);
				Page* next_page_of_right_page = bp_get_page(next_page_of_right_page_fid);

				// WAL: WRITE STARTS HERE (NEXT PAGE OF RIGHT PAGE)
				leaf_page_set_previous_page_num(
					next_page_of_right_page,
					current_page_number
				);
				// WAL: WRITE ENDS HERE (NEXT PAGE OF RIGHT PAGE)
				uint64_t next_page_of_right_page_lsn = wal_begin_write(
					next_page_of_right_page_number,
					page_get_lsn(next_page_of_right_page),
					next_page_of_right_page
				);
				page_set_lsn(next_page_of_right_page, next_page_of_right_page_lsn);
				bp_unpin(next_page_of_right_page_fid, true);
			}

			// (deal with parent now)
			// (parent_page.get_key_count()) PPKC
			uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);
			if (current_page_ptr_idx < parent_page_key_count - 1) {
				// (need to move forward all that's behind, IF ANY) if current_page_ptr_idx < PPKC - 1 ('=' case: skip):
				// 	void* dest_point = parent_page.get_key_star(current_page_ptr_idx)
				// 	void* src_point = parent_page.get_key_star(current_page_ptr_idx + 1)
				// 	size:
				// 	n = parent page key count, i = current page ptr idx
				// 	n+1 ptrs, n keys, and currently i ptrs are before cp_ptr, i keys are before cp_ptr
				// 	hence n+1-i-1 = n-i ptrs ahead of cp_ptr to be moved, n-i-1 keys ahead of cp_ptr to be moved
				// 	hence size = (n-i) * ptr size + (n-i-1) * key size
				// 	memmove(dest_point, src_point, (n-i) * ptr size + (n-i-1) * key size)
				memmove(
					internal_page_get_key_star(parent_page, current_page_ptr_idx),
					internal_page_get_key_star(parent_page, current_page_ptr_idx + 1),
					(parent_page_key_count - current_page_ptr_idx) * INTERNAL_PTR_SIZE + (parent_page_key_count - current_page_ptr_idx - 1) * INTERNAL_KEY_SIZE
				);
			}
			// parent_page.set_key_count(PPKC - 1)
			internal_page_set_key_count(parent_page, parent_page_key_count - 1);

			// if parent page key count == 0:
			if (internal_page_get_key_count(parent_page) == 0) {
				// current_page.parent = PAGER_SENTINEL
				page_set_parent(current_page, PAGER_SENTINEL);
				// bt.root_page_num = current_page_number
				bt->ce->root_page_num = current_page_number;

				// WAL: WRITE ENDS HERE (CURRENT, PARENT PAGE)
				uint64_t current_page_lsn = wal_begin_write(
					current_page_number,
					page_get_lsn(current_page),
					current_page
				);
				uint64_t parent_page_lsn = wal_begin_write(
					captured_parent_page_number,
					page_get_lsn(parent_page),
					parent_page
				);
				page_set_lsn(current_page, current_page_lsn);
				page_set_lsn(parent_page, parent_page_lsn);

				bp_unpin(current_page_fid, true);
				bp_unpin(right_page_fid, false);
				bp_unpin(parent_page_fid, true);

				// FREE LIST: 0-KEY PARENT PAGE IS GC-ED
				pager_free_page(bt->pager, captured_parent_page_number);
				// FREE LIST: RIGHT PAGE IS GC-ED
				pager_free_page(bt->pager, right_page_page_number);
				return true;
			}

			bp_unpin(right_page_fid, false);

			// FREE LIST: RIGHT PAGE IS GC-ED
			pager_free_page(bt->pager, right_page_page_number);

			// Fallthrough: current_page_fid and parent_page_fid still holding.

		// else if I can merge with left:
		} else if (has_left_sib) {
			// (merge with left)
			uint32_t left_page_page_number = internal_page_get_ptr(parent_page, current_page_ptr_idx - 1);

			// Page* left_page = pager_get_page(bt->pager, left_page_page_number);
			FrameId left_page_fid = bp_pin(left_page_page_number);
			Page* left_page = bp_get_page(left_page_fid);

			// (uint32_t left_page_cell_count = left_page.get_cell_count())
			uint32_t left_page_cell_count = leaf_page_get_cell_count(left_page);
			// (uint32_t current_page_cell_count = current_page.get_cell_count()). This is equal to page_cell_count - 1
			// memmove(current_page.get_cell(LPCC), current_page.get_cell(0), CPCC * CELL_SIZE)
			memmove(
				leaf_page_get_cell(current_page, left_page_cell_count),
				leaf_page_get_cell(current_page, 0),
				(page_cell_count - 1) * CELL_SIZE
			);
			// memcpy(current_page.get_cell(0), left_page.get_cell(0), LPCC * CELL_SIZE)
			memcpy(
				leaf_page_get_cell(current_page, 0),
				leaf_page_get_cell(left_page, 0),
				left_page_cell_count * CELL_SIZE
			);
			// current_page.set_cell_count = CPCC + LPCC
			leaf_page_set_cell_count(current_page, page_cell_count - 1 + left_page_cell_count);

			// page_before_left_page.next_page_num = current_page

			uint32_t page_before_left_page_num = leaf_page_get_previous_page_num(left_page);
			if (page_before_left_page_num != PAGER_SENTINEL) {
				// page_before_left_page.next_page_num = current_page_num

				// Page* page_before_left_page = pager_get_page(bt->pager, page_before_left_page_num);
				FrameId page_before_left_page_fid = bp_pin(page_before_left_page_num);
				Page* page_before_left_page = bp_get_page(page_before_left_page_fid);

				// WAL: WRITE STARTS HERE (PAGE BEFORE LEFT PAGE)
				leaf_page_set_next_page_num(
					page_before_left_page,
					current_page_number
				);
				// WAL: WRITE ENDS HERE (PAGE BEFORE LEFT PAGE)
				uint64_t page_before_left_page_lsn = wal_begin_write(
					page_before_left_page_num,
					page_get_lsn(page_before_left_page),
					page_before_left_page
				);
				page_set_lsn(page_before_left_page, page_before_left_page_lsn);

				bp_unpin(page_before_left_page_fid, true);
			}

			// current_page.prev_page_num = page_before_left_page_num
			leaf_page_set_previous_page_num(current_page, page_before_left_page_num);

			// (deal with parent now)
			// (parent_page.get_key_count()) PPKC
			uint32_t parent_page_key_count = internal_page_get_key_count(parent_page);
			// memmove(dest_point, src_point, (n-i+1) * ptr size + (n-i) * key size)
			// size derivation:
			// n = parent page key count, i = current page ptr idx
			// n+1 ptrs, n keys, and currently i ptrs are before cp_ptr, i keys are before cp_ptr
			// hence n+1-i ptrs ahead AND INCLUDING cp_ptr to be moved, n-i keys ahead of cp_ptr to be moved
			// hence size = (n-i+1) * ptr size + (n-i) * key size
			memmove(
				internal_page_get_ptr_star(parent_page, current_page_ptr_idx - 1),
				internal_page_get_ptr_star(parent_page, current_page_ptr_idx),
				(parent_page_key_count - current_page_ptr_idx + 1) * INTERNAL_PTR_SIZE + (parent_page_key_count - current_page_ptr_idx) * INTERNAL_KEY_SIZE
			);
			// parent_page.set_key_count(PPKC - 1)
			internal_page_set_key_count(parent_page, parent_page_key_count - 1);

			// if parent page key count == 0:
			if (internal_page_get_key_count(parent_page) == 0) {
				// current_page.parent = PAGER_SENTINEL
				page_set_parent(current_page, PAGER_SENTINEL);
				// bt.root_page_num = current_page_number
				bt->ce->root_page_num = current_page_number;

				// WAL: WRITE ENDS HERE (CURRENT, PARENT PAGE)
				uint64_t current_page_lsn = wal_begin_write(
					current_page_number,
					page_get_lsn(current_page),
					current_page
				);
				uint64_t parent_page_lsn = wal_begin_write(
					captured_parent_page_number,
					page_get_lsn(parent_page),
					parent_page
				);
				page_set_lsn(current_page, current_page_lsn);
				page_set_lsn(parent_page, parent_page_lsn);

				bp_unpin(current_page_fid, true);
				bp_unpin(left_page_fid, false);
				bp_unpin(parent_page_fid, true);

				// FREE LIST: 0-KEY PARENT PAGE IS GC-ED
				pager_free_page(bt->pager, captured_parent_page_number);
				// FREE LIST: LEFT PAGE IS GC-ED
				pager_free_page(bt->pager, left_page_page_number);
				return true;
			}
			bp_unpin(left_page_fid, false);

			// FREE LIST: LEFT PAGE IS GC-ED
			pager_free_page(bt->pager, left_page_page_number);
		} else {
			// couldn't happen
			assert(false); // impossible: node has a parent yet no siblings
		}
	}

	// Binary search exclusive right bound
	uint32_t grandparent_ptr = page_get_parent_page_num(parent_page);
	// root collapse for 0-key parents
	if (grandparent_ptr == PAGER_SENTINEL) {
		// if (internal_page_get_key_count(parent_page) == 0) {
		// 	bt->root_page_num = current_page_number;
		// 	page_set_parent(current_page, PAGER_SENTINEL);
		// }

		// WAL: WRITE ENDS HERE (CURRENT, PARENT PAGE)
		uint64_t current_page_lsn = wal_begin_write(
			current_page_number,
			page_get_lsn(current_page),
			current_page
		);
		uint64_t parent_page_lsn = wal_begin_write(
			captured_parent_page_number,
			page_get_lsn(parent_page),
			parent_page
		);

		bp_unpin(current_page_fid, true);
		bp_unpin(parent_page_fid, true);

		page_set_lsn(current_page, current_page_lsn);
		page_set_lsn(parent_page, parent_page_lsn);
		return true;
	}

	// WAL: WRITE ENDS HERE (CURRENT PAGE)
	uint64_t current_page_lsn = wal_begin_write(
		current_page_number,
		page_get_lsn(current_page),
		current_page
	);
	page_set_lsn(current_page, current_page_lsn);

	bp_unpin(current_page_fid, true);

	// Page* grandparent_page = pager_get_page(bt->pager, grandparent_ptr);
	FrameId grandparent_page_fid = bp_pin(grandparent_ptr);
	Page* grandparent_page = bp_get_page(grandparent_page_fid);

	IdType target = internal_page_get_key(parent_page, internal_page_get_key_count(parent_page) - 1);
	uint32_t n = internal_page_get_key_count(grandparent_page);
	uint32_t l = 0, r = n;
	while (l < r) {
		uint32_t m = l + (r - l) / 2;
		IdType bs_key = internal_page_get_key(grandparent_page, m);
		if (bs_key < target) { l = m + 1; }
		else { r = m; }
	}

	uint32_t sibling_page_ptr = internal_page_get_ptr(grandparent_page, l);
	bp_unpin(grandparent_page_fid, false);

	internal_page_underflow_check(bt, parent_page, sibling_page_ptr, l, true);

	// WAL: WRITE ENDS HERE (PARENT PAGE)
	uint64_t parent_page_lsn = wal_begin_write(
		captured_parent_page_number,
		page_get_lsn(parent_page),
		parent_page
	);
	page_set_lsn(parent_page, parent_page_lsn);

	bp_unpin(parent_page_fid, true);
	return true;
}

// Underflowed - borrow from sibling (right first then left)
// parent: [ ... | ...
// 				| left_leaf_sib_ptr
// 				| left_leaf_last_row_key
// 				| underflowed_leaf_ptr
// 				| underflowed_leaf_last_row_key
// 				| right_leaf_sib_ptr | ...]
// underflowed leaf cell: [ ... | first row | ... | last_row ]
// left leaf sibl. cell: [ ... | ... | second last row | last row ]
// right leaf sibl. cell: [ ... | first row | second row | ... ]
//
// turns into:
//
// parent: [ ... | ...
// 				| left_leaf_sib_ptr
// 				| left_leaf_last_row_key
// 				| underflowed_leaf_ptr
// 				| borrowed_first_row_key (!!)
// 				| right_leaf_sib_ptr | ...]
// underflowed leaf cell: [ ... | ... | last_row | first row ] (!!)
// left leaf sibl. cell: [ ... | ... | second last row | last row ]
// right leaf sibl. cell: [ ... | second row | ... ] (!!)
//
// OR, if borrowed from the left:
//
// parent: [ ... | ...
// 				| left_leaf_sib_ptr
// 				| borrowed_last_row_key (!!)
// 				| underflowed_leaf_ptr
// 				| underflowed_leaf_last_row_key
// 				| right_leaf_sib_ptr | ...]
// underflowed leaf cell: [ ... | last row | first row | ... ] (!!)
// left leaf sibl. cell: [ ... | ... | second last row ] (!!)
// right leaf sibl. cell: [ ... | first row | second row | ... ]



// Delete merge logic:
// Merge with right:
//
//   parent_page
//                         | <----- deleted ---------> |
// [ header | ... | cp_ptr | cp_last_cell_key | rp_ptr | rp_last_cell_key | ... ]
// 				/								\
// 			   /								 \
// [ header | ... | cp_last_cell ]  [ header | rp_first_cell | ... | rp_last_cell ]
//   current_page                      right_page
//
// turns into:
//
//   parent_page
// [ header | ... | cp_ptr | rp_last_cell_key | ... ]
// 					/
// 				   /
// [ headers | ... | cp_last_cell | rp_first_cell | ... | rp_last_cell ]
//   merged_page (from current_page)
//
// Steps:
// - void* insertion_point = current_page.get_cell(cp_last_cell's idx + 1)
// - (uint32_t current_page_cell_count = current_page.get_cell_count()) CPCC
// 	- this is equal to page_cell_count - 1
// - (uint32_t right_page_cell_count = right_page.get_cell_count()) RPCC
// - memmove(insertion_point, right_page.get_cell(0), CELL_SIZE * RPCC)
// - current_page.set_cell_count = CPCC + RPCC
// - current_page.next_page_num = right_page.next_page_num
// (deal with parent now)
// - (parent_page.get_key_count()) PPKC
// - (need to move forward all that's behind, IF ANY) if current_page_ptr_idx < PPKC - 1 ('=' case: skip):
// 	- void* dest_point = parent_page.get_key_star(current_page_ptr_idx)
// 	- void* src_point = parent_page.get_key_star(current_page_ptr_idx + 1)
// 	- size:
// 		- n = parent page key count, i = current page ptr idx
// 		- n+1 ptrs, n keys, and currently i ptrs are before cp_ptr, i keys are before cp_ptr
// 		- hence n+1-i-1 = n-i ptrs ahead of cp_ptr to be moved, n-i-1 keys ahead of cp_ptr to be moved
// 		- hence size = (n-i) * ptr size + (n-i-1) * key size
// 	- memmove(dest_point, src_point, (n-i) * ptr size + (n-i-1) * key size)
// - parent_page.set_key_count(PPKC - 1)
//
//
// Merge with left:
//
//   parent_page
//                | <----- deleted ---------> |
// [ header | ... | lp_ptr | lp_last_cell_key | cp_ptr | ... ]
// 				/								\
// 			   /								 \
// [ header | ... | lp_last_cell ]  [ header | cp_first_cell | ...]
//   left_page                        current_page
//
// turns into:
//
//   parent_page
// [ header | ... | cp_ptr | ... ]
// 					/
// 				   /
// [ headers | ... | lp_last_cell | cp_first_cell | ... ]
//   merged_page (from current_page)
//
// Steps:
// - (move existing to the right to make space for incoming from left)
// - (uint32_t left_page_cell_count = left_page.get_cell_count()) LPCC
// - (uint32_t current_page_cell_count = current_page.get_cell_count()) CPCC
// 	- this is equal to page_cell_count - 1
// - memmove(current_page.get_cell(LPCC), current_page.get_cell(0), CPCC * CELL_SIZE)
// - memcpy(current_page.get_cell(0), left_page.get_cell(0), LPCC * CELL_SIZE)
// - current_page.set_cell_count = CPCC + LPCC
// - page_before_left_page.next_page_num = current_page
// (deal with parent now)
// - (parent_page.get_key_count()) PPKC
// - void* dest_point = parent_page.get_ptr_star(current_page_ptr_idx - 1)
// - void* src_point = parent_page.get_ptr_star(current_page_ptr_idx)
// - size:
// 	- n = parent page key count, i = current page ptr idx
// 	- n+1 ptrs, n keys, and currently i ptrs are before cp_ptr, i keys are before cp_ptr
// 	- hence n+1-i ptrs ahead AND INCLUDING cp_ptr to be moved, n-i keys ahead of cp_ptr to be moved
// 	- hence size = (n-i+1) * ptr size + (n-i) * key size
// - memmove(dest_point, src_point, (n-i+1) * ptr size + (n-i) * key size)
// - parent_page.set_key_count(PPKC - 1)
//
//
// BOTH CASES:
// (After the merge I should check if the parent page has no keys, 1 pointer. If that's true I'll abandon that page, set current page's parent pointer to the sentinel, and point the BTree's root page to that page.)
// if parent page key count == 0:
// - current_page.parent = PAGER_SENTINEL
// - bt.root_page_num = current_page_number

uint32_t _testuse_btree_scan_count(BTree *bt) {
    uint32_t count = 0;
    uint32_t page_num = btree_get_root_page_num(bt);
    // walk to leftmost leaf
    while (true) {
        // Page *page = pager_get_page(bt->pager, page_num);
		FrameId page_fid = bp_pin(page_num);
		Page* page = bp_get_page(page_fid);

        if (page_get_node_type(page) == NODE_LEAF) {
			bp_unpin(page_fid, false);
			break;
		}
        page_num = internal_page_get_ptr(page, 0);
		bp_unpin(page_fid, false);
    }
    while (true) {
        // Page *page = pager_get_page(bt->pager, page_num);
		FrameId page_fid = bp_pin(page_num);
		Page* page = bp_get_page(page_fid);

        count += leaf_page_get_cell_count(page);
        uint32_t next = leaf_page_get_next_page_num(page);
		bp_unpin(page_fid, false);
        if (next == PAGER_SENTINEL) {
			break;
		}
        page_num = next;
    }
    return count;
}

