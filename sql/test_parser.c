// test_parser.c

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "tokenizer.h"
#include "parser.h"

static int tests_run    = 0;
static int tests_passed = 0;

static void _cleanup(const char* name) {
	tests_run++;
	tests_passed++;
	printf("%d: %s PASS\n", tests_run, name);
}

// All string fields are snprintf'd into fixed arrays in the parser,
// so freeing the TokenArray after parse() is safe.
static ParseResult parse_sql(const char* sql) {
	TokenArray* tokens = tokenize(sql);
	assert(tokens != NULL);
	ParseResult result = parse(tokens);
	token_array_free(tokens);
	return result;
}

static void assert_ok(ParseResult r) {
	if (r.is_error) {
		fprintf(stderr, "  unexpected error: %s\n", r.error.message);
		assert(!r.is_error);
	}
}

static void assert_err(ParseResult r) {
	assert(r.is_error);
	assert(r.error.message[0] != '\0'); // all errors carry a message
}

/* ── CREATE TABLE ─────────────────────────────────────────────────────────── */

void test_create_minimal(void) {
	ParseResult r = parse_sql("CREATE TABLE t (id INTEGER PRIMARY KEY);");
	assert_ok(r);
	assert(r.statement.type == STMT_CREATE_TABLE);
	CreateTableStatement* s = &r.statement.create_table_statement;
	assert(strcmp(s->table_name, "t") == 0);
	assert(s->column_count == 1);
	assert(strcmp(s->columns[0].name, "id") == 0);
	assert(s->columns[0].type == COL_INTEGER);
	assert(s->columns[0].flags & COL_FLAG_PRIMARY_KEY);
	assert(!(s->columns[0].flags & COL_FLAG_NOT_NULL));
	_cleanup("test_create_minimal");
}

void test_create_multi_column(void) {
	// The canonical test case from the roadmap.
	ParseResult r = parse_sql(
		"CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), age INTEGER NOT NULL);"
	);
	assert_ok(r);
	CreateTableStatement* s = &r.statement.create_table_statement;
	assert(strcmp(s->table_name, "users") == 0);
	assert(s->column_count == 3);

	assert(strcmp(s->columns[0].name, "id") == 0);
	assert(s->columns[0].type == COL_INTEGER);
	assert(s->columns[0].flags & COL_FLAG_PRIMARY_KEY);

	assert(strcmp(s->columns[1].name, "name") == 0);
	assert(s->columns[1].type == COL_VARCHAR);
	assert(s->columns[1].max_length == 64);
	assert(!(s->columns[1].flags & COL_FLAG_NOT_NULL));

	assert(strcmp(s->columns[2].name, "age") == 0);
	assert(s->columns[2].type == COL_INTEGER);
	assert(s->columns[2].flags & COL_FLAG_NOT_NULL);
	assert(!(s->columns[2].flags & COL_FLAG_PRIMARY_KEY));
	_cleanup("test_create_multi_column");
}

void test_create_multi_column_name_clash() {
	assert_err(parse_sql("CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), name INTEGER NOT NULL);"));
	_cleanup("test_create_multi_column_name_clash");
}

void test_create_multi_column_almost_name_clash() {
	ParseResult r = parse_sql(
		"CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), namel INTEGER NOT NULL, nam INTEGER);"
	);
	assert_ok(r);
	CreateTableStatement* s = &r.statement.create_table_statement;
	assert(strcmp(s->table_name, "users") == 0);
	assert(s->column_count == 4);

	assert(strcmp(s->columns[0].name, "id") == 0);
	assert(s->columns[0].type == COL_INTEGER);
	assert(s->columns[0].flags & COL_FLAG_PRIMARY_KEY);

	assert(strcmp(s->columns[1].name, "name") == 0);
	assert(s->columns[1].type == COL_VARCHAR);
	assert(s->columns[1].max_length == 64);
	assert(!(s->columns[1].flags & COL_FLAG_NOT_NULL));

	assert(strcmp(s->columns[2].name, "namel") == 0);
	assert(s->columns[2].type == COL_INTEGER);
	assert(s->columns[2].flags & COL_FLAG_NOT_NULL);
	assert(!(s->columns[2].flags & COL_FLAG_PRIMARY_KEY));

	assert(strcmp(s->columns[3].name, "nam") == 0);
	assert(s->columns[3].type == COL_INTEGER);
	assert(!(s->columns[3].flags & COL_FLAG_NOT_NULL));
	_cleanup("test_create_multi_column_almost_name_clash");
}

void test_create_all_column_types(void) {
	ParseResult r = parse_sql(
		"CREATE TABLE types (a INTEGER PRIMARY KEY, b REAL, c VARCHAR(255), d BOOLEAN);"
	);
	assert_ok(r);
	CreateTableStatement* s = &r.statement.create_table_statement;
	assert(s->column_count == 4);
	assert(s->columns[0].type == COL_INTEGER);
	assert(s->columns[1].type == COL_REAL);
	assert(s->columns[2].type == COL_VARCHAR);
	assert(s->columns[2].max_length == 255);
	assert(s->columns[3].type == COL_BOOLEAN);
	_cleanup("test_create_all_column_types");
}

void test_create_varchar_width_boundary(void) {
	// max_length = 1 and max_length = 65535 should both parse
	// Note that length validation (whether it fits the hardcoded 291 bytes) doesn't fall here.
	// The B+-tree will validate it, not our responsibility.
	ParseResult r1 = parse_sql("CREATE TABLE t (id INTEGER PRIMARY KEY, s VARCHAR(1));");
	assert_ok(r1);
	assert(r1.statement.create_table_statement.columns[1].max_length == 1);

	ParseResult r2 = parse_sql("CREATE TABLE t (id INTEGER PRIMARY KEY, s VARCHAR(65535));");
	assert_ok(r2);
	assert(r2.statement.create_table_statement.columns[1].max_length == 65535);

	_cleanup("test_create_varchar_width_boundary");
}

void test_create_error_missing_rparen(void) {
	assert_err(parse_sql("CREATE TABLE t (id INTEGER;"));
	_cleanup("test_create_error_missing_rparen");
}

void test_create_error_unknown_type(void) {
	assert_err(parse_sql("CREATE TABLE t (id BLOB);"));
	_cleanup("test_create_error_unknown_type");
}

void test_create_error_missing_semi(void) {
	assert_err(parse_sql("CREATE TABLE t (id INTEGER)"));
	_cleanup("test_create_error_missing_semi");
}

/* ── DROP TABLE ───────────────────────────────────────────────────────────── */

void test_drop(void) {
	ParseResult r = parse_sql("DROP TABLE users;");
	assert_ok(r);
	assert(r.statement.type == STMT_DROP_TABLE);
	DropTableStatement* s = &r.statement.drop_table_statement;
	assert(strcmp(s->table_name, "users") == 0);
	_cleanup("test_drop");
}

void test_drop_error_missing_name(void) {
	assert_err(parse_sql("DROP TABLE;"));
	_cleanup("test_drop_error_missing_name");
}

void test_drop_error_missing_semi(void) {
	assert_err(parse_sql("DROP TABLE users"));
	_cleanup("test_drop_error_missing_semi");
}

/* ── INSERT ───────────────────────────────────────────────────────────────── */

void test_insert_single_integer(void) {
	ParseResult r = parse_sql("INSERT INTO t VALUES (42);");
	assert_ok(r);
	assert(r.statement.type == STMT_INSERT);
	InsertStatement* s = &r.statement.insert_statement;
	assert(strcmp(s->table_name, "t") == 0);
	assert(s->value_count == 1);
	assert(!s->values[0].is_null);
	assert(s->values[0].as_integer == 42);
	_cleanup("test_insert_single_integer");
}

void test_insert_multi_values(void) {
	ParseResult r = parse_sql("INSERT INTO users VALUES (1, 'alice', 22);");
	assert_ok(r);
	InsertStatement* s = &r.statement.insert_statement;
	assert(strcmp(s->table_name, "users") == 0);
	assert(s->value_count == 3);
	assert(s->values[0].as_integer == 1);
	assert(strcmp(s->values[1].as_string, "alice") == 0);
	assert(s->values[2].as_integer == 22);
	_cleanup("test_insert_multi_values");
}

void test_insert_real(void) {
	ParseResult r = parse_sql("INSERT INTO t VALUES (3.14);");
	assert_ok(r);
	InsertStatement* s = &r.statement.insert_statement;
	assert(s->value_count == 1);
	assert(s->values[0].as_real > 3.13 && s->values[0].as_real < 3.15);
	_cleanup("test_insert_real");
}

void test_insert_negative_integer(void) {
	// Tokenizer emits TOK_OP for '-' then TOK_INT; parser should handle this
	// or the tokenizer emits a signed integer directly — adjust if needed.
	ParseResult r = parse_sql("INSERT INTO t VALUES (-7);");
	assert_ok(r);
	assert(r.statement.insert_statement.values[0].as_integer == -7);
	_cleanup("test_insert_negative_integer");
}

void test_insert_error_missing_rparen(void) {
	assert_err(parse_sql("INSERT INTO t VALUES (1, 2;"));
	_cleanup("test_insert_error_missing_rparen");
}

void test_insert_error_missing_values_keyword(void) {
	assert_err(parse_sql("INSERT INTO t (1, 2);"));
	_cleanup("test_insert_error_missing_values_keyword");
}

/* ── SELECT ───────────────────────────────────────────────────────────────── */

void test_select_star(void) {
	ParseResult r = parse_sql("SELECT * FROM users;");
	assert_ok(r);
	assert(r.statement.type == STMT_SELECT);
	SelectStatement* s = &r.statement.select_statement;
	assert(s->is_star);
	assert(!s->has_where_clause);
	assert(strcmp(s->table_name, "users") == 0);
	_cleanup("test_select_star");
}

void test_select_star_where_eq(void) {
	ParseResult r = parse_sql("SELECT * FROM users WHERE id = 1;");
	assert_ok(r);
	SelectStatement* s = &r.statement.select_statement;
	assert(s->is_star);
	assert(s->has_where_clause);
	assert(strcmp(s->opt_where_clause.column_name, "id") == 0);
	assert(s->opt_where_clause.op == OP_EQ);
	assert(s->opt_where_clause.value.as_integer == 1);
	_cleanup("test_select_star_where_eq");
}

void test_select_named_columns(void) {
	ParseResult r = parse_sql("SELECT name, age FROM users;");
	assert_ok(r);
	SelectStatement* s = &r.statement.select_statement;
	assert(!s->is_star);
	assert(s->column_count == 2);
	assert(strcmp(s->column_names[0], "name") == 0);
	assert(strcmp(s->column_names[1], "age") == 0);
	assert(!s->has_where_clause);
	_cleanup("test_select_named_columns");
}

void test_select_single_column_where(void) {
	ParseResult r = parse_sql("SELECT name FROM users WHERE age > 18;");
	assert_ok(r);
	SelectStatement* s = &r.statement.select_statement;
	assert(!s->is_star);
	assert(s->column_count == 1);
	assert(strcmp(s->column_names[0], "name") == 0);
	assert(s->has_where_clause);
	assert(s->opt_where_clause.op == OP_GT);
	assert(s->opt_where_clause.value.as_integer == 18);
	_cleanup("test_select_single_column_where");
}

void test_select_where_all_operators(void) {
	// One sub-case per operator; all six must round-trip through parse.
	struct { const char* sql; Operator op; } cases[] = {
		{ "SELECT * FROM t WHERE x = 1;",  OP_EQ  },
		{ "SELECT * FROM t WHERE x != 1;", OP_NEQ },
		{ "SELECT * FROM t WHERE x < 1;",  OP_LT  },
		{ "SELECT * FROM t WHERE x > 1;",  OP_GT  },
		{ "SELECT * FROM t WHERE x <= 1;", OP_LTE },
		{ "SELECT * FROM t WHERE x >= 1;", OP_GTE },
	};
	for (int i = 0; i < 6; i++) {
		ParseResult r = parse_sql(cases[i].sql);
		assert_ok(r);
		assert(r.statement.select_statement.opt_where_clause.op == cases[i].op);
	}
	_cleanup("test_select_where_all_operators");
}

void test_select_where_string_value(void) {
	ParseResult r = parse_sql("SELECT * FROM users WHERE name = 'bob';");
	assert_ok(r);
	SelectStatement* s = &r.statement.select_statement;
	assert(s->has_where_clause);
	assert(strcmp(s->opt_where_clause.value.as_string, "bob") == 0);
	_cleanup("test_select_where_string_value");
}

void test_select_error_empty_column_list(void) {
	// Neither * nor any column name — should fail
	assert_err(parse_sql("SELECT FROM users;"));
	_cleanup("test_select_error_empty_column_list");
}

void test_select_error_missing_from(void) {
	assert_err(parse_sql("SELECT * users;"));
	_cleanup("test_select_error_missing_from");
}

/* ── DELETE ───────────────────────────────────────────────────────────────── */

void test_delete_no_where(void) {
	ParseResult r = parse_sql("DELETE FROM users;");
	assert_ok(r);
	assert(r.statement.type == STMT_DELETE);
	DeleteStatement* s = &r.statement.delete_statement;
	assert(strcmp(s->table_name, "users") == 0);
	assert(!s->has_where_clause);
	_cleanup("test_delete_no_where");
}

void test_delete_with_where(void) {
	ParseResult r = parse_sql("DELETE FROM users WHERE id = 5;");
	assert_ok(r);
	DeleteStatement* s = &r.statement.delete_statement;
	assert(s->has_where_clause);
	assert(strcmp(s->opt_where_clause.column_name, "id") == 0);
	assert(s->opt_where_clause.op == OP_EQ);
	assert(s->opt_where_clause.value.as_integer == 5);
	_cleanup("test_delete_with_where");
}

void test_delete_error_missing_from(void) {
	assert_err(parse_sql("DELETE users;"));
	_cleanup("test_delete_error_missing_from");
}

/* ── UPDATE ───────────────────────────────────────────────────────────────── */

void test_update_single_set(void) {
	ParseResult r = parse_sql("UPDATE users SET age = 30;");
	assert_ok(r);
	assert(r.statement.type == STMT_UPDATE);
	UpdateStatement* s = &r.statement.update_statement;
	assert(strcmp(s->table_name, "users") == 0);
	assert(s->set_count == 1);
	assert(strcmp(s->set_targets[0].column_name, "age") == 0);
	assert(s->set_targets[0].value.as_integer == 30);
	assert(!s->has_where_clause);
	_cleanup("test_update_single_set");
}

void test_update_multi_set(void) {
	ParseResult r = parse_sql("UPDATE users SET name = 'bob', age = 25;");
	assert_ok(r);
	UpdateStatement* s = &r.statement.update_statement;
	assert(s->set_count == 2);
	assert(strcmp(s->set_targets[0].column_name, "name") == 0);
	assert(strcmp(s->set_targets[0].value.as_string, "bob") == 0);
	assert(strcmp(s->set_targets[1].column_name, "age") == 0);
	assert(s->set_targets[1].value.as_integer == 25);
	_cleanup("test_update_multi_set");
}

void test_update_with_where(void) {
	ParseResult r = parse_sql("UPDATE users SET age = 25 WHERE id = 1;");
	assert_ok(r);
	UpdateStatement* s = &r.statement.update_statement;
	assert(s->set_count == 1);
	assert(s->has_where_clause);
	assert(strcmp(s->opt_where_clause.column_name, "id") == 0);
	assert(s->opt_where_clause.op == OP_EQ);
	assert(s->opt_where_clause.value.as_integer == 1);
	_cleanup("test_update_with_where");
}

void test_update_error_empty_set(void) {
	// SET with nothing before WHERE — must fail
	assert_err(parse_sql("UPDATE users SET WHERE id = 1;"));
	_cleanup("test_update_error_empty_set");
}

void test_update_error_non_eq_operator(void) {
	// SET only accepts '='; any other operator is a syntax error
	assert_err(parse_sql("UPDATE users SET age > 30;"));
	_cleanup("test_update_error_non_eq_operator");
}

void test_update_error_missing_set(void) {
	assert_err(parse_sql("UPDATE users age = 30;"));
	_cleanup("test_update_error_missing_set");
}

/* ── Dispatch and general errors ──────────────────────────────────────────── */

void test_error_unrecognized_keyword(void) {
	assert_err(parse_sql("TRUNCATE TABLE users;"));
	_cleanup("test_error_unrecognized_keyword");
}

void test_error_empty_input(void) {
	assert_err(parse_sql(";"));
	_cleanup("test_error_empty_input");
}

/* gcc -std=c11 -Wall -Wextra -Wpedantic -g sql/test_parser.c sql/tokenizer.c sql/parser.c utils.c -o sql/test_parser.exe 2> err.txt */

int main(void) {
	test_create_minimal();
	test_create_multi_column();
	test_create_multi_column_name_clash();
	test_create_multi_column_almost_name_clash();
	test_create_all_column_types();
	test_create_varchar_width_boundary();
	test_create_error_missing_rparen();
	test_create_error_unknown_type();
	test_create_error_missing_semi();

	test_drop();
	test_drop_error_missing_name();
	test_drop_error_missing_semi();

	test_insert_single_integer();
	test_insert_multi_values();
	test_insert_real();
	test_insert_negative_integer();
	test_insert_error_missing_rparen();
	test_insert_error_missing_values_keyword();

	test_select_star();
	test_select_star_where_eq();
	test_select_named_columns();
	test_select_single_column_where();
	test_select_where_all_operators();
	test_select_where_string_value();
	test_select_error_empty_column_list();
	test_select_error_missing_from();

	test_delete_no_where();
	test_delete_with_where();
	test_delete_error_missing_from();

	test_update_single_set();
	test_update_multi_set();
	test_update_with_where();
	test_update_error_empty_set();
	test_update_error_non_eq_operator();
	test_update_error_missing_set();

	test_error_unrecognized_keyword();
	test_error_empty_input();

	printf("\n[test_parser] %d / %d tests passed.\n", tests_passed, tests_run);
	return 0;
}
