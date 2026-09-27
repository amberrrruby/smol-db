#ifndef PARSER_H
#define PARSER_H

#include <errno.h>
#include <stdio.h>
#include <stddef.h>   // size_t
#include <string.h>   // memcpy, strncmp, strncasecmp
#include <stdlib.h>   // strtoll, strtod
#include <assert.h>   // assert

#include "../utils.h"

#define MAX_COLS 16
#define MAX_COLUMN_NAME_LENGTH 32
#define MAX_TABLE_NAME_LENGTH 64
#define MAX_ERROR_MESSAGE_LENGTH 128

typedef enum {
	VAL_INTEGER,
	VAL_REAL,
	VAL_STRING,
	VAL_BOOLEAN,
	VAL_NULL
} TypeTag;

typedef enum {
    OP_EQ, OP_NEQ, OP_LT, OP_GT, OP_LTE, OP_GTE
} Operator;


typedef struct {
	char column_name[MAX_COLUMN_NAME_LENGTH];
	Operator op;
	Value value;
} WhereClause;

typedef struct {
	char table_name[MAX_TABLE_NAME_LENGTH];
	uint16_t column_count;
	ColumnDefinition columns[MAX_COLS];
} CreateTableStatement;

typedef struct {
	char table_name[MAX_TABLE_NAME_LENGTH];
} DropTableStatement;

typedef struct {
	char table_name[MAX_TABLE_NAME_LENGTH];
	Value values[MAX_COLS];
	uint8_t value_count;
} InsertStatement;

typedef struct {
	char table_name[MAX_TABLE_NAME_LENGTH];
	bool is_star;
	char column_names[MAX_COLS][MAX_COLUMN_NAME_LENGTH];
	uint8_t column_count;
	WhereClause opt_where_clause;
	bool has_where_clause;
} SelectStatement;

typedef struct {
	char table_name[MAX_TABLE_NAME_LENGTH];
	WhereClause opt_where_clause;
	bool has_where_clause;
} DeleteStatement;


typedef struct {
    char column_name[MAX_COLUMN_NAME_LENGTH];
    Value value;
} SetTarget;

typedef struct {
	char table_name[MAX_TABLE_NAME_LENGTH];
	SetTarget set_targets[MAX_COLS];
	uint8_t set_count;
	WhereClause opt_where_clause;
	bool has_where_clause;
} UpdateStatement;


typedef enum {
    STMT_CREATE_TABLE,
    STMT_DROP_TABLE,
    STMT_INSERT,
    STMT_SELECT,
    STMT_DELETE,
    STMT_UPDATE
} StatementTag;

typedef struct {
	StatementTag type;
	union {
		CreateTableStatement create_table_statement;
		DropTableStatement drop_table_statement;
		InsertStatement insert_statement;
		SelectStatement select_statement;
		DeleteStatement delete_statement;
		UpdateStatement update_statement;
	};
} Statement;

typedef struct {
	char message[MAX_ERROR_MESSAGE_LENGTH];
	Range position;
} ParseError;

typedef struct {
	Statement statement;
	ParseError error;
	bool is_error;
} ParseResult;

ParseResult parse(TokenArray const* tokens);

#endif
