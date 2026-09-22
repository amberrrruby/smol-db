#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "tokenizer.h"

static int tests_run    = 0;
static int tests_passed = 0;

static void _cleanup(const char* name) {
    tests_run++;
    tests_passed++;
    printf("%d: %s PASS\n", tests_run, name);
}

static void _compare_tokens(const Token* actual, const Token* expected) {
    if (actual == NULL && expected == NULL) return;
    assert(actual   != NULL);
    assert(expected != NULL);

    assert(actual->type                    == expected->type);
    assert(actual->literal.starting_char   == expected->literal.starting_char);
    assert(actual->literal.length          == expected->literal.length);
    assert(actual->position.start          == expected->position.start);
    assert(actual->position.end            == expected->position.end);
}

static void _test_tokenize(
    const char*  command,
    const Token* expected,
    size_t       expected_count
) {
	// Function does not own any of the arguments, caller takes care of freeing them if needed.
    TokenArray* array = tokenize(command);
    assert(array != NULL);
    assert(array->count    == expected_count);
    assert(array->capacity >= expected_count);
    for (size_t i = 0; i < expected_count; i++) {
        _compare_tokens(&array->tokens[i], &expected[i]);
    }
    token_array_free(array);
}

/* For full SQL strings: check type sequence only, skip literal pointer math. */
static void _check_types(
    const char*      command,
    const TokenType* expected_types,
    size_t           expected_count
) {
    TokenArray* array = tokenize(command);
    assert(array != NULL);
    assert(array->count == expected_count);
    for (size_t i = 0; i < expected_count; i++) {
        assert(array->tokens[i].type == expected_types[i]);
    }
    token_array_free(array);
}

/* ---- unit tests ---------------------------------------------------------- */

void test_compile(void) {
    TokenArray* array = tokenize("hello");
    assert(array != NULL);
    token_array_free(array);
    _cleanup("test_compile");
}

void test_punctuation(void) {
    const char* cmd = "(,);*";
    Token expected[] = {
        { TOK_LPAREN, { &cmd[0], 1 }, { 0, 0 } },
        { TOK_COMMA,  { &cmd[1], 1 }, { 1, 1 } },
        { TOK_RPAREN, { &cmd[2], 1 }, { 2, 2 } },
        { TOK_SEMI,   { &cmd[3], 1 }, { 3, 3 } },
        { TOK_STAR,   { &cmd[4], 1 }, { 4, 4 } },
        { TOK_EOF,    { &cmd[5], 0 }, { 5, 5 } },
    };
    _test_tokenize(cmd, expected, 6);
    _cleanup("test_punctuation");
}

void test_punctuation_whitespace(void) {
    /* Whitespace skipped; positions still reflect the padded input. */
    const char* cmd = "  (  ,  )  ";
    Token expected[] = {
        { TOK_LPAREN, { &cmd[2],  1 }, { 2,  2  } },
        { TOK_COMMA,  { &cmd[5],  1 }, { 5,  5  } },
        { TOK_RPAREN, { &cmd[8],  1 }, { 8,  8  } },
        { TOK_EOF,    { &cmd[11], 0 }, { 11, 11 } },
    };
    _test_tokenize(cmd, expected, 4);
    _cleanup("test_punctuation_whitespace");
}

void test_operators(void) {
    const char* cmd = "= != < > <= >= < =";
    Token expected[] = {
        { TOK_OP,  { &cmd[0],  1 }, { 0,  0  } },
        { TOK_OP,  { &cmd[2],  2 }, { 2,  3  } },
        { TOK_OP,  { &cmd[5],  1 }, { 5,  5  } },
        { TOK_OP,  { &cmd[7],  1 }, { 7,  7  } },
        { TOK_OP,  { &cmd[9],  2 }, { 9,  10 } },
        { TOK_OP,  { &cmd[12], 2 }, { 12, 13 } },
        { TOK_OP,  { &cmd[15], 1 }, { 15, 15 } }, /* "< =" → two separate tokens */
        { TOK_OP,  { &cmd[17], 1 }, { 17, 17 } },
        { TOK_EOF, { &cmd[18], 0 }, { 18, 18 } },
    };
    _test_tokenize(cmd, expected, 9);
    _cleanup("test_operators");
}

void test_bare_exclamation(void) {
    /* '!' alone is not a valid token — error, then EOF */
    const char* cmd = "!";
    Token expected[] = {
        { TOK_ERROR, { &cmd[0], 1 }, { 0, 0 } },
        { TOK_EOF,   { &cmd[1], 0 }, { 1, 1 } },
    };
    _test_tokenize(cmd, expected, 2);
    _cleanup("test_bare_exclamation");
}

void test_numeric_literals(void) {
    const char* cmd = "42 3.14 0 0.0 100.0";
    Token expected[] = {
        { TOK_INT,  { &cmd[0],  2 }, { 0,  1  } },
        { TOK_REAL, { &cmd[3],  4 }, { 3,  6  } },
        { TOK_INT,  { &cmd[8],  1 }, { 8,  8  } },
        { TOK_REAL, { &cmd[10], 3 }, { 10, 12 } },
        { TOK_REAL, { &cmd[14], 5 }, { 14, 18 } },
        { TOK_EOF,  { &cmd[19], 0 }, { 19, 19 } },
    };
    _test_tokenize(cmd, expected, 6);
    _cleanup("test_numeric_literals");
}

void test_string_literals(void) {
    /* Quotes retained in literal — stripped later by executor. */
    const char* cmd = "'hello' 'world'";
    Token expected[] = {
        { TOK_STRING, { &cmd[0], 7  }, { 0,  6  } },
        { TOK_STRING, { &cmd[8], 7  }, { 8,  14 } },
        { TOK_EOF,    { &cmd[15], 0 }, { 15, 15 } },
    };
    _test_tokenize(cmd, expected, 3);
    _cleanup("test_string_literals");
}

void test_unclosed_string(void) {
    const char* cmd = "'unclosed";
    Token expected[] = {
        { TOK_ERROR, { &cmd[0], 9 }, { 0, 8 } },
        { TOK_EOF,   { &cmd[9], 0 }, { 9, 9 } },
    };
    _test_tokenize(cmd, expected, 2);
    _cleanup("test_unclosed_string");
}

void test_keywords_and_identifiers(void) {
    const char* cmd = "CREATE TABLE users";
    Token expected[] = {
        { TOK_KEYWORD, { &cmd[0],  6 }, { 0,  5  } },
        { TOK_KEYWORD, { &cmd[7],  5 }, { 7,  11 } },
        { TOK_IDENT,   { &cmd[13], 5 }, { 13, 17 } },
        { TOK_EOF,     { &cmd[18], 0 }, { 18, 18 } },
    };
    _test_tokenize(cmd, expected, 4);

    /* Case-insensitive: lowercase produces same type sequence. */
    TokenType types[] = { TOK_KEYWORD, TOK_KEYWORD, TOK_IDENT, TOK_EOF };
    _check_types("create table users", types, 4);

    _cleanup("test_keywords_and_identifiers");
}

void test_identifier_prefix_no_mixup(void) {
    const char* cmd = "CREATED";
    Token expected[] = {
        { TOK_IDENT, { &cmd[0], 7 }, { 0, 6 } },
        { TOK_EOF,   { &cmd[7], 0 }, { 7, 7 } },
    };
    _test_tokenize(cmd, expected, 2);
    _cleanup("test_identifier_prefix_no_mixup");
}


/* ---- full SQL type-sequence tests ---------------------------------------- */

void test_sql_create_table(void) {
    /* CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), age INTEGER NOT NULL) */
    TokenType types[] = {
        TOK_KEYWORD, TOK_KEYWORD, TOK_IDENT,               /* CREATE TABLE users */
        TOK_LPAREN,
        TOK_IDENT, TOK_KEYWORD, TOK_KEYWORD, TOK_KEYWORD,  /* id INTEGER PRIMARY KEY */
        TOK_COMMA,
        TOK_IDENT, TOK_KEYWORD, TOK_LPAREN, TOK_INT, TOK_RPAREN, /* name VARCHAR(64) */
        TOK_COMMA,
        TOK_IDENT, TOK_KEYWORD, TOK_KEYWORD, TOK_KEYWORD,  /* age INTEGER NOT NULL */
        TOK_RPAREN,
        TOK_EOF,
    };
    _check_types(
        "CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), age INTEGER NOT NULL)",
        types, sizeof(types) / sizeof(types[0])
    );
    _cleanup("test_sql_create_table");
}

void test_sql_drop_table(void) {
    TokenType types[] = { TOK_KEYWORD, TOK_KEYWORD, TOK_IDENT, TOK_EOF };
    _check_types("DROP TABLE users", types, 4);
    _cleanup("test_sql_drop_table");
}

void test_sql_insert(void) {
    /* INSERT INTO users VALUES (1, 'alice', 22) */
    TokenType types[] = {
        TOK_KEYWORD, TOK_KEYWORD, TOK_IDENT, TOK_KEYWORD,
        TOK_LPAREN, TOK_INT, TOK_COMMA, TOK_STRING, TOK_COMMA, TOK_INT, TOK_RPAREN,
        TOK_EOF,
    };
    _check_types("INSERT INTO users VALUES (1, 'alice', 22)", types, 12);
    _cleanup("test_sql_insert");
}

void test_sql_select_star(void) {
    /* SELECT * FROM users */
    TokenType types[] = { TOK_KEYWORD, TOK_STAR, TOK_KEYWORD, TOK_IDENT, TOK_EOF };
    _check_types("SELECT * FROM users", types, 5);
    _cleanup("test_sql_select_star");
}

void test_sql_select_where_eq(void) {
    /* SELECT * FROM users WHERE id = 1 */
    TokenType types[] = {
        TOK_KEYWORD, TOK_STAR, TOK_KEYWORD, TOK_IDENT,
        TOK_KEYWORD, TOK_IDENT, TOK_OP, TOK_INT,
        TOK_EOF,
    };
    _check_types("SELECT * FROM users WHERE id = 1", types, 9);
    _cleanup("test_sql_select_where_eq");
}

void test_sql_select_where_gt(void) {
    /* SELECT * FROM users WHERE age > 18 */
    TokenType types[] = {
        TOK_KEYWORD, TOK_STAR, TOK_KEYWORD, TOK_IDENT,
        TOK_KEYWORD, TOK_IDENT, TOK_OP, TOK_INT,
        TOK_EOF,
    };
    _check_types("SELECT * FROM users WHERE age > 18", types, 9);
    _cleanup("test_sql_select_where_gt");
}

void test_sql_delete(void) {
    /* DELETE FROM users WHERE id = 5 */
    TokenType types[] = {
        TOK_KEYWORD, TOK_KEYWORD, TOK_IDENT,
        TOK_KEYWORD, TOK_IDENT, TOK_OP, TOK_INT,
        TOK_EOF,
    };
    _check_types("DELETE FROM users WHERE id = 5", types, 8);
    _cleanup("test_sql_delete");
}

void test_sql_update(void) {
    /* UPDATE users SET age = 23 WHERE id = 1 */
    TokenType types[] = {
        TOK_KEYWORD, TOK_IDENT, TOK_KEYWORD,
        TOK_IDENT, TOK_OP, TOK_INT,
        TOK_KEYWORD, TOK_IDENT, TOK_OP, TOK_INT,
        TOK_EOF,
    };
    _check_types("UPDATE users SET age = 23 WHERE id = 1", types, 11);
    _cleanup("test_sql_update");
}

void test_sql_select_columns(void) {
    /* SELECT name, age FROM users WHERE name != 'bob' */
    TokenType types[] = {
        TOK_KEYWORD, TOK_IDENT, TOK_COMMA, TOK_IDENT,
        TOK_KEYWORD, TOK_IDENT,
        TOK_KEYWORD, TOK_IDENT, TOK_OP, TOK_STRING,
        TOK_EOF,
    };
    _check_types("SELECT name, age FROM users WHERE name != 'bob'", types, 11);
    _cleanup("test_sql_select_columns");
}

void test_sql_select_where_lte(void) {
    /* SELECT * FROM users WHERE age <= 30 */
    TokenType types[] = {
        TOK_KEYWORD, TOK_STAR, TOK_KEYWORD, TOK_IDENT,
        TOK_KEYWORD, TOK_IDENT, TOK_OP, TOK_INT,
        TOK_EOF,
    };
    _check_types("SELECT * FROM users WHERE age <= 30", types, 9);
    _cleanup("test_sql_select_where_lte");
}

/* gcc -std=c11 -Wall -Wextra -Wpedantic -g test_tokenizer.c tokenizer.c -o test_tokenizer */
int main(void) {
    test_compile();
    test_punctuation();
    test_punctuation_whitespace();
    test_operators();
    test_bare_exclamation();
    test_numeric_literals();
    test_string_literals();
    test_unclosed_string();
    test_keywords_and_identifiers();
	test_identifier_prefix_no_mixup();

    test_sql_create_table();
    test_sql_drop_table();
    test_sql_insert();
    test_sql_select_star();
    test_sql_select_where_eq();
    test_sql_select_where_gt();
    test_sql_delete();
    test_sql_update();
    test_sql_select_columns();
    test_sql_select_where_lte();

    printf("\n[test_tokenizer] %d / %d tests passed.\n", tests_passed, tests_run);
    return 0;
}
