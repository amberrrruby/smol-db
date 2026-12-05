#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "../utils.h"
#include "../pager.h"

typedef enum {
	EXEC_OK = 0,
	EXEC_ERROR_TABLE_NOT_FOUND,
	EXEC_ERROR_TYPE_MISMATCH,
	EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH,
	EXEC_ERROR_SET_CLAUSE_TYPE_MISMATCH,
	EXEC_ERROR_VARCHAR_TOO_LONG,
	EXEC_ERROR_NULL_CONSTRAINT,
	EXEC_ERROR_PK_CONSTRAINT,
	EXEC_ERROR_PK_UPDATE,
	EXEC_ERROR_COLUMN_NOT_FOUND,
	EXEC_ERROR_COLUMN_EXISTS,
	EXEC_ERROR_DUPLICATE_COLUMN,
	EXEC_ERROR_COLUMN_COUNT_MISMATCH,
	EXEC_ERROR_TABLE_EXISTS,
	EXEC_ERROR_PARSE,
	EXEC_ERROR_OPERATOR_UNSUPPORTED,
	EXEC_ERROR_INTERNAL,
} ExecStatus;

typedef struct {
	ExecStatus status;
	char* message; // exec_error warned...
} ExecResult;

typedef void (*SelectCallback) (
	Value const* row_values,
	uint8_t column_count,
	void* context
);

ExecStatus row_serialize(
	TableDefinition const* td,
	Value const* values,
	uint8_t out[CELL_SIZE]
);

void row_deserialize(
	TableDefinition const* td,
	uint8_t const row[CELL_SIZE],
	Value* out
);

ExecResult execute(Pager* pager, const char* sql, SelectCallback cb, void* ctx);

void print_row(Value const* row, uint8_t col_count);
void print_row_callback(Value const* row, uint8_t col_count, void* ctx); /* ctx unused; matches SelectCallback */

#endif
