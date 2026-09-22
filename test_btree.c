/*
 * test_btree.c — B-tree test harness
 * Compile & run: make test
 * Each TEST() is independent. Add new tests as stages progress.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "btree.h"

/* ── test infrastructure ─────────────────────────────────────── */

static int tests_run    = 0;
static int tests_passed = 0;

#define RUN(name)  do { \
    tests_run++; \
    printf("  %-50s", #name); \
    name(#name ".db"); \
    tests_passed++; \
    printf("PASS\n"); \
} while (0)

#define TEST(name) static void name(const char* _dbfile)
#define MAIN_TABLE_NAME "mainMAINmainMAINmainMAINmainMAINmainMAINmainMAINmainMAINmainMAIN"

static void insert_n_rows(BTree *bt, uint32_t n) {
	for (uint32_t i = 1; i <= n; i++) {
		Row r;
		r.id = i;
		snprintf(r.username, sizeof(r.username), "user%u", i);
		snprintf(r.email,    sizeof(r.email),    "user%u@example.com", i);
		btree_insert(bt, &r);
	}
}

static uint32_t leaf_depth(Pager *p, uint32_t page_num, uint32_t current_depth) {
    // fprintf(stderr, "leaf_depth page=%u depth=%u\n", page_num, current_depth);
	assert(current_depth <= 10);
    Page *pg = pager_get_page(p, page_num);
    if (page_get_node_type(pg) == NODE_LEAF) return current_depth;
    uint32_t n = internal_page_get_key_count(pg);
    uint32_t expected = leaf_depth(p, internal_page_get_ptr(pg, 0), current_depth + 1);
    for (uint32_t i = 1; i <= n; i++) {
        uint32_t d = leaf_depth(p, internal_page_get_ptr(pg, i), current_depth + 1);
        assert(d == expected);
    }
    return expected;
}

/* ── Stage 0: scaffolding ────────────────────────────────────── */

TEST(test_pager_alloc) {
	Pager *p = pager_open(_dbfile);
	assert(p != NULL);

	uint32_t new_page_num;
	pager_alloc_page(p, &new_page_num);
	assert(new_page_num == 1); // this should be 1 after the catalog page addition
	void *page = pager_get_page(p, 1); // same here. changed 0 -> 1 for both lines!
	assert(page != NULL);

	pager_close(p);
}

TEST(test_tree_init) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);
	assert(bt != NULL);
	assert(btree_height(bt) == 1);   /* just a root leaf */
	btree_close(bt);
	pager_close(p);
}

/* ── Stage 1: leaf insert & scan (uncomment when ready) ──────── */


TEST(test_leaf_insert_scan) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);

	Row rows[3] = {
		{1, "alice",   "alice@example.com"},
		{2, "bob",     "bob@example.com"},
		{3, "charlie", "charlie@example.com"},
	};
	for (int i = 0; i < 3; i++) btree_insert(bt, &rows[i]);

	Row out[3];
	uint32_t n = btree_scan(bt, out, 3);
	assert(n == 3);
	assert(out[0].id == rows[0].id);
	btree_close(bt);
	pager_close(p);
}

/* ── Stage 2: binary search on leaf (uncomment when ready) ──── */


TEST(test_find_existing_key) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);

    Row rows[3] = {
        {10, "alice",   "alice@example.com"},
        {20, "bob",     "bob@example.com"},
        {30, "charlie", "charlie@example.com"},
    };
    for (int i = 0; i < 3; i++) btree_insert(bt, &rows[i]);

    Row out;
    assert(btree_lookup(bt, 10, &out)); assert(out.id == 10);
    assert(btree_lookup(bt, 20, &out)); assert(out.id == 20);
    assert(btree_lookup(bt, 30, &out)); assert(out.id == 30);

    btree_close(bt);
    pager_close(p);
}

TEST(test_find_missing_key) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);

    Row rows[3] = {
        {10, "alice",   "alice@example.com"},
        {20, "bob",     "bob@example.com"},
        {30, "charlie", "charlie@example.com"},
    };
    for (int i = 0; i < 3; i++) btree_insert(bt, &rows[i]);

    Row out;
    assert(!btree_lookup(bt,  5, &out));
    assert(!btree_lookup(bt, 15, &out));
    assert(!btree_lookup(bt, 99, &out));

    btree_close(bt);
    pager_close(p);
}


/* ── Stage 3: leaf split (uncomment when ready) ─────────────── */


TEST(test_split_creates_internal_root) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);

	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	Page *root = pager_get_page(p, btree_get_root_page_num(bt));
	assert(page_get_node_type(root) == NODE_INTERNAL);
	assert(internal_page_get_key_count(root) == 1);

	btree_close(bt);
	pager_close(p);
}

TEST(test_split_children_are_leaves) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);

	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	Page *root = pager_get_page(p, btree_get_root_page_num(bt));
	uint32_t left_num  = internal_page_get_ptr(root, 0);
	uint32_t right_num = internal_page_get_ptr(root, 1);

	Page *left  = pager_get_page(p, left_num);
	Page *right = pager_get_page(p, right_num);

	assert(page_get_node_type(left)  == NODE_LEAF);
	assert(page_get_node_type(right) == NODE_LEAF);

	uint32_t left_count  = leaf_page_get_cell_count(left);
	uint32_t right_count = leaf_page_get_cell_count(right);
	assert(left_count + right_count == PAGE_MAX_CELL_COUNT + 1);

	btree_close(bt);
	pager_close(p);
}

TEST(test_split_key_distribution) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);

	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	Page *root = pager_get_page(p, btree_get_root_page_num(bt));
	uint32_t left_num  = internal_page_get_ptr(root, 0);
	uint32_t right_num = internal_page_get_ptr(root, 1);
	uint32_t sep_key   = internal_page_get_key(root, 0);

	Page *left  = pager_get_page(p, left_num);
	Page *right = pager_get_page(p, right_num);

	// All keys in left leaf must be <= separator key
	for (uint32_t i = 0; i < leaf_page_get_cell_count(left); i++) {
		uint32_t k = *(uint32_t *)leaf_page_get_cell(left, i);
		assert(k <= sep_key);
	}

	// All keys in right leaf must be > separator key
	for (uint32_t i = 0; i < leaf_page_get_cell_count(right); i++) {
		uint32_t k = *(uint32_t *)leaf_page_get_cell(right, i);
		assert(k > sep_key);
	}

	btree_close(bt);
	pager_close(p);
}


/* ── Stage 4: internal node search ──────────────────────────── */

/*
 * After one split: root is internal, two leaf children.
 * split_idx = (PAGE_MAX_CELL_COUNT + 1) / 2
 * separator key  = split_idx          (rows are 1-indexed, inserted in order)
 * left leaf keys : [1 .. split_idx]
 * right leaf keys: [split_idx+1 .. PAGE_MAX_CELL_COUNT+1]
 */

TEST(test_lookup_left_child) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);
	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	Row out;
	assert(btree_lookup(bt, 1, &out));
	assert(out.id == 1);

	btree_close(bt); pager_close(p);
}

TEST(test_lookup_right_child) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);
	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	uint32_t last = PAGE_MAX_CELL_COUNT + 1;
	Row out;
	assert(btree_lookup(bt, last, &out));
	assert(out.id == last);

	btree_close(bt); pager_close(p);
}

TEST(test_lookup_at_split_boundary) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);
	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	/* sep is the last key in the left leaf (= the separator key stored in the root) */
	uint32_t sep = (PAGE_MAX_CELL_COUNT + 1) / 2;
	Row out;
	assert(btree_lookup(bt, sep,     &out)); assert(out.id == sep);
	assert(btree_lookup(bt, sep + 1, &out)); assert(out.id == sep + 1);

	btree_close(bt); pager_close(p);
}

TEST(test_lookup_missing_after_split) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);
	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

	Row out;
	assert(!btree_lookup(bt, 0, &out));   /* never inserted */

	btree_close(bt); pager_close(p);
}

/* btree_insert must also descend — verify it doesn't crash and the new key is findable */
TEST(test_insert_into_existing_split) {
	Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
	BTree *bt = btree_open(p, MAIN_TABLE_NAME);
	insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 2);   /* triggers split, then one more insert */

	uint32_t extra = PAGE_MAX_CELL_COUNT + 2;
	Row out;
	assert(btree_lookup(bt, extra, &out));
	assert(out.id == extra);

	btree_close(bt); pager_close(p);
}


/* ── Stage 5: full ordered scan (multi-leaf) ─────────────────── */

TEST(test_scan_single_leaf) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, 3);

    Row out[3];
    uint32_t n = btree_scan(bt, out, 3);
    assert(n == 3);
    for (uint32_t i = 0; i < 3; i++) assert(out[i].id == i + 1);

    btree_close(bt); pager_close(p);
}

TEST(test_scan_after_split_count) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    uint32_t total = PAGE_MAX_CELL_COUNT + 1;
    insert_n_rows(bt, total);

    Row out[PAGE_MAX_CELL_COUNT + 1];
    assert(btree_scan(bt, out, total) == total);

    btree_close(bt); pager_close(p);
}

TEST(test_scan_after_split_sorted_order) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    uint32_t total = PAGE_MAX_CELL_COUNT + 1;
    insert_n_rows(bt, total);

    Row out[PAGE_MAX_CELL_COUNT + 1];
    uint32_t n = btree_scan(bt, out, total);
    for (uint32_t i = 1; i < n; i++) assert(out[i].id > out[i-1].id);

    btree_close(bt); pager_close(p);
}

TEST(test_scan_after_split_exact_ids) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    uint32_t total = PAGE_MAX_CELL_COUNT + 1;
    insert_n_rows(bt, total);

    Row out[PAGE_MAX_CELL_COUNT + 1];
    uint32_t n = btree_scan(bt, out, total);
    assert(n == total);
    for (uint32_t i = 0; i < n; i++) assert(out[i].id == i + 1);

    btree_close(bt); pager_close(p);
}


/* ── Stage 6: parent update after split ──────────────────────── */

TEST(test_all_keys_findable_after_multiple_splits) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    uint32_t n = (PAGE_MAX_CELL_COUNT + 1) * 2;
    insert_n_rows(bt, n);

    Row out;
    for (uint32_t i = 1; i <= n; i++) {
        assert(btree_lookup(bt, i, &out));
        assert(out.id == i);
    }

    btree_close(bt); pager_close(p);
}

TEST(test_scan_after_multiple_splits) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    uint32_t n = (PAGE_MAX_CELL_COUNT + 1) * 2;
    insert_n_rows(bt, n);

    Row out[n];
    uint32_t count = btree_scan(bt, out, n);
    assert(count == n);
    for (uint32_t i = 0; i < count; i++) assert(out[i].id == i + 1);

    btree_close(bt); pager_close(p);
}


/* ── Stage 7: internal node split ───────────────────────────── */

#define STAGE7_N ((PAGE_MAX_KEY_COUNT + 2) * (PAGE_MAX_CELL_COUNT / 2 + 1))

TEST(test_internal_split_height) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, STAGE7_N);

	uint8_t height = btree_height(bt);
    assert(height == 3);

    btree_close(bt); pager_close(p);
}


TEST(test_uniform_leaf_depth_after_internal_split) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, STAGE7_N);

    uint32_t depth = leaf_depth(p, btree_get_root_page_num(bt), 1); // segfaulted here it seems
    assert(depth == 3);

    btree_close(bt); pager_close(p);
}

TEST(test_all_keys_findable_after_internal_split) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, STAGE7_N);

    Row out;
    for (uint32_t i = 1; i <= STAGE7_N; i++) {
        assert(btree_lookup(bt, i, &out));
        assert(out.id == i);
    }

    btree_close(bt); pager_close(p);
}

TEST(test_scan_after_internal_split) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, STAGE7_N);

    Row *out = malloc(STAGE7_N * sizeof(Row));
    assert(out != NULL);
    uint32_t n = btree_scan(bt, out, STAGE7_N);
    assert(n == STAGE7_N);
    for (uint32_t i = 0; i < n; i++) assert(out[i].id == i + 1);
    free(out);

    btree_close(bt); pager_close(p);
}


/* ── Stage 8: pure leaf deletions ───────────────────────────── */
TEST(test_delete_no_underflow) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    // insert PAGE_MAX_CELL_COUNT rows
    insert_n_rows(bt, PAGE_MAX_CELL_COUNT);
    // delete the middle one (id = PAGE_MAX_CELL_COUNT / 2)
	bool res = btree_delete(bt, PAGE_MAX_CELL_COUNT / 2);
	assert(res);
    // scan: count == PAGE_MAX_CELL_COUNT - 1, sorted
	Row out[PAGE_MAX_CELL_COUNT - 1];
    uint32_t n = btree_scan(bt, out, PAGE_MAX_CELL_COUNT - 1);
	assert(n == PAGE_MAX_CELL_COUNT - 1);

	// lookup deleted key → false
	Row out_row;
	assert(!btree_lookup(bt, PAGE_MAX_CELL_COUNT / 2, &out_row));

	// lookup all remaining keys → true
	for (uint32_t i = 1; i <= PAGE_MAX_CELL_COUNT; i++) {
		if (i == PAGE_MAX_CELL_COUNT / 2) continue;
		assert(btree_lookup(bt, i, &out_row));
		assert(out_row.id == i);
	}

    btree_close(bt); pager_close(p);
}

TEST(test_separator_key_update_on_max_delete) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1); // NOTE: hardcoded value change here too. this corresponds to 13.
    // left: 1–7, right: 8–13, separator: 7

    bool res = btree_delete(bt, 7);
    assert(res);

    Page *root = pager_get_page(p, btree_get_root_page_num(bt));
    assert(internal_page_get_key(root, 0) == 6);

    Row out;
    assert(!btree_lookup(bt, 7, &out));
    for (uint32_t i = 1; i <= PAGE_MAX_CELL_COUNT + 1; i++) {
        if (i == 7) continue;
        assert(btree_lookup(bt, i, &out));
        assert(out.id == i);
    }

    btree_close(bt); pager_close(p);
}


/* ── Stage 9: leaf underflow right-left redistribution ──────── */
// NOTE: Tests here hardcoded around PAGE_MAX_CELL_COUNT = 14
// NOTE: "Previous leaf page pointer" addition change: changed above value to 12
// (does NOT work for odd values, hardcoded around that value)
TEST(test_borrow_from_left) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);

    bool res = btree_delete(bt, 9);
    assert(res);

    Row out;
    assert(!btree_lookup(bt, 9, &out));
    for (uint32_t i = 1; i <= PAGE_MAX_CELL_COUNT + 1; i++) {
        if (i == 9) continue;
        assert(btree_lookup(bt, i, &out)); // i == 10 failed here
        assert(out.id == i);
    }
    Page *root = pager_get_page(p, btree_get_root_page_num(bt));
    assert(internal_page_get_key(root, 0) == 6);

    btree_close(bt); pager_close(p);
}
/*
 * with PMCC = 12 -> min = 6:
 * 13 triggers split into 7 and 6.
 * delete to make it 7 and 5.
 * that triggers a borrow-from-left to make it 6 and 6.
 **/

TEST(test_borrow_from_right) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 2);

    bool res1 = btree_delete(bt, 2); assert(res1);
    bool res2 = btree_delete(bt, 3); assert(res2);

    Row out;
    assert(!btree_lookup(bt, 2, &out));
    assert(!btree_lookup(bt, 3, &out));
    for (uint32_t i = 1; i <= PAGE_MAX_CELL_COUNT + 2; i++) {
        if (i == 2 || i == 3) continue;
        assert(btree_lookup(bt, i, &out));
        assert(out.id == i);
    }
    Page *root = pager_get_page(p, btree_get_root_page_num(bt));
    assert(internal_page_get_key(root, 0) == 8);

    btree_close(bt); pager_close(p);
}
/*
 * with PMCC = 12 -> min = 6:
 * 13 triggers split into 7 and 6.
 * make it 7 and 7.
 * then delete to make it 5 and 7.
 * that triggers a borrow-from-right to make it 6 and 6.
 **/


/* ── Stage 10: leaf merge ────────────────────────────────────── */
// NOTE: Hardcoded around PAGE_MAX_CELL_COUNT = 12, min = 6.

TEST(test_leaf_merge_root_collapse) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, PAGE_MAX_CELL_COUNT + 1);  // 13

    bool r1 = btree_delete(bt, 9); assert(r1);  // triggers borrow
    bool r2 = btree_delete(bt, 8); assert(r2);  // triggers merge

    // root is now a leaf
    Page *root = pager_get_page(p, btree_get_root_page_num(bt));
    assert(page_get_node_type(root) == NODE_LEAF);
    assert(btree_height(bt) == 1);

    // 11 rows remain: 1-7, 10-13
    Row out[11];
    uint32_t n = btree_scan(bt, out, 11);
    assert(n == 11);
    uint32_t expected[] = {1,2,3,4,5,6,7,10,11,12,13};
    for (uint32_t i = 0; i < 11; i++) assert(out[i].id == expected[i]);

    Row tmp;
    assert(!btree_lookup(bt, 8, &tmp));
    assert(!btree_lookup(bt, 9, &tmp));
    for (uint32_t i = 0; i < 11; i++) {
        assert(btree_lookup(bt, expected[i], &tmp));
        assert(tmp.id == expected[i]);
    }

    btree_close(bt); pager_close(p);
}
/*
 * 13 inserts → split: left=[1-7](7), right=[8-13](6), sep=7
 * delete 9  → right underflows to 5; left has 7 > min → borrow from left
 *             left=[1-6](6), right=[7-8,10-13](6), sep=6
 * delete 8  → right underflows to 5; left has exactly 6 = min → merge
 *             merged leaf=[1-7,10-13](11); parent (root) drops to 0 keys
 *             → root collapse: merged leaf becomes new root
 */

TEST(test_leaf_merge_no_root_collapse) {
    Pager *p  = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, 20);

    Page *root = pager_get_page(p, btree_get_root_page_num(bt));
    bool r1 = btree_delete(bt, 9);  assert(r1);
    bool r2 = btree_delete(bt, 16); assert(r2);

    // root is still internal, height still 2
    assert(page_get_node_type(root) == NODE_INTERNAL);
    assert(btree_height(bt) == 2);
    assert(internal_page_get_key_count(root) == 1);

    // 18 rows remain: 1-7; 8,10-15,17-20
    Row *out = malloc(18 * sizeof(Row));
    assert(out != NULL);
    uint32_t n = btree_scan(bt, out, 18);
    assert(n == 18);
    uint32_t expected[] = {1,2,3,4,5,6,7, 8,10,11,12,13,14,15,17,18,19,20};
    for (uint32_t i = 0; i < 18; i++) assert(out[i].id == expected[i]);

    Row tmp;
    assert(!btree_lookup(bt, 9,  &tmp));
    assert(!btree_lookup(bt, 16, &tmp));
	Page* page_B = pager_get_page(p, internal_page_get_ptr(pager_get_page(p, btree_get_root_page_num(bt)), 1));
    for (uint32_t i = 0; i < 18; i++) {
        assert(btree_lookup(bt, expected[i], &tmp));
        assert(tmp.id == expected[i]);
    }

    // uniform depth still holds
    leaf_depth(p, btree_get_root_page_num(bt), 1);

    free(out);
    btree_close(bt); pager_close(p);
}
/*
 * 20 inserts → 3 leaves: A=[1-7](7), B=[8-14](7), C=[15-20](6)
 *              root keys: [7, 14]
 * delete 9  → B=[8,10-14](6), no underflow, sep unchanged
 * delete 16 → C=[15,17-20](5), underflow; B has exactly 6 = min → merge C into B
 *             B=[8,10-15,17-20](11); root loses key[1]=15, ptr to C
 *             root: ptr0=A, key0=7, ptr1=B → 1 key, height still 2
 */


/* ── Stage 11: internal node underflow ───────────────────────── */

/*
 * right_int is pushed to min+1 = 256 keys by extra inserts.
 * Deleting from left_int's first leaf eventually triggers a leaf merge
 * inside the left subtree, dropping left_int to 254 < min.
 * right_int has 256 > min so it lends: one key rotates through root,
 * left_int → 255 = min, right_int → 255 = min. Height stays 3.
 */
TEST(test_internal_underflow_borrow) {
    Pager *p = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, STAGE7_N);
    assert(btree_height(bt) == 3);

    Page *root    = pager_get_page(p, btree_get_root_page_num(bt));
    uint32_t right_num = internal_page_get_ptr(root, 1);
    uint32_t left_num  = internal_page_get_ptr(root, 0);
    Page *right_int = pager_get_page(p, right_num);
    Page *left_int  = pager_get_page(p, left_num);
    uint32_t min_keys = (PAGE_MAX_KEY_COUNT + 1) / 2;

    /*
     * Insert sequential rows beyond STAGE7_N until the rightmost leaf of
     * the right subtree fills and splits, adding one key to right_int.
     */
    uint32_t total = STAGE7_N;
    while (internal_page_get_key_count(right_int) <= min_keys) {
        total++;
        Row r;
        r.id = total;
        snprintf(r.username, sizeof(r.username), "user%u", total);
        snprintf(r.email,    sizeof(r.email),    "user%u@example.com", total);
        btree_insert(bt, &r);
    }
    assert(internal_page_get_key_count(right_int) == min_keys + 1);
    assert(internal_page_get_key_count(left_int)  == min_keys);
    assert(btree_height(bt) == 3);

    /* Snapshot first leaf of left internal child. */
    Page *leaf0 = pager_get_page(p, internal_page_get_ptr(left_int, 0));
    uint32_t leaf0_count = leaf_page_get_cell_count(leaf0);
    uint32_t leaf0_keys[PAGE_MAX_CELL_COUNT];
    for (uint32_t i = 0; i < leaf0_count; i++)
        leaf0_keys[i] = *(uint32_t *)leaf_page_get_cell(leaf0, i);

    /*
     * Delete from leaf0 until a leaf merge fires inside the left subtree,
     * dropping left_int to min-1 and triggering an internal borrow from
     * right_int (which has min+1 keys and can lend).
     * Signal: right_int's key count decreases.
     */
    uint32_t deleted = 0;
    uint32_t right_before = internal_page_get_key_count(right_int);
    for (uint32_t i = 0; i < leaf0_count; i++) {
        assert(btree_delete(bt, leaf0_keys[i]));
        deleted++;
        if (internal_page_get_key_count(right_int) < right_before) break;
    }

    /* After borrow: both internal nodes at min, height still 3. */
    assert(btree_height(bt) == 3);
    assert(internal_page_get_key_count(left_int)  == min_keys);
    assert(internal_page_get_key_count(right_int) == min_keys);
    leaf_depth(p, btree_get_root_page_num(bt), 1);

    Row tmp;
    for (uint32_t i = 0; i < deleted; i++)
        assert(!btree_lookup(bt, leaf0_keys[i], &tmp));

    uint32_t remaining = total - deleted;
    Row *out = malloc(remaining * sizeof(Row));
    assert(out);
    uint32_t n = btree_scan(bt, out, remaining);
    assert(n == remaining);
    for (uint32_t i = 1; i < remaining; i++) assert(out[i].id > out[i-1].id);
    free(out);

    btree_close(bt); pager_close(p);
}


/*
 * After STAGE7_N inserts: root has 1 key, left_int and right_int each
 * have exactly 255 keys (= min). Deleting from right_int's first leaf
 * causes leaf-level borrow(s) from its right sibling until that sibling
 * is also at min, then a leaf merge. right_int drops to 254 < min.
 * left_int at min cannot lend → internal merge → root drops to 0 keys
 * → merged internal node becomes new root, height 3 → 2.
 */
TEST(test_internal_underflow_root_collapse) {
    Pager *p = pager_open(_dbfile);
	btree_init(p);
	catalog_page_create_table(p, MAIN_TABLE_NAME);
    BTree *bt = btree_open(p, MAIN_TABLE_NAME);
    insert_n_rows(bt, STAGE7_N);

    /* Both non-root internal nodes start at min (255 keys). */
    Page *root = pager_get_page(p, btree_get_root_page_num(bt));
    uint32_t right_num = internal_page_get_ptr(root, 1);
    uint32_t left_num  = internal_page_get_ptr(root, 0);
    Page *right_int = pager_get_page(p, right_num);
    Page *left_int  = pager_get_page(p, left_num);
    uint32_t min_keys = (PAGE_MAX_KEY_COUNT + 1) / 2;
    assert(internal_page_get_key_count(right_int) == min_keys);
    assert(internal_page_get_key_count(left_int)  == min_keys);

    /* Snapshot first leaf of right internal child. */
    Page *leaf0 = pager_get_page(p, internal_page_get_ptr(right_int, 0));
    uint32_t leaf0_count = leaf_page_get_cell_count(leaf0);
    uint32_t leaf0_keys[PAGE_MAX_CELL_COUNT];
    for (uint32_t i = 0; i < leaf0_count; i++)
        leaf0_keys[i] = *(uint32_t *)leaf_page_get_cell(leaf0, i);

    /*
     * Delete leaf0's keys one by one. Each deletion that causes a leaf
     * underflow either borrows from the right sibling within the right
     * subtree, or (once that sibling is also at min) triggers a leaf merge.
     * One leaf merge drops right_int from min to min-1. left_int is at min
     * so it can't lend — internal merge fires, root drops to 0 keys,
     * root collapses, height falls to 2.
     */
    uint32_t deleted = 0;
    for (uint32_t i = 0; i < leaf0_count; i++) {
		fprintf(stderr, "loop %u\n", i);
        assert(btree_delete(bt, leaf0_keys[i]));
        deleted++;
        if (btree_height(bt) == 2) break;
    }

    assert(btree_height(bt) == 2);
    leaf_depth(p, btree_get_root_page_num(bt), 1);

    Row tmp;
    for (uint32_t i = 0; i < deleted; i++)
        assert(!btree_lookup(bt, leaf0_keys[i], &tmp));

    uint32_t remaining = STAGE7_N - deleted;
    Row *out = malloc(remaining * sizeof(Row));
    assert(out);
    uint32_t n = btree_scan(bt, out, remaining);
    assert(n == remaining);
    for (uint32_t i = 1; i < remaining; i++) assert(out[i].id > out[i-1].id);
    free(out);

    btree_close(bt); pager_close(p);
}


TEST(test_persist_and_reload) {
	// Session 1: insert
	{
		Pager* p = pager_open(_dbfile);
		btree_init(p);
		catalog_page_create_table(p, MAIN_TABLE_NAME);
		BTree* bt = btree_open(p, MAIN_TABLE_NAME);
		insert_n_rows(bt, 10);
		btree_close(bt);
		pager_close(p);
	}
	// Session 2: reopen and scan
	{
		Pager* p = pager_open(_dbfile);
		// NOTE: no init, no create table!
		BTree* bt = btree_open(p, MAIN_TABLE_NAME);
		Row out[10];
		uint32_t n = btree_scan(bt, out, 10);
		assert(n == 10);
		for (uint32_t i = 0; i < 10; i++) assert(out[i].id == i + 1);
		btree_close(bt);
		pager_close(p);
	}
}


/* Phase 2 Stage 9 - Multiple Tables */

TEST(test_multiple_tables_isolation) {
    remove(_dbfile);
    Pager *p = pager_open(_dbfile);

	btree_init(p);
    catalog_page_create_table(p, "alpha");
    catalog_page_create_table(p, "beta");
    catalog_page_create_table(p, "gamma");

    BTree *ta = btree_open(p, "alpha");
    BTree *tb = btree_open(p, "beta");
    BTree *tc = btree_open(p, "gamma");

    assert(ta && tb && tc);

    insert_n_rows(ta, 5);
    insert_n_rows(tb, 3); // stuck here
    insert_n_rows(tc, 8);

    assert(_testuse_btree_scan_count(ta) == 5);
    assert(_testuse_btree_scan_count(tb) == 3);
    assert(_testuse_btree_scan_count(tc) == 8);

	btree_close(ta);
	btree_close(tb);
	btree_close(tc);
    pager_close(p);
    remove(_dbfile);
}

TEST(test_multiple_tables_persist_and_reload) {
    remove(_dbfile);
    Pager *p = pager_open(_dbfile);

	btree_init(p);
    catalog_page_create_table(p, "alpha");
    catalog_page_create_table(p, "beta");

    BTree *ta = btree_open(p, "alpha");
    BTree *tb = btree_open(p, "beta");
    insert_n_rows(ta, 10);
    insert_n_rows(tb, 7);

    pager_close(p);

    p  = pager_open(_dbfile);
    ta = btree_open(p, "alpha");
    tb = btree_open(p, "beta");

    assert(ta && tb);
    assert(_testuse_btree_scan_count(ta) == 10);
    assert(_testuse_btree_scan_count(tb) == 7);

	btree_close(ta);
	btree_close(tb);
    pager_close(p);
    remove(_dbfile);
}

TEST(test_drop_table_isolation) {
    remove(_dbfile);
    Pager *p = pager_open(_dbfile);

	btree_init(p);
    catalog_page_create_table(p, "alpha");
    catalog_page_create_table(p, "beta");
    catalog_page_create_table(p, "gamma");

    BTree *ta = btree_open(p, "alpha");
    BTree *tb = btree_open(p, "beta");
    BTree *tc = btree_open(p, "gamma");
    insert_n_rows(ta, 4);
    insert_n_rows(tb, 6);
    insert_n_rows(tc, 2);

    catalog_page_drop_table(p, "beta");

    assert(btree_open(p, "beta") == NULL);
    assert(_testuse_btree_scan_count(ta) == 4);
    assert(_testuse_btree_scan_count(tc) == 2);

	btree_close(ta);
	btree_close(tb);
	btree_close(tc);
    pager_close(p);
    remove(_dbfile);
}

TEST(test_drop_table_persist_and_reload) {
    remove(_dbfile);
    Pager *p = pager_open(_dbfile);

	btree_init(p);
    catalog_page_create_table(p, "alpha");
    catalog_page_create_table(p, "beta");
    BTree *ta = btree_open(p, "alpha");
    BTree *tb = btree_open(p, "beta");
    insert_n_rows(ta, 5);
    insert_n_rows(tb, 5);

    catalog_page_drop_table(p, "beta");
    pager_close(p);

    p  = pager_open(_dbfile);
    ta = btree_open(p, "alpha");
    assert(ta);
    assert(btree_open(p, "beta") == NULL);
    assert(_testuse_btree_scan_count(ta) == 5);

	btree_close(ta);
	btree_close(tb);
    pager_close(p);
    remove(_dbfile);
}

TEST(test_open_nonexistent_table) {
    remove(_dbfile);
    Pager *p = pager_open(_dbfile);
	btree_init(p);

    assert(btree_open(p, "ghost") == NULL);

    pager_close(p);
    remove(_dbfile);
}


/* ── main ────────────────────────────────────────────────────── */
/* Do: !gcc -std=c11 -Wall -Wextra -g test_btree.c btree.c wal.c crc32.c -o test_btree */

int main(void) {
	printf("\nRunning B-tree tests\n");
	printf("%-52s %s\n", "Test", "Result");
	printf("%s\n", "------------------------------------------------------------");

	/* Stage 0 */
	RUN(test_pager_alloc);
	RUN(test_tree_init);


	/* Stage 1 — uncomment test_leaf_insert_scan above and add: */
	RUN(test_leaf_insert_scan);


	/* Stage 2 */
	RUN(test_find_existing_key);
	RUN(test_find_missing_key);


	/* Stage 3 */
	RUN(test_split_creates_internal_root);
	RUN(test_split_children_are_leaves);
	RUN(test_split_key_distribution);


	/* Stage 4 */
	RUN(test_lookup_left_child);
	RUN(test_lookup_right_child);
	RUN(test_lookup_at_split_boundary);
	RUN(test_lookup_missing_after_split);
	RUN(test_insert_into_existing_split);


	/* Stage 5 */
	RUN(test_scan_single_leaf);
	RUN(test_scan_after_split_count);
	RUN(test_scan_after_split_sorted_order);
	RUN(test_scan_after_split_exact_ids);


	/* Stage 6 */
	RUN(test_all_keys_findable_after_multiple_splits);
	RUN(test_scan_after_multiple_splits);


	/* Stage 7 */
	RUN(test_internal_split_height);
	RUN(test_uniform_leaf_depth_after_internal_split);
	RUN(test_all_keys_findable_after_internal_split);
	RUN(test_scan_after_internal_split);


	/* Stage 8 */
	RUN(test_delete_no_underflow);
	RUN(test_separator_key_update_on_max_delete);


	/* Stage 9 */
	RUN(test_borrow_from_left);
	RUN(test_borrow_from_right);


	/* Stage 10 */
	RUN(test_leaf_merge_root_collapse);
	RUN(test_leaf_merge_no_root_collapse);


	/* Stage 11 */
	RUN(test_internal_underflow_borrow);
	RUN(test_internal_underflow_root_collapse);


	/* Phase 2 Stage 1 */
	RUN(test_persist_and_reload);


	/* Phase 2 Stage 9 */
	RUN(test_multiple_tables_isolation);
	RUN(test_multiple_tables_persist_and_reload);
	RUN(test_drop_table_isolation);
	RUN(test_drop_table_persist_and_reload);
	RUN(test_open_nonexistent_table);


	printf("\n%d / %d tests passed.\n\n", tests_passed, tests_run);
	return (tests_passed == tests_run) ? 0 : 1;
}
