#ifndef UTILS_H
#define UTILS_H

#include <assert.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <unistd.h>
#include <fcntl.h>

#define MAX_COLS 16 // just any other sane value
#define MAX_COLUMN_NAME_LENGTH 32
#define MAX_TABLE_NAME_LENGTH 64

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
#define TABLE_NOT_FOUND_SENTINEL UINT32_MAX

#define COL_FLAG_NOT_NULL    (1 << 0)
#define COL_FLAG_PRIMARY_KEY (1 << 1)

// typedef struct Pager Pager;
typedef struct BTree BTree;
typedef uint8_t Page;
typedef int64_t IdType;

typedef struct {
	size_t start;
	size_t end;
} Range; // INCLUSIVE!

typedef struct {
	const char* starting_char;
	size_t length;
} StringRange;

typedef struct {
	const char* chars;
	const size_t len;
} String;

typedef enum {
	TOK_KEYWORD, TOK_IDENT, TOK_INT, TOK_REAL, TOK_STRING,
	TOK_LPAREN, TOK_RPAREN, TOK_COMMA, TOK_SEMI, TOK_STAR,
	TOK_OP, TOK_EOF, TOK_ERROR,
} TokenType;

typedef struct {
	TokenType type;
	StringRange literal;
	Range position; // for error messages
} Token;

typedef struct {
	Token* tokens;
	size_t count;
	size_t capacity;
} TokenArray;

typedef enum { COL_INTEGER, COL_REAL, COL_BOOLEAN, COL_VARCHAR } ColumnType;

#define INTEGER_SIZE sizeof(int64_t)
#define REAL_SIZE sizeof(double)
#define BOOLEAN_SIZE sizeof(uint8_t)

typedef struct __attribute__((packed)) {
	char name[MAX_COLUMN_NAME_LENGTH];
	ColumnType type;
	uint16_t max_length;
	uint8_t flags;
} ColumnDefinition;

typedef struct __attribute__((packed)) {
	char name[MAX_TABLE_NAME_LENGTH];
	uint16_t column_count;
	ColumnDefinition columns[MAX_COLS];
} TableDefinition;

typedef struct __attribute__((packed)) {
	TableDefinition td; // td lives on the page, here
	uint32_t root_page_num;
} CatalogEntry;

#define CATALOG_ENTRY_SIZE sizeof(CatalogEntry)
// INCORRECT: 64 + 2 + (32 + 1 + 2 + 1) * 16 + 4 = 646
#define CATALOG_PAGE_MAX_ENTRY_COUNT 5
// #define CATALOG_PAGE_MAX_ENTRY_COUNT \
//     ((PAGE_SIZE - CATALOG_HEADER_SIZE) / sizeof(CatalogEntry))
// INCORRECT:
// #define CATALOG_PAGE_MAX_ENTRY_COUNT 6
// 4096 - (1+4+8 + 8+4+4+1) / 646 = 6 R 220

typedef enum {
	VAL_INTEGER,
	VAL_REAL,
	VAL_STRING,
	VAL_BOOLEAN,
	VAL_NULL // wait why do we have two ways of describing something null?
} TypeTag;

typedef struct {
	TypeTag type;
	union {
		int64_t as_integer;
		double as_real;
		char as_string[CELL_SIZE - 1]; // for convenience, avoids lifetime issues...
		uint8_t as_boolean;
	};
	bool is_null;
} Value;

void fatal(const char* msg);
int strncasecmp_compat(const char* a, const char* b, size_t n);
ssize_t pread_compat(int fd, void* buf, size_t count, off_t offset);
ssize_t pwrite_compat(int fd, const void* buf, size_t count, off_t offset);
size_t strnlen_compat(const char *s, size_t maxlen);
const char* token_type_name(TokenType type);
void dump_page(Page* page, const char* state_label);

#endif
