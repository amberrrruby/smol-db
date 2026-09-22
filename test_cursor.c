#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "cursor.h"
#include "btree.h"
#include "pager.h"

#define TEST_DB_PATH "test_cursor.db"
#define TEST_WAL_PATH "test_cursor.db.wal"
#define TEST_DB_NAME "Test"

/* ── helpers ── */

static BTree* fresh_tree(void) {
    remove(TEST_DB_PATH);
    remove(TEST_WAL_PATH);
    Pager* pager = pager_open(TEST_DB_PATH);
    btree_init(pager);
    catalog_page_create_table(pager, TEST_DB_NAME);
    return btree_open(pager, TEST_DB_NAME);
}

static void cleanup(Cursor* c) {
    BTree* bt   = cursor_get_btree(c);
    Pager* pager = btree_get_pager(bt);
    cursor_close(c);
    btree_close(bt);
    pager_close(pager);
}

static void insert_row(BTree* bt, uint32_t id) {
    Row r = {0};
    r.id = id;
    snprintf(r.username, sizeof(r.username), "user%u", id);
    snprintf(r.email,    sizeof(r.email),    "user%u@test.com", id);
    btree_insert(bt, &r);
}

/* ── tests ── */

static void test_forward_scan_empty(void) {
    BTree* bt = fresh_tree();
    Cursor* c = cursor_table_start(bt);
    assert(cursor_at_end(c));
    cleanup(c);
    printf("PASS: forward_scan_empty\n");
}

static void test_forward_scan_order(void) {
    BTree* bt = fresh_tree();
    /* insert out of order */
    uint32_t keys[] = {5, 2, 8, 1, 9, 3, 7, 4, 6};
    for (int i = 0; i < 9; i++) insert_row(bt, keys[i]);

    uint32_t prev = 0;
    int count = 0;
    Cursor* c = cursor_table_start(bt);
    while (!cursor_at_end(c)) {
        uint32_t id = cursor_get_row(c)->id;
        assert(id > prev);   /* strictly ascending */
        prev = id;
        count++;
        cursor_advance(c);
    }
    assert(count == 9);
    cleanup(c);
    printf("PASS: forward_scan_order\n");
}

static void test_forward_equals_reverse(void) {
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 50; i++) insert_row(bt, i);

    uint32_t fwd[50], rev[50];
    int fi = 0, ri = 0;

    Cursor* c = cursor_table_start(bt);
    while (!cursor_at_end(c)) { fwd[fi++] = cursor_get_row(c)->id; cursor_advance(c); }
    cursor_close(c);

    /* start reverse from end: advance to end, then step back */
    c = cursor_table_start(bt);
    while (!cursor_at_end(c)) cursor_advance(c);
    /* now at end — cursor_previous descends to rightmost */
    for (int i = 0; i < 50; i++) {
        cursor_previous(c);
        rev[ri++] = cursor_get_row(c)->id;
    }
    cleanup(c);

    assert(fi == ri);
    for (int i = 0; i < fi; i++) assert(fwd[i] == rev[fi - 1 - i]);
    printf("PASS: forward_equals_reverse\n");
}

static void test_find_hit(void) {
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 20; i++) insert_row(bt, i);

    Cursor* c = cursor_table_find(bt, 13);
    assert(!cursor_at_end(c));
    assert(cursor_get_row(c)->id == 13);
    cleanup(c);
    printf("PASS: find_hit\n");
}

static void test_find_miss(void) {
    BTree* bt = fresh_tree();
    uint32_t keys[] = {1, 3, 5, 7, 9};
    for (int i = 0; i < 5; i++) insert_row(bt, keys[i]);

    Cursor* c = cursor_table_find(bt, 4);
    assert(cursor_at_end(c));
    cursor_close(c);

    /* miss beyond end */
    c = cursor_table_find(bt, 99);
    assert(cursor_at_end(c));
    cleanup(c);
    printf("PASS: find_miss\n");
}

static void test_find_miss_then_prev(void) {
    /* cursor_previous from a find-miss .end() must reach the last real row */
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 10; i++) insert_row(bt, i);

    Cursor* c = cursor_table_find(bt, 99);
    assert(cursor_at_end(c));
    cursor_previous(c);
    assert(!cursor_at_end(c));
    assert(cursor_get_row(c)->id == 10);
    cleanup(c);
    printf("PASS: find_miss_then_prev\n");
}

static void test_cursor_insert_revalidates(void) {
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 5; i++) insert_row(bt, i);

    Cursor* c = cursor_table_find(bt, 3);
    assert(cursor_get_row(c)->id == 3);

    Row r = {.id = 99};
    snprintf(r.username, sizeof(r.username), "user99");
    snprintf(r.email,    sizeof(r.email),    "user99@test.com");
    cursor_insert(c, &r);

    /* cursor should still be on key 3, not on 99 */
    assert(!cursor_at_end(c));
    assert(cursor_get_row(c)->id == 3);
    cleanup(c);
    printf("PASS: cursor_insert_revalidates\n");
}

static void test_cursor_delete_advances(void) {
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 5; i++) insert_row(bt, i);

    Cursor* c = cursor_table_find(bt, 3);
    assert(cursor_get_row(c)->id == 3);
    cursor_delete(c);
    /* cursor should now sit on key 4 */
    assert(!cursor_at_end(c));
    assert(cursor_get_row(c)->id == 4);
    cleanup(c);
    printf("PASS: cursor_delete_advances\n");
}

static void test_cursor_delete_last_row(void) {
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 5; i++) insert_row(bt, i);

    Cursor* c = cursor_table_find(bt, 5);
    cursor_delete(c);
    assert(cursor_at_end(c));
    cleanup(c);
    printf("PASS: cursor_delete_last_row\n");
}

static void test_scan_delete_all(void) {
    BTree* bt = fresh_tree();
    for (uint32_t i = 1; i <= 20; i++) insert_row(bt, i);

    Cursor* c = cursor_table_start(bt);
    int count = 0;
    while (!cursor_at_end(c)) { cursor_delete(c); count++; }
    assert(count == 20);
    cursor_close(c);

    /* tree should be empty */
    c = cursor_table_start(bt);
    assert(cursor_at_end(c));
    cleanup(c);
    printf("PASS: scan_delete_all\n");
}

static void test_prev_at_start_is_noop(void) {
    BTree* bt = fresh_tree();
    insert_row(bt, 42);

    Cursor* c = cursor_table_start(bt);
    assert(cursor_get_row(c)->id == 42);
    cursor_previous(c);   /* should be a no-op */
    assert(cursor_get_row(c)->id == 42);
    cleanup(c);
    printf("PASS: prev_at_start_is_noop\n");
}

/* ── main ── */
// !gcc -std=c11 -Wall -Wextra -g test_cursor.c cursor.c btree.c wal.c crc32.c -o test_cursor

int main(void) {
    test_forward_scan_empty();
    test_forward_scan_order();
	test_forward_equals_reverse();
    test_find_hit();
    test_find_miss();
    test_find_miss_then_prev();
    test_cursor_insert_revalidates();
	test_cursor_delete_advances();
    test_cursor_delete_last_row();
	test_scan_delete_all();
    test_prev_at_start_is_noop();
    printf("\nAll cursor tests passed.\n");
    remove(TEST_DB_PATH);
    remove(TEST_WAL_PATH);
    return 0;
}
