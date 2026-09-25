#ifndef BTREE_H
#define BTREE_H
// #define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <unistd.h>
#include <fcntl.h>

#define PAGE_SIZE 4096
#define TABLE_MAX_PAGES 2048

#define CELL_SIZE 291
#define PAGE_MAX_CELL_COUNT 12
// 4096 - (1+4+8 + 4+4+4) / 291 = 13 R 288 but 13 is odd and it broke logic, so 12.
#define PAGE_MAX_KEY_COUNT 338
// Before: 4096 - (1+4+8 + 4) / 4 = 2x+1 => 2x+1 = 1019 R 3 => x = 509
// Now: ptr (page number) = 4 bytes, key (INTEGER) = 8 bytes
// 4096 - (1+4+8 + 4) = 8x + 4(x+1) = 12x + 4 => 4075 = 12x => 4075 / 12 = 339 R 7. Pick 338 for even number.
#define PAGER_SENTINEL UINT32_MAX
// sentinel reused in two different contexts: no parent, no next page
#define CATALOG_ENTRY_SIZE 646
// 64 + 2 + (32 + 1 + 2 + 1) * 16 + 4 = 646
#define CATALOG_PAGE_MAX_ENTRY_COUNT 6
// 4096 - (1+4+8 + 8+4+4+1) / 646 = 6 R 220
#define TABLE_NOT_FOUND_SENTINEL UINT32_MAX
#define MAX_COLS 16 // just any other sane value

typedef struct Pager Pager;
typedef struct BTree BTree;
typedef uint8_t Page;
typedef int64_t IdType;

// typedef struct __attribute__((packed)) {
// 	uint32_t id;
// 	char username[32];
// 	char email[255];
// } Row;

typedef enum {
	NODE_INTERNAL = 0,
	NODE_LEAF = 1
} NodeType;


typedef enum { COL_INTEGER, COL_REAL, COL_BOOLEAN, COL_VARCHAR } ColumnType;

typedef struct __attribute__((packed)) {
	char name[32];
	ColumnType type;
	uint16_t max_length;
	uint8_t flags;
} ColumnDefinition;

typedef struct __attribute__((packed)) {
	char name[64];
	uint16_t column_count;
	ColumnDefinition columns[MAX_COLS];
} TableDefinition;

typedef struct {
	TableDefinition td; // td lives on the page, here
	uint32_t root_page_num;
} CatalogEntry;

typedef struct {
	union {
		int64_t as_integer;
		double as_real;
		char as_string[CELL_SIZE]; // for convenience, avoids lifetime issues...
		uint8_t as_boolean;
	};
	bool is_null;
} Value;

size_t column_byte_size(ColumnDefinition*);
size_t table_row_size(TableDefinition*);


Pager* pager_open(const char* filename);
Page* pager_get_page(Pager* pgr, uint32_t page_num);
void pager_alloc_page(Pager* pgr, uint32_t* new_page_num);
void pager_close(Pager* pgr);


NodeType page_get_node_type(Page* page);
void page_set_node_type(Page* page, NodeType type);
uint32_t page_get_parent(Page* page);
void page_set_parent(Page* page, uint32_t parent_page_number);
uint64_t page_get_lsn(Page* page);
void page_set_lsn(Page* page, uint64_t lsn);


uint32_t leaf_page_get_cell_count(Page* page);
void leaf_page_set_cell_count(Page* page, uint32_t n);
void* leaf_page_get_cell(Page* page, uint32_t n);
uint32_t leaf_page_get_next_page_num(Page* page);
void leaf_page_set_next_page_num(Page* page, uint32_t next_page_num);
uint32_t leaf_page_get_previous_page_num(Page* page);
void leaf_page_set_previous_page_num(Page* page, uint32_t previous_page_num);

uint32_t internal_page_get_key_count(Page* page);
void internal_page_set_key_count(Page* page, uint32_t n);
uint32_t internal_page_get_ptr(Page* page, uint32_t i);
void internal_page_set_ptr(Page* page, uint32_t i, uint32_t new_ptr);
IdType internal_page_get_key(Page* page, IdType i);
void internal_page_set_key(Page* page, uint32_t i, IdType new_key);


void btree_init(Pager* pgr);
uint8_t btree_height(BTree* btr);

Pager* btree_get_pager(BTree* btr);
uint32_t btree_get_root_page_num(BTree* btr);
void btree_set_root_page_num(BTree* btr, uint32_t new_root_page_num);
TableDefinition* btree_get_table_definition(BTree* btr);


void serialize_row(TableDefinition* td, Value* values, uint8_t dest[CELL_SIZE]);
void deserialize_row(TableDefinition* td, Value values[MAX_COLS], uint8_t* src);

void btree_insert(BTree* btr, void* row);

uint32_t btree_scan(BTree* btr, void* out, uint32_t max_rows); // fills out[], returns number of rows written
bool btree_lookup(BTree *bt, IdType key, void* out);


void leaf_split_and_insert(BTree* btr, Page* page, uint32_t page_number, void* row);

bool btree_delete(BTree* btr, IdType key);

uint64_t catalog_page_get_password(Page* page);
void catalog_page_set_password(Page* page, uint64_t password);
uint32_t catalog_page_get_free_list_head(Page* page);
void catalog_page_set_free_list_head(Page* page, uint32_t head);

uint8_t catalog_page_get_num_entries(Page* page);
void catalog_page_set_num_entries(Page* page, uint32_t num_entries);
CatalogEntry* catalog_page_get_entry_star(Page* catalog_page, size_t entry_index);
void catalog_page_set_entry(Page* catalog_page, CatalogEntry* ce, size_t entry_index);

BTree* table_create(Pager* pager, const TableDefinition* const td);
void table_drop(BTree* btree);
BTree* table_open(Pager* pager, const TableDefinition* const td);
void table_close(BTree* btree);

uint32_t _testuse_btree_scan_count(BTree *bt);

#endif
