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
// 4096 - (1+4+8 + 4+4) / 291 = 14 R 1
#define PAGE_MAX_KEY_COUNT 508
// 4096 - (1+4+8 + 4) / 4 = 2x+1 => 2x+1 = 1019 R 3 => x = 509
#define PAGER_SENTINEL UINT32_MAX
// sentinel reused in two different contexts: no parent, no next page
#define CATALOG_ENTRY_SIZE 68
// 4 + 64 = 68
#define CATALOG_PAGE_MAX_ENTRY_COUNT 59
// 4096 - (1+4+8 + 8+4+4+1) / 68 = 59 R 54
#define TABLE_NOT_FOUND_SENTINEL UINT32_MAX

typedef struct Pager Pager;
typedef struct BTree BTree;
typedef uint8_t Page;

typedef struct {
	uint32_t id;
	char username[32];
	char email[255];
} Row;

typedef struct __attribute__((packed)) {
	char name[64];
	uint32_t root_page_num;
} CatalogEntry;

typedef enum {
	NODE_INTERNAL = 0,
	NODE_LEAF = 1
} NodeType;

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
uint32_t internal_page_get_key(Page* page, uint32_t i);
void internal_page_set_key(Page* page, uint32_t i, uint32_t new_key);


void btree_init(Pager* pgr);
BTree* btree_open(Pager* pgr, const char* name);
uint8_t btree_height(BTree* btr);
void btree_close(BTree* btr);

Pager* btree_get_pager(BTree* btr);
uint32_t btree_get_root_page_num(BTree* btr);
void btree_set_root_page_num(BTree* btr, uint32_t new_root_page_num);


void serialize_row(Row* src, void* dest);
void deserialize_row(void* src, Row* dest);


void btree_insert(BTree* btr, Row* row);
uint32_t btree_scan(BTree *btr, Row *out, uint32_t max_rows); // fills out[], returns number of rows written
// uint32_t btree_find(BTree* btr, uint32_t key);
bool btree_lookup(BTree *bt, uint32_t key, Row *out);


void leaf_split_and_insert(BTree* btr, Page* page, uint32_t page_number, Row* row);

bool btree_delete(BTree* btr, uint32_t key);

uint64_t catalog_page_get_password(Page* page);
void catalog_page_set_password(Page* page, uint64_t password);
uint32_t catalog_page_get_free_list_head(Page* page);
void catalog_page_set_free_list_head(Page* page, uint32_t head);

uint32_t catalog_page_get_num_entries(Page* page);
void catalog_page_set_num_entries(Page* page, uint32_t num_entries);
CatalogEntry catalog_page_get_entry(Page* page, size_t entry_index);
void catalog_page_set_entry(Page* page, CatalogEntry entry, size_t entry_index);

void catalog_page_create_table(Pager* pager, const char* name);
void catalog_page_drop_table(Pager* pager, const char* name);

uint32_t _testuse_btree_scan_count(BTree *bt);

#endif
