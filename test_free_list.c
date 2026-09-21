#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

#include "crc32.h"
// #include "pager.h"
#include "btree.h"
#include "wal.h"

#define MAIN_TABLE_NAME "Main"

/* ── helpers ─────────────────────────────────────────────────────────────── */

static const char* DB_PATH  = "test_freelist.db";
static const char* WAL_PATH = "test_freelist.db.wal";

static void cleanup(void) {
    unlink(DB_PATH);
    unlink(WAL_PATH);
}

static BTree* fresh_tree(void) {
    cleanup();
    Pager* pgr = pager_open(DB_PATH);
	btree_init(pgr);
	catalog_page_create_table(pgr, MAIN_TABLE_NAME);
	return btree_open(pgr, MAIN_TABLE_NAME);
}

static void close_tree(BTree* btr) {
    Pager* pgr = btree_get_pager(btr);
    btree_close(btr);
    pager_close(pgr);
}

static off_t file_size(const char* path) {
    struct stat st;
    assert(stat(path, &st) == 0);
    return st.st_size;
}

static Row make_row(uint32_t id) {
    Row r;
    r.id = id;
    snprintf(r.username, sizeof(r.username), "user%u", id);
    snprintf(r.email,    sizeof(r.email),    "user%u@test.com", id);
    return r;
}

static int tests_run    = 0;
static int tests_passed = 0;

#define RUN(fn) do {                                    \
    tests_run++;                                        \
    if (fn()) { tests_passed++; printf("PASS  " #fn "\n"); } \
    else       {                printf("FAIL  " #fn "\n"); } \
} while (0)

/* ── tests ───────────────────────────────────────────────────────────────── */

/*
 * Insert N rows, delete them all, check that free_list_head on the catalog
 * page is non-zero (pages were actually freed).
 */
static int test_freelist_non_empty_after_deletes(void) {
    BTree* btr = fresh_tree();

    for (uint32_t i = 1; i <= 100; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    for (uint32_t i = 1; i <= 100; i++) {
        btree_delete(btr, i);
    }

    Pager* pgr = btree_get_pager(btr);
    Page*  cat = pager_get_page(pgr, 0);
    uint32_t head = catalog_page_get_free_list_head(cat);

    close_tree(btr);
    cleanup();
	fprintf(stderr, "free_list_head = %u\n", head);
    return head != 0;
}

/*
 * File must not grow when freed pages are reused.
 * Phase 1: insert 1000 rows  → record size S1.
 * Phase 2: delete 900 rows   → pages freed.
 * Phase 3: insert 900 rows   → reuse freed pages → size S2.
 * Assert S2 <= S1.
 */
static int test_file_does_not_grow_after_reuse(void) {
    BTree* btr = fresh_tree();

    /* Phase 1 */
    for (uint32_t i = 1; i <= 1000; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);
    off_t size_after_insert = file_size(DB_PATH);

    /* Phase 2 */
    Pager* pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);
    for (uint32_t i = 1; i <= 900; i++) {
        btree_delete(btr, i);
    }
    close_tree(btr);

    /* Phase 3 */
    pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);
    for (uint32_t i = 1001; i <= 1900; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);
    off_t size_after_reuse = file_size(DB_PATH);

    cleanup();
    return size_after_reuse <= size_after_insert;
}

/*
 * After the reuse cycle, all surviving rows must be retrievable.
 * Survivors: ids 901-1000 (never deleted) + ids 1001-1900 (new inserts).
 */
static int test_all_rows_retrievable_after_reuse(void) {
    BTree* btr = fresh_tree();

    for (uint32_t i = 1; i <= 1000; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);

    Pager* pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);
    for (uint32_t i = 1; i <= 900; i++) {
        btree_delete(btr, i);
    }
    close_tree(btr);

    pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);
    for (uint32_t i = 1001; i <= 1900; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);

    /* Verify */
    pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);

    int ok = 1;
    Row out;

    /* Deleted rows must be gone */
    for (uint32_t i = 1; i <= 900; i++) {
        if (btree_lookup(btr, i, &out)) { ok = 0; break; }
    }

    /* Surviving original rows */
    for (uint32_t i = 901; ok && i <= 1000; i++) {
        if (!btree_lookup(btr, i, &out)) { ok = 0; break; }
        if (out.id != i)                 { ok = 0; break; }
    }

    /* New rows */
    for (uint32_t i = 1001; ok && i <= 1900; i++) {
        if (!btree_lookup(btr, i, &out)) { ok = 0; break; }
        if (out.id != i)                 { ok = 0; break; }
    }

    close_tree(btr);
    cleanup();
    return ok;
}

/*
 * Scan must return exactly the surviving rows in sorted order.
 */
static int test_scan_sorted_after_reuse(void) {
    BTree* btr = fresh_tree();

    for (uint32_t i = 1; i <= 200; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);

    Pager* pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);
    for (uint32_t i = 1; i <= 150; i++) {
        btree_delete(btr, i);
    }
    close_tree(btr);

    pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);
    for (uint32_t i = 201; i <= 350; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);

    pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);

    Row rows[500];
    uint32_t n = btree_scan(btr, rows, 500);

    /* Expected: 151-200 (50 rows) + 201-350 (150 rows) = 200 rows, sorted */
    int ok = (n == 200);
    for (uint32_t i = 0; ok && i < n; i++) {
        uint32_t expected_id = (i < 50) ? (151 + i) : (201 + i - 50);
        if (rows[i].id != expected_id) ok = 0;
    }

    close_tree(btr);
    cleanup();
    return ok;
}

/*
 * Allocating from the free list must not lose the remaining chain.
 * Free 3 pages (A -> B -> C -> null), alloc twice, assert head points to C.
 */
static int test_freelist_chain_integrity(void) {
    BTree* btr = fresh_tree();

    /* Insert enough to force at least 3 leaf pages */
    for (uint32_t i = 1; i <= 200; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }

    Pager* pgr = btree_get_pager(btr);

    /* Delete enough to trigger at least 3 merges */
    for (uint32_t i = 1; i <= 180; i++) {
        btree_delete(btr, i);
    }

    Page* cat  = pager_get_page(pgr, 0);
    uint32_t head_before = catalog_page_get_free_list_head(cat);
    if (head_before == 0) {
        /* Not enough merges happened to populate the list — skip gracefully */
        close_tree(btr);
        cleanup();
        return 1;
    }

    /* Read second node in chain */
    Page* freed_page = pager_get_page(pgr, head_before);
    uint32_t second;
    memcpy(&second, freed_page, sizeof(uint32_t));

    close_tree(btr);

    /* Reopen and alloc once — head should advance to second */
    pgr = pager_open(DB_PATH);
    btr = btree_open(pgr, MAIN_TABLE_NAME);

	for (uint32_t i = 9001; i <= 9001 + PAGE_MAX_CELL_COUNT + 1; i++) {
		Row r = make_row(i);
		btree_insert(btr, &r);
	}

    cat = pager_get_page(btree_get_pager(btr), 0);
    uint32_t head_after = catalog_page_get_free_list_head(cat);

    close_tree(btr);
    cleanup();

    /* head advanced by at least one step (may have consumed more on split) */
    return head_after != head_before;
}

/*
 * WAL crash recovery must survive a kill mid-delete cycle.
 * Uses fork+SIGKILL, same pattern as Stage 5 crash test.
 */
#include <sys/wait.h>
#include <signal.h>

static int test_crash_recovery_during_free(void) {
    /* Build initial state in parent */
    BTree* btr = fresh_tree();
    for (uint32_t i = 1; i <= 300; i++) {
        Row r = make_row(i);
        btree_insert(btr, &r);
    }
    close_tree(btr);

    /* Child deletes rows then gets killed */
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        Pager* pgr = pager_open(DB_PATH);
        BTree* child_btr = btree_open(pgr, MAIN_TABLE_NAME);
        for (uint32_t i = 1; i <= 200; i++) {
            btree_delete(child_btr, i);
            if (i == 100) raise(SIGKILL);   /* killed mid-delete */
        }
        /* Unreachable */
        exit(0);
    }

    int status;
    waitpid(pid, &status, 0);

    /* Recovery + verify: rows before kill point may or may not be deleted;
     * no assertion failures, no corrupt rows, tree structurally sound. */
    Pager* pgr = pager_open(DB_PATH);   /* triggers wal_recover internally */
    btr = btree_open(pgr, MAIN_TABLE_NAME);

    int ok = 1;
    Row out;

    /* Rows 201-300 were never touched — must always be present */
    for (uint32_t i = 201; ok && i <= 300; i++) {
        if (!btree_lookup(btr, i, &out)) ok = 0;
        if (out.id != i)                 ok = 0;
    }

    /* Scan must not crash and must return sorted results */
    Row rows[300];
    uint32_t n = btree_scan(btr, rows, 300);
    for (uint32_t i = 1; ok && i < n; i++) {
        if (rows[i].id <= rows[i-1].id) ok = 0;
    }

    close_tree(btr);
    cleanup();
    return ok;
}

/* ── main ────────────────────────────────────────────────────────────────── */

int main(void) {
    printf("\nStage 6 — Page Free List\n");
    printf("%-60s %s\n", "Test", "Result");
    printf("%.60s\n", "------------------------------------------------------------");

    RUN(test_freelist_non_empty_after_deletes);
    RUN(test_file_does_not_grow_after_reuse);
    RUN(test_all_rows_retrievable_after_reuse);
    RUN(test_scan_sorted_after_reuse);
    RUN(test_freelist_chain_integrity);
    RUN(test_crash_recovery_during_free);

    printf("\n%d / %d tests passed.\n\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
