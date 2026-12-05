/**
 * gcc -std=c11 -Wall -Wextra -Wpedantic -g
 * sql/test_executor.c sql/executor.c sql/tokenizer.c sql/parser.c
 * btree.c cursor.c wal.c crc32.c utils.c
 * -o sql/test_executor.exe 2> err.txt
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "executor.h"
#include "tokenizer.h"
#include "parser.h"
#include "../btree.h"

static int tests_run    = 0;
static int tests_passed = 0;

#define TEST_DB_PATH "sql/test_executor.db"
#define TEST_DB_WAL_PATH "sql/test_executor.db.wal"

static Pager* setup() {
	remove(TEST_DB_PATH);
	remove(TEST_DB_WAL_PATH);
	Pager* pager = pager_open(TEST_DB_PATH);
	btree_init(pager);
	catalog_init();
	return pager;
}

static void teardown(Pager* pager) {
	pager_close(pager);
	remove(TEST_DB_PATH);
	remove(TEST_DB_WAL_PATH);
}

typedef struct {
	Value rows[64][MAX_COLS];
	uint8_t col_counts[64];
	uint8_t count;
} RowAccumulator;

static void accumulate(Value const* row, uint8_t col_count, void* ctx) {
	RowAccumulator* acc = ctx;
	memcpy(acc->rows[acc->count], row, sizeof(Value) * col_count);
	acc->col_counts[acc->count] = col_count;
	acc->count++;
}

static void accumulate_verbose(Value const* row, uint8_t col_count, void* ctx) {
	accumulate(row, col_count, ctx);
	print_row(row, col_count);
}

static void _cleanup(const char* name) {
	tests_run++;
	tests_passed++;
	printf("%d: %s PASS\n", tests_run, name);
}

static ExecResult exec_sql(Pager* pager, const char* sql) {
	return execute(pager, sql, NULL, NULL);
}

static ExecResult exec_select(Pager* pager, const char* sql, SelectCallback cb, void* ctx) {
	return execute(pager, sql, cb, ctx);
}

/* ---------- setup helpers ---------- */

/*
 * Schema for all tests:
 *   users  (id INTEGER PRIMARY KEY, name VARCHAR(32), age INTEGER NOT NULL)
 *   users_active  ( ...(similar to above), active BOOLEAN)
 *   items  (id INTEGER PRIMARY KEY, label VARCHAR(16))
 *
 * Column indices in users:  id=0  name=1  age=2
 */

static void helper_create_users_table(Pager* pager) {
	ExecResult r = exec_sql(
		pager,
		"CREATE TABLE users "
		"(id INTEGER PRIMARY KEY, name VARCHAR(32), age INTEGER NOT NULL);"
	);
	assert(r.status == EXEC_OK);
}

static void helper_create_users_active_table(Pager* pager) {
	ExecResult r = exec_sql(
		pager,
		"CREATE TABLE users_active "
		"(id INTEGER PRIMARY KEY, name VARCHAR(32), age INTEGER NOT NULL, active BOOLEAN);"
	);
	assert(r.status == EXEC_OK);
}


static void helper_create_items_table(Pager* pager) {
	ExecResult r = exec_sql(
		pager,
		"CREATE TABLE items (id INTEGER PRIMARY KEY, label VARCHAR(16));"
	);
	assert(r.status == EXEC_OK);
}

static void helper_insert_user(Pager* pager, long long id, const char* name, long long age) {
	char sql[256];
	snprintf(
		sql,
		sizeof(sql),
		"INSERT INTO users VALUES (%lld, '%s', %lld);",
		id, name, age
	);
	ExecResult r = exec_sql(pager, sql);
	assert(r.status == EXEC_OK);
}

static void helper_insert_item(Pager* pager, long long id, const char* label) {
	char sql[256];
	snprintf(
		sql,
		sizeof(sql),
		"INSERT INTO items VALUES (%lld, '%s');",
		id, label
	);
	ExecResult r = exec_sql(pager, sql);
	assert(r.status == EXEC_OK);
}

static void helper_insert_user_active(
	Pager* pager,
	long long id,
	const char* name,
	long long age,
	bool is_active
) {
	char sql[256];
	snprintf(
		sql,
		sizeof(sql),
		"INSERT INTO users_active VALUES (%lld, '%s', %lld, %s);",
		id, name, age, is_active ? "TRUE" : "FALSE"
	);
	ExecResult r = exec_sql(pager, sql);
	assert(r.status == EXEC_OK);
}

/* ============================================================
   SERIALIZATION ROUNDTRIP
   ============================================================ */

void test_row_serialize_roundtrip() {
	TableDefinition td = {
		.name         = "users",
		.column_count = 3,
		.columns      = {
			{
				.name = "id",
				.type = COL_INTEGER,
				.max_length = 0,
				.flags = COL_FLAG_PRIMARY_KEY | COL_FLAG_NOT_NULL
			},
			{
				.name = "age",
				.type = COL_INTEGER,
				.max_length = 0,
				.flags = COL_FLAG_NOT_NULL
			},
			{
				.name = "name",
				.type = COL_VARCHAR,
				.max_length = 32,
				.flags = 0
			},
		}
	};

	Value input[3] = {
		{ .type = VAL_INTEGER, .as_integer = 42   },
		{ .type = VAL_INTEGER, .as_integer = 25   },
		{ .type = VAL_STRING,  .as_string  = "alice" },
	};

	uint8_t buf[CELL_SIZE] = {0};
	ExecStatus s = row_serialize(&td, input, buf);
	assert(s == EXEC_OK);

	Value output[3] = {0};
	row_deserialize(&td, buf, output);

	assert(output[0].as_integer == 42);
	assert(output[1].as_integer == 25);
	assert(strncmp(output[2].as_string, "alice", 32) == 0);
	_cleanup(__func__);
}

/* ============================================================
   CREATE
   ============================================================ */

void test_create_happy_path() {
	Pager* p = setup();

	ExecResult r = exec_sql(p, "CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(32));");
	assert(r.status == EXEC_OK);

	/* table is reachable: SELECT returns OK with 0 rows */
	RowAccumulator acc = {0};
	ExecResult r2 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r2.status == EXEC_OK);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_create_duplicate_table() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "CREATE TABLE users (id INTEGER PRIMARY KEY);");
	assert(r.status == EXEC_ERROR_TABLE_EXISTS);

	/* original table untouched */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_create_duplicate_column() {
	Pager* p = setup();

	ExecResult r = exec_sql(p, "CREATE TABLE t (id INTEGER PRIMARY KEY, id VARCHAR(8));");
	// assert(r.status == EXEC_ERROR_DUPLICATE_COLUMN);
	assert(r.status == EXEC_ERROR_PARSE); // erm...

	/* table must not have been created */
	RowAccumulator acc = {0};
	ExecResult r2 = exec_select(p, "SELECT * FROM t;", accumulate, &acc);
	assert(r2.status == EXEC_ERROR_TABLE_NOT_FOUND);

	teardown(p);
	_cleanup(__func__);
}

void test_create_multiple_tables() {
	Pager* p = setup();
	helper_create_items_table(p);
    // dump_page(pager_get_page(p, 0), "after_create_items");
	CatalogEntry const* check2 = catalog_find_entry(p, "items");
	helper_create_users_table(p);
    // dump_page(pager_get_page(p, 0), "after_create_users");
	CatalogEntry const* check1 = catalog_find_entry(p, "users");
    // dump_page(pager_get_page(p, 0), "after_find_users");

	RowAccumulator acc = {0};
	ExecResult r1 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r1.status == EXEC_OK);

	ExecResult r2 = exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(r2.status == EXEC_OK);

	teardown(p);
	_cleanup(__func__);
}


/* ============================================================
   DROP
   ============================================================ */

void test_drop_only_table() {
	Pager* p = setup();
	helper_create_users_table(p);

	ExecResult r = exec_sql(p, "DROP TABLE users;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	ExecResult r2 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r2.status == EXEC_ERROR_TABLE_NOT_FOUND);

	teardown(p);
	_cleanup(__func__);
}

void test_drop_one_of_two_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_create_items_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_item(p, 67, "some-item");

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	exec_select(p, "SELECT * FROM items;", accumulate_verbose, &acc);

	ExecResult r = exec_sql(p, "DROP TABLE users;");
	assert(r.status == EXEC_OK);

	/* users gone */
	acc = (RowAccumulator) {0};
	ExecResult r2 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r2.status == EXEC_ERROR_TABLE_NOT_FOUND);

	/* items still accessible */
	ExecResult r3 = exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(r3.status == EXEC_OK);

	teardown(p);
	_cleanup(__func__);
}

void test_drop_then_add() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_create_items_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_item(p, 67, "some-item");

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	exec_select(p, "SELECT * FROM items;", accumulate_verbose, &acc);

	ExecResult r = exec_sql(p, "DROP TABLE users;");
	assert(r.status == EXEC_OK);

	/* users gone */
	acc = (RowAccumulator) {0};
	ExecResult r2 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r2.status == EXEC_ERROR_TABLE_NOT_FOUND);

	/* items still accessible */
	ExecResult r3 = exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(r3.status == EXEC_OK);

	/* Now add new table */
	helper_create_users_active_table(p);

	ExecResult r4 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r4.status == EXEC_ERROR_TABLE_NOT_FOUND);
	ExecResult r5 = exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(r5.status == EXEC_OK);
	ExecResult r6 = exec_select(p, "SELECT * FROM users_active;", accumulate, &acc);
	assert(r6.status == EXEC_OK);

	teardown(p);
	_cleanup(__func__);
}

void test_drop_nonexistent_table() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DROP TABLE ghosts;");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	/* users untouched */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

/* ============================================================
   INSERT
   ============================================================ */

void test_insert_nonexistent_table() {
	Pager* p = setup();

	ExecResult r = exec_sql(p, "INSERT INTO ghosts VALUES (1, 'x', 10);");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_nonexistent_table_with_other_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "INSERT INTO ghosts VALUES (1, 'x', 10);");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	/* users untouched */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_isolation_one_table() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_isolation_two_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_create_items_table(p);
	helper_insert_item(p, 10, "widget");

	helper_insert_user(p, 1, "alice", 22);

	/* users has the new row */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 1);

	/* items unchanged */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 10);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_column_count_mismatch() {
	Pager* p = setup();
	helper_create_users_table(p);

	/* users has 3 columns; supply 2 */
	ExecResult r = exec_sql(p, "INSERT INTO users VALUES (1, 'alice');");
	assert(r.status == EXEC_ERROR_COLUMN_COUNT_MISMATCH);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_type_mismatch() {
	Pager* p = setup();
	helper_create_users_table(p);

	/* id is INTEGER; supply a string */
	ExecResult r = exec_sql(p, "INSERT INTO users VALUES ('bad', 'alice', 22);");
	assert(r.status == EXEC_ERROR_TYPE_MISMATCH);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_null_into_not_null_column() {
	Pager* p = setup();
	helper_create_users_table(p);

	/* age is NOT NULL */
	ExecResult r = exec_sql(p, "INSERT INTO users VALUES (1, 'alice', NULL);");
	assert(r.status != EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_varchar_too_long() {
	Pager* p = setup();
	helper_create_users_table(p);

	/* name is VARCHAR(32); supply 33 chars */
	ExecResult r = exec_sql(p, "INSERT INTO users VALUES (1, 'aaaaabbbbbcccccdddddeeeeefffff!!!', 22);");
	assert(r.status != EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_duplicate_pk() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "INSERT INTO users VALUES (1, 'bob', 30);");
	assert(r.status == EXEC_ERROR_PK_CONSTRAINT);

	/* only original row present, unchanged */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 1);
	assert(strncmp(acc.rows[0][1].as_string, "alice", 32) == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_insert_then_scan() {
	Pager* p = setup();
	helper_create_users_table(p);

	ExecResult r1 = exec_sql(p, "INSERT INTO users VALUES (1, 'alice', 22);");
	assert(r1.status == EXEC_OK);

	ExecResult r2 = exec_sql(p, "INSERT INTO users VALUES (2, NULL, 30);");
	assert(r2.status == EXEC_OK);

	ExecResult r3 = exec_sql(p, "INSERT INTO users VALUES (3, 'alice', 25);");
	assert(r3.status == EXEC_OK);

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	assert(r.status == EXEC_OK);
	assert(acc.count == 3);
	/* B+ tree returns rows in pk order */
	assert(acc.rows[0][0].as_integer == 1);
	assert(acc.rows[1][0].as_integer == 2);
	assert(acc.rows[2][0].as_integer == 3);

	/* Should also retain the null record */
	assert(acc.rows[1][1].is_null);

	teardown(p);
	_cleanup(__func__);
}

/* ============================================================
   SELECT
   ============================================================ */

void test_select_nonexistent_table() {
	Pager* p = setup();

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM ghosts;", accumulate, &acc);
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_nonexistent_table_with_other_tables() {
	Pager* p = setup();
	helper_create_users_table(p);

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM ghosts;", accumulate, &acc);
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	/* users unaffected */
	ExecResult r2 = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r2.status == EXEC_OK);

	teardown(p);
	_cleanup(__func__);
}

void test_select_where_nonexistent_column() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users WHERE ghost = 1;", accumulate, &acc);
	assert(r.status == EXEC_ERROR_COLUMN_NOT_FOUND);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_where_type_mismatch() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	/* id is INTEGER; compare with string */
	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users WHERE id = 'bad';", accumulate, &acc);
	assert(r.status == EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_where_valid_operators() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);
	helper_insert_user(p, 3, "carol", 25);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE age > 24;", accumulate_verbose, &acc);
	assert(acc.count == 2); /* bob=30, carol=25 */

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE age <= 25;", accumulate_verbose, &acc);
	assert(acc.count == 2); /* alice=22, carol=25 */

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE age != 22;", accumulate_verbose, &acc);
	assert(acc.count == 2); /* bob=30, carol=25 */

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE age >= 25;", accumulate_verbose, &acc);
	assert(acc.count == 2); /* bob=30, carol=25 */

	teardown(p);
	_cleanup(__func__);
}

void test_select_where_invalid_operator() {
	Pager* p = setup();
	helper_create_users_active_table(p);

	/* active is a boolean column, `<` is not supported */
	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users_active WHERE active < 1;", accumulate, &acc);
	assert(r.status != EXEC_OK);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_where_no_match() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users WHERE id = 99;", accumulate, &acc);
	assert(r.status == EXEC_OK);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_empty_table() {
	Pager* p = setup();
	helper_create_users_table(p);

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(r.status == EXEC_OK);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_nonexistent_column_projection() {
	/* distinct path from WHERE column not found: projection happens before the scan */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT ghost FROM users;", accumulate, &acc);
	assert(r.status == EXEC_ERROR_COLUMN_NOT_FOUND);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_select_pk_seek() {
	/* WHERE id = val → cursor_table_find path; must return exactly that row */
	Pager* p = setup();
	helper_create_users_table(p);
	for (long long i = 1; i <= 20; i++) {
		helper_insert_user(p, i, "x", i * 10);
	}

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users WHERE id = 7;", accumulate, &acc);
	assert(r.status == EXEC_OK);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 7);
	assert(acc.rows[0][2].as_integer == 70);

	teardown(p);
	_cleanup(__func__);
}

void test_select_full_scan() {
	/* WHERE on non-pk column → full scan; all matching rows returned */
	Pager* p = setup();
	helper_create_users_table(p);
	for (long long i = 1; i <= 20; i++) {
		helper_insert_user(p, i, "x", i % 2 == 0 ? 100 : 200);
	}

	RowAccumulator acc = {0};
	ExecResult r = exec_select(p, "SELECT * FROM users WHERE age = 100;", accumulate, &acc);
	assert(r.status == EXEC_OK);
	assert(acc.count == 10);

	teardown(p);
	_cleanup(__func__);
}

void test_select_star_vs_projection() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	/* star: all 3 columns */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.col_counts[0] == 3);

	/* single column projection */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT name FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.col_counts[0] == 1);
	assert(strncmp(acc.rows[0][0].as_string, "alice", 32) == 0);

	/* two-column projection */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT id, age FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.col_counts[0] == 2);
	assert(acc.rows[0][0].as_integer == 1);
	assert(acc.rows[0][1].as_integer == 22);

	teardown(p);
	_cleanup(__func__);
}

/* ============================================================
   DELETE
   ============================================================ */

void test_delete_nonexistent_table() {
	Pager* p = setup();

	ExecResult r = exec_sql(p, "DELETE FROM ghosts;");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_nonexistent_table_with_other_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DELETE FROM ghosts;");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	/* users untouched */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_where_nonexistent_column() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE ghost = 1;");
	assert(r.status == EXEC_ERROR_COLUMN_NOT_FOUND);

	/* row untouched */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_isolation_one_table() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE id = 1;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_isolation_two_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_create_items_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_item(p, 10, "widget");

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE id = 1;");
	assert(r.status == EXEC_OK);

	/* users row gone */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	/* items unchanged */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 10);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_where_type_mismatch() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE id = 'bad';");
	assert(r.status == EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_where_valid_operators() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);
	helper_insert_user(p, 3, "carol", 25);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE age > 24;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 1); /* only alice */

	teardown(p);
	_cleanup(__func__);
}

void test_delete_where_invalid_operator() {
	Pager* p = setup();
	helper_create_users_active_table(p);
	helper_insert_user_active(p, 1, "alice", 22, true);

	ExecResult r = exec_sql(p, "DELETE FROM users_active WHERE active < 1;");
	assert(r.status != EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users_active;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_where_no_match() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE id = 99;");
	assert(r.status == EXEC_OK); /* no match is a no-op, not an error */

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_pk_seek() {
	/* WHERE id = val → seek path */
	Pager* p = setup();
	helper_create_users_table(p);
	for (long long i = 1; i <= 10; i++) {
		helper_insert_user(p, i, "x", 20);
	}

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE id = 5;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 9);
	for (int i = 0; i < 9; i++) {
		assert(acc.rows[i][0].as_integer != 5);
	}

	teardown(p);
	_cleanup(__func__);
}

void test_delete_full_scan() {
	/* WHERE on non-pk → full scan; all matching rows deleted */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);
	helper_insert_user(p, 3, "carol", 22);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE age = 22;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 2); /* only bob */

	teardown(p);
	_cleanup(__func__);
}

void test_delete_no_where() {
	/* DELETE FROM t with no WHERE clause deletes all rows */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);

	ExecResult r = exec_sql(p, "DELETE FROM users;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_delete_last_row() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "DELETE FROM users WHERE id = 1;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 0);

	/* table still usable after last-row delete — catches cursor at-end edge case */
	helper_insert_user(p, 2, "bob", 30);
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 2);

	teardown(p);
	_cleanup(__func__);
}

/* ============================================================
   UPDATE
   ============================================================ */

void test_update_nonexistent_table() {
	Pager* p = setup();

	ExecResult r = exec_sql(p, "UPDATE ghosts SET age = 99;");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	teardown(p);
	_cleanup(__func__);
}

void test_update_nonexistent_table_with_other_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE ghosts SET age = 99;");
	assert(r.status == EXEC_ERROR_TABLE_NOT_FOUND);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_update_isolation_one_table() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE id = 1;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][2].as_integer == 99);

	teardown(p);
	_cleanup(__func__);
}

void test_update_isolation_two_tables() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_create_items_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_item(p, 10, "widget");

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE id = 1;");
	assert(r.status == EXEC_OK);

	/* users row updated */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][2].as_integer == 99);

	/* items unchanged */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM items;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 10);
	assert(strncmp(acc.rows[0][1].as_string, "widget", 16) == 0);

	teardown(p);
	_cleanup(__func__);
}

void test_update_set_pk() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET id = 99;");
	assert(r.status == EXEC_ERROR_PK_UPDATE);

	/* row untouched */
	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][0].as_integer == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_update_set_nonexistent_col() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET ghost = 99;");
	assert(r.status == EXEC_ERROR_COLUMN_NOT_FOUND);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);

	teardown(p);
	_cleanup(__func__);
}

void test_update_set_wrong_type() {
	/* upfront validation must catch this before any row is modified */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 'bad';");
	assert(r.status == EXEC_ERROR_SET_CLAUSE_TYPE_MISMATCH);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][2].as_integer == 22); /* age unchanged */

	teardown(p);
	_cleanup(__func__);
}

void test_update_where_nonexistent_column() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE ghost = 1;");
	assert(r.status == EXEC_ERROR_COLUMN_NOT_FOUND);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.rows[0][2].as_integer == 22); /* age unchanged */

	teardown(p);
	_cleanup(__func__);
}

void test_update_where_type_mismatch() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE id = 'bad';");
	assert(r.status == EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.rows[0][2].as_integer == 22);

	teardown(p);
	_cleanup(__func__);
}

void test_update_where_valid_operators() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);
	helper_insert_user(p, 3, "carol", 25);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE age >= 25;");
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	assert(r.status == EXEC_OK);

	/* alice (22) unchanged */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE id = 1;", accumulate, &acc);
	assert(acc.rows[0][2].as_integer == 22);

	/* bob and carol updated */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE id = 2;", accumulate, &acc);
	assert(acc.rows[0][2].as_integer == 99);

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE id = 3;", accumulate, &acc);
	assert(acc.rows[0][2].as_integer == 99);

	teardown(p);
	_cleanup(__func__);
}

void test_update_where_invalid_operator() {
	Pager* p = setup();
	helper_create_users_active_table(p);
	helper_insert_user_active(p, 1, "alice", 22, true);

	ExecResult r = exec_sql(p, "UPDATE users_active SET age = 99 WHERE active < 1;");
	assert(r.status != EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users_active;", accumulate, &acc);
	assert(acc.rows[0][2].as_integer == 22);

	teardown(p);
	_cleanup(__func__);
}

void test_update_where_no_match() {
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE id = 99;");
	assert(r.status == EXEC_OK); /* no match is a no-op, not an error */

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][2].as_integer == 22);

	teardown(p);
	_cleanup(__func__);
}

void test_update_no_where() {
	/* UPDATE t SET col = val with no WHERE updates every row */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 0;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate, &acc);
	assert(acc.count == 2);
	for (int i = 0; i < 2; i++) {
		assert(acc.rows[i][2].as_integer == 0);
	}

	teardown(p);
	_cleanup(__func__);
}

void test_update_pk_seek() {
	/* WHERE id = val → seek path */
	Pager* p = setup();
	helper_create_users_table(p);
	for (long long i = 1; i <= 10; i++) {
		helper_insert_user(p, i, "x", 20);
	}

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE id = 5;");
	assert(r.status == EXEC_OK);

	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE id = 5;", accumulate_verbose, &acc);
	assert(acc.count == 1);
	assert(acc.rows[0][2].as_integer == 99);

	/* adjacent rows untouched */
	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE id = 4;", accumulate_verbose, &acc);
	assert(acc.rows[0][2].as_integer == 20);

	acc = (RowAccumulator){0};
	exec_select(p, "SELECT * FROM users WHERE id = 6;", accumulate_verbose, &acc);
	assert(acc.rows[0][2].as_integer == 20);

	teardown(p);
	_cleanup(__func__);
}

void test_update_one_row() {
	/* full scan; WHERE matches exactly one row */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   30);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE age = 22;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	assert(acc.count == 2);
	assert(acc.rows[0][2].as_integer == 99); /* alice updated */
	assert(acc.rows[1][2].as_integer == 30); /* bob untouched */

	teardown(p);
	_cleanup(__func__);
}

void test_update_multiple_rows() {
	/* full scan; WHERE matches several rows — all must be updated */
	Pager* p = setup();
	helper_create_users_table(p);
	helper_insert_user(p, 1, "alice", 22);
	helper_insert_user(p, 2, "bob",   22);
	helper_insert_user(p, 3, "carol", 30);

	ExecResult r = exec_sql(p, "UPDATE users SET age = 99 WHERE age = 22;");
	assert(r.status == EXEC_OK);

	RowAccumulator acc = {0};
	exec_select(p, "SELECT * FROM users;", accumulate_verbose, &acc);
	assert(acc.count == 3);
	assert(acc.rows[0][2].as_integer == 99); /* alice */
	assert(acc.rows[1][2].as_integer == 99); /* bob */
	assert(acc.rows[2][2].as_integer == 30); /* carol unchanged */

	teardown(p);
	_cleanup(__func__);
}

/* ============================================================
   main
   ============================================================ */

int main() {
	test_row_serialize_roundtrip();

	/* CREATE */
	test_create_happy_path();
	test_create_duplicate_table();
	test_create_duplicate_column();
	test_create_multiple_tables();

	/* DROP */
	test_drop_only_table();
	test_drop_one_of_two_tables();
	test_drop_nonexistent_table();
	test_drop_then_add();

	/* INSERT */
	test_insert_nonexistent_table();
	test_insert_nonexistent_table_with_other_tables();
	test_insert_isolation_one_table();
	test_insert_isolation_two_tables();
	test_insert_column_count_mismatch();
	test_insert_type_mismatch();
	test_insert_null_into_not_null_column();
	test_insert_varchar_too_long();
	test_insert_duplicate_pk();
	test_insert_then_scan();

	/* SELECT */
	test_select_nonexistent_table();
	test_select_nonexistent_table_with_other_tables();
	test_select_where_nonexistent_column();
	test_select_where_type_mismatch();
	test_select_where_valid_operators();
	test_select_where_invalid_operator();
	test_select_where_no_match();
	test_select_empty_table();
	test_select_nonexistent_column_projection();
	test_select_pk_seek();
	test_select_full_scan();
	test_select_star_vs_projection();

	/* DELETE */
	test_delete_nonexistent_table();
	test_delete_nonexistent_table_with_other_tables();
	test_delete_isolation_one_table();
	test_delete_isolation_two_tables();
	test_delete_where_nonexistent_column();
	test_delete_where_type_mismatch();
	test_delete_where_valid_operators();
	test_delete_where_invalid_operator();
	test_delete_where_no_match();
	test_delete_pk_seek();
	test_delete_full_scan();
	test_delete_no_where();
	test_delete_last_row();

	/* UPDATE */
	test_update_nonexistent_table();
	test_update_nonexistent_table_with_other_tables();
	test_update_isolation_one_table();
	test_update_isolation_two_tables();
	test_update_set_pk();
	test_update_set_nonexistent_col();
	test_update_set_wrong_type();
	test_update_where_nonexistent_column();
	test_update_where_type_mismatch();
	test_update_where_valid_operators();
	test_update_where_invalid_operator();
	test_update_where_no_match();
	test_update_no_where();
	test_update_pk_seek();
	test_update_one_row();
	test_update_multiple_rows();

	printf("\n[test_executor] %d / %d tests passed.\n", tests_passed, tests_run);
	return tests_passed == tests_run ? 0 : 1;
}
