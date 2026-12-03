#include "executor.h"
#include "parser.h"
#include "tokenizer.h"
#include "../btree.h"
#include "../cursor.h"

static void print_value(Value const* v) {
	// fprintf(stderr, "v->type: %d; VAL_STRING: %d\n", v->type, VAL_STRING);
	switch (v->type) {
		case VAL_INTEGER:
			printf("%lld", (long long) v->as_integer);
			break;
		case VAL_REAL:
			printf("%g", v->as_real);
			break;
		case VAL_STRING:
			printf("%s", v->as_string);
			break;
		case VAL_BOOLEAN:
			printf("%s", v->as_integer ? "TRUE" : "FALSE");
			break;
		case VAL_NULL:
			printf("NULL");
			break;
		default:
			printf("?");
			break;
	}
}

// values[0] is the pk, values[i] maps to td->columns[i]
// is_null? bit: here we fit it into a byte, and because big endian and convenience we simply check if first bit is 1
// Another caveat: because of the hardcoded check in B+-tree logic, first column don't have that bit.
ExecStatus row_serialize(
	TableDefinition const* td,
	Value const* values,
	uint8_t out[CELL_SIZE]
) {
	size_t current_size = 0;
	for (uint16_t i = 0; i < td->column_count; i++) {
		Value const* value_i = &values[i];
		ColumnDefinition const* column_i = &(td->columns[i]);
		uint8_t* out_i = out + current_size;

		if (value_i->is_null) {
			if (column_i->flags & COL_FLAG_NOT_NULL) {
				return EXEC_ERROR_NULL_CONSTRAINT;
			}
			// Because current_size increment depends on type, happy path is done below instead.
		}

		switch (column_i->type) {
			case COL_INTEGER:
				if (!value_i->is_null && value_i->type != VAL_INTEGER) { return EXEC_ERROR_TYPE_MISMATCH; }
				if (i != 0) { // Only check here because first column is hardcoded to be an integer.
					*out_i = value_i->is_null ? 1 : 0;
					out_i++; // move past null flag byte
				} else {
					assert(value_i->is_null == false); // Someone downstream should've handled this.
				}
				memcpy(
					out_i,
					&(value_i->as_integer),
					INTEGER_SIZE
				);
				current_size += INTEGER_SIZE + (i != 0 ? 1 : 0); // you have to add because out_i is recalculated each time!
				break;
			case COL_REAL:
				if (!value_i->is_null && value_i->type != VAL_REAL) { return EXEC_ERROR_TYPE_MISMATCH; }
				*out_i = value_i->is_null ? 1 : 0;
				out_i++; // move past null flag byte
				memcpy(
					out_i,
					&(value_i->as_real),
					REAL_SIZE
				);
				current_size += REAL_SIZE + 1;
				break;
			case COL_BOOLEAN:
				if (!value_i->is_null && value_i->type != VAL_BOOLEAN) { return EXEC_ERROR_TYPE_MISMATCH; }
				*out_i = value_i->is_null ? 1 : 0;
				out_i++; // move past null flag byte
				memcpy(
					out_i,
					&(value_i->as_boolean),
					BOOLEAN_SIZE
				);
				current_size += BOOLEAN_SIZE + 1;
				break;
			case COL_VARCHAR:
				if (!value_i->is_null && value_i->type != VAL_STRING) { return EXEC_ERROR_TYPE_MISMATCH; }
				*out_i = value_i->is_null ? 1 : 0;
				out_i++; // move past null flag byte
				memset(out_i, 0, column_i->max_length);
				memcpy(
					out_i,
					&(value_i->as_string),
					strnlen_compat(
						value_i->as_string,
						column_i->max_length
					)
				);
				current_size += column_i->max_length + 1;
				break;
		}
	}
	return EXEC_OK;
}

// caller provides Value[td->column_count]
void row_deserialize(
	TableDefinition const* td,
	uint8_t const row[CELL_SIZE],
	Value* out
) {
	size_t current_size = 0;
	for (uint16_t i = 0; i < td->column_count; i++) {
		Value* value_i = &out[i];
		uint8_t const* src_i = row + current_size;
		ColumnDefinition const* column_i = &(td->columns[i]);

		// Null checking, throw as assert failures if anything goes wrong here
		// First column caveat: execute_create forced first column to have COL_FLAG_NOT_NULL, but there's no flag for the first column due to hardcode.
		if (i != 0) { assert((column_i->flags & COL_FLAG_NOT_NULL) == 0 || *src_i == 0); }
		else { assert((column_i->flags & COL_FLAG_NOT_NULL) == 1); }

		switch (column_i->type) {
			case COL_INTEGER:
				if (i != 0 && *src_i == 1) {
					value_i->is_null = true;
					src_i++;
					value_i->type = VAL_NULL;
				} else {
					value_i->is_null = false;
					src_i += i != 0; // Skipping i=0 due to B+-tree hardcode
					memcpy(
						&(value_i->as_integer),
						src_i,
						INTEGER_SIZE
					);
					value_i->type = VAL_INTEGER;
				}
				current_size += INTEGER_SIZE + (i != 0 ? 1 : 0); // Same here...
				break;
			case COL_REAL:
				if (*src_i == 1) {
					value_i->is_null = true;
					src_i++;
					value_i->type = VAL_NULL;
				} else {
					value_i->is_null = false;
					src_i++;
					memcpy(
						&(value_i->as_real),
						src_i,
						REAL_SIZE
					);
					value_i->type = VAL_REAL;
				}
				current_size += REAL_SIZE + 1;
				break;
			case COL_BOOLEAN:
				if (*src_i == 1) {
					value_i->is_null = true;
					src_i++;
					value_i->type = VAL_NULL;
				} else {
					value_i->is_null = false;
					src_i++;
					memcpy(
						&(value_i->as_boolean),
						src_i,
						BOOLEAN_SIZE
					);
					value_i->type = VAL_BOOLEAN;
				}
				current_size += BOOLEAN_SIZE + 1;
				break;
			case COL_VARCHAR:
				if (*src_i == 1) {
					value_i->is_null = true;
					src_i++;
					value_i->type = VAL_NULL;
				} else {
					value_i->is_null = false;
					src_i++;
					memcpy(
						&(value_i->as_string),
						src_i,
						column_i->max_length
					);
					value_i->as_string[column_i->max_length] = '\0';
					value_i->type = VAL_STRING;
				}
				current_size += column_i->max_length + 1;
				break;
		}
	}
}

static bool check_value_type(
	Value const* value,
	ColumnDefinition const* cd,
	ExecStatus* status
) {
	if (value->is_null) {
		if (cd->flags & COL_FLAG_NOT_NULL) {
			*status = EXEC_ERROR_NULL_CONSTRAINT;
			return false;
		}
		return true;
	}
	// Then we do the happy path, since the unhandled are just type mismatches.
	if (
		(cd->type == COL_INTEGER && value->type == VAL_INTEGER)
		|| (cd->type == COL_REAL && value->type == VAL_REAL)
		|| (cd->type == COL_BOOLEAN && value->type == VAL_BOOLEAN)
	) {
		*status = EXEC_OK;
		return true;
	} else if (cd->type == COL_VARCHAR && value->type == VAL_STRING) {
		// fprintf(stderr, "strlen(value->as_string): %d\n", strlen(value->as_string));
		// fprintf(stderr, "cd->max_length: %d\n", cd->max_length);
		if (cd->max_length < strlen(value->as_string)) {
			*status = EXEC_ERROR_VARCHAR_TOO_LONG;
			return false;
		}
		*status = EXEC_OK;
		return true;
	}
	*status = EXEC_ERROR_TYPE_MISMATCH;
	return false;
}

static bool column_type_matches_value_type(ColumnType col_type, TypeTag val_type) {
	switch (col_type) {
		case COL_INTEGER: return val_type == VAL_INTEGER;
		case COL_REAL:    return val_type == VAL_REAL;
		case COL_BOOLEAN: return val_type == VAL_BOOLEAN;
		case COL_VARCHAR: return val_type == VAL_STRING;
	}
	return false;
}

static ExecResult exec_ok() { return (ExecResult) { .status = EXEC_OK }; }

static char* exec_status_message(ExecStatus s) {
	switch (s) {
		case EXEC_ERROR_TABLE_NOT_FOUND:       return "table not found";
		case EXEC_ERROR_TYPE_MISMATCH:         return "type mismatch";
		case EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH: return "type mismatch in where";
		case EXEC_ERROR_SET_CLAUSE_TYPE_MISMATCH: return "type mismatch in set";
		case EXEC_ERROR_VARCHAR_TOO_LONG:      return "varchar provided exceeds schema";
		case EXEC_ERROR_NULL_CONSTRAINT:       return "null value given for a non-null column";
		case EXEC_ERROR_PK_CONSTRAINT:         return "primary key constraint"; // same here
		case EXEC_ERROR_PK_UPDATE:             return "tried to update a primary key column";
		case EXEC_ERROR_COLUMN_NOT_FOUND:      return "column not found";
		case EXEC_ERROR_COLUMN_EXISTS:         return "a column with the name existed";
		case EXEC_ERROR_DUPLICATE_COLUMN:      return "tried to create column with a same name";
		case EXEC_ERROR_COLUMN_COUNT_MISMATCH: return "column counts don't match";
		case EXEC_ERROR_TABLE_EXISTS:          return "a table with the name existed";
		case EXEC_ERROR_PARSE:                 return "parsing error";
		case EXEC_ERROR_OPERATOR_UNSUPPORTED:  return "operator not supported for given types";
		case EXEC_ERROR_INTERNAL:              return "uh-oh, internal error";
		default:                               return "uh-oh, unknown error";
	}
}

static ExecResult exec_error(ExecStatus status) {
	ExecResult result = { .status = status };
	result.message = exec_status_message(status);
	return result;
}

static bool find_first_column_index_of_name(
	TableDefinition const* td,
	const char* name,
	uint8_t* result
) {
	uint8_t index = 0;
	while (index < td->column_count) {
		if (!strcmp(td->columns[index].name, name)) {
			*result = index;
			return true;
		}
		// !!!!!!! TODO: make sure above is fine, strings always null terminated
		index++;
	}
	return false;
}

static bool resolve_columns(
	TableDefinition const* td,
	SelectStatement const* statement,
	uint8_t column_indices[MAX_COLS],
	uint8_t* out_count,
	ExecResult* result
) {
	if (statement->is_star) {
		for (uint8_t i = 0; i < td->column_count; i++) {
			column_indices[i] = i;
		}
		*out_count = td->column_count;
		result->status = EXEC_OK;
		return true;
	}
	for (int i = 0; i < statement->column_count; i++) {
		uint8_t index;
		if (!find_first_column_index_of_name(
			td,
			statement->column_names[i],
			&index
		)) {
			result->status = EXEC_ERROR_COLUMN_NOT_FOUND;
			return false;
		}
		column_indices[i] = index;
	}
	*out_count = statement->column_count;
	result->status = EXEC_OK;
	return true;
}

static bool where_clause_is_valid(
	Value const* wc_value,
	TableDefinition const* td,
	uint8_t column_index
) {
	return column_type_matches_value_type(
		td->columns[column_index].type,
		wc_value->type
	);
}

static bool eval_where(
	WhereClause const* wc,
	Value const* row_values,
	TableDefinition const* td,
	ExecResult* result
) {
	if (!wc) { return true; }
	uint8_t column_index;
	if (!find_first_column_index_of_name(
		td,
		wc->column_name,
		&column_index
	)) { return false; }

	Value const* row_val = &row_values[column_index];
	Value const* wc_val  = &wc->value;

	// both must be same type; if not, return false (type mismatch in predicate)
	if (row_val->type != wc_val->type) {
		*result = exec_error(EXEC_ERROR_TYPE_MISMATCH);
		return false;
	}

	switch (row_val->type) {
		case VAL_INTEGER: {
			int64_t a = row_val->as_integer, b = wc_val->as_integer;
			switch (wc->op) {
				case OP_EQ:  return a == b;
				case OP_NEQ: return a != b;
				case OP_LT:  return a <  b;
				case OP_GT:  return a >  b;
				case OP_LTE: return a <= b;
				case OP_GTE: return a >= b;
			}
		}
		case VAL_REAL: {
			double a = row_val->as_real, b = wc_val->as_real;
			switch (wc->op) {
				case OP_EQ:  return a == b;
				case OP_NEQ: return a != b;
				case OP_LT:  return a <  b;
				case OP_GT:  return a >  b;
				case OP_LTE: return a <= b;
				case OP_GTE: return a >= b;
			}
		}
		case VAL_STRING: {
			int cmp_result = strncmp(
				row_val->as_string,
				wc_val->as_string,
				CELL_SIZE // from `Value` definition at utils.h
			);
			switch (wc->op) {
				case OP_EQ:  return cmp_result == 0;
				case OP_NEQ: return cmp_result != 0;
				case OP_LT:  return cmp_result <  0;
				case OP_GT:  return cmp_result >  0;
				case OP_LTE: return cmp_result <= 0;
				case OP_GTE: return cmp_result >= 0;
				default:
					*result = exec_error(EXEC_ERROR_OPERATOR_UNSUPPORTED);
					return false;
			}
		}
		case VAL_BOOLEAN: {
			bool a = row_val->as_boolean, b = wc_val->as_boolean;
			switch (wc->op) {
				case OP_EQ:  return a == b;
				case OP_NEQ: return a != b;
				default:
					*result = exec_error(EXEC_ERROR_OPERATOR_UNSUPPORTED);
					return false;
			}
		}
		case VAL_NULL: return false; // NULL comparisons always false
		// default: return false; // shouldn't get here, all are matched
	}
}

static ExecResult execute_create(
	Pager* pager,
	CreateTableStatement const* statement
) {
	if (catalog_find_entry(pager, statement->table_name)) {
		return exec_error(EXEC_ERROR_TABLE_EXISTS);
	}

	assert(statement->column_count < MAX_COLS);
	TableDefinition td;
	strncpy(td.name, statement->table_name, MAX_TABLE_NAME_LENGTH);
	td.column_count = statement->column_count;
	memcpy(td.columns, statement->columns, sizeof(ColumnDefinition) * statement->column_count);

	// Force: id column (first column) to be non-null
	td.columns[0].flags |= COL_FLAG_NOT_NULL;

	BTree* btree = table_create(pager, &td);
	table_close(btree);
	return exec_ok();
}

static ExecResult execute_drop(
	Pager* pager,
	DropTableStatement const* statement
) {
	CatalogEntry* ce = catalog_find_entry(pager, statement->table_name);
	if (!ce) {
		return exec_error(EXEC_ERROR_TABLE_NOT_FOUND);
	}

	TableDefinition* td = &(ce->td);
	BTree* btree = table_open(pager, td);
	table_drop(btree);
	return exec_ok();
}

static ExecResult execute_insert(
	Pager* pager,
	InsertStatement const* statement
) {
	// 1. catalog_find_entry → NULL → EXEC_ERROR_TABLE_NOT_FOUND
	CatalogEntry const* ce = catalog_find_entry(pager, statement->table_name);
	if (!ce) {
		return exec_error(EXEC_ERROR_TABLE_NOT_FOUND);
	}
	TableDefinition const* td = &(ce->td);

	// 2. val_count == td->column_count → else EXEC_ERROR_COLUMN_COUNT_MISMATCH
	if (statement->value_count != td->column_count) {
		return exec_error(EXEC_ERROR_COLUMN_COUNT_MISMATCH);
	}

	// 3. type-check each value against schema column
	// 4. NOT NULL check on each column
	ExecStatus status;
	for (uint8_t i = 0; i < statement->value_count; i++) {
		// TODO: tighter check on first column to make sure it's a valid type
		if (!check_value_type(
			&statement->values[i],
			&td->columns[i],
			&status
		)) {
			return exec_error(status);
		}
	}

	BTree* btree = table_open(pager, td);
	IdType key = statement->values[0].as_integer;
	// 5. pk uniqueness: cursor_table_find, not at end → EXEC_ERROR_PK_CONSTRAINT
	Cursor* c = cursor_table_find(btree, key);
	if (!cursor_at_end(c)) {
		cursor_close(c);
		table_close(btree);
		return exec_error(EXEC_ERROR_PK_CONSTRAINT);
	}
	
	// 6. row_serialize
	uint8_t out[CELL_SIZE];
	status = row_serialize(td, statement->values, out);
	if (status != EXEC_OK) {
		fprintf(stderr, "here?\n");
		return exec_error(status);
	}

	// 7. cursor_insert
	cursor_insert(c, out); // insert at the cursor's location!

	// 8. cursor_close, table_close
	cursor_close(c);
	table_close(btree);
	return exec_ok();
}

static ExecResult execute_select(
	Pager* pager,
	SelectStatement const* statement,
	SelectCallback callback,
	void* context
) {
	// 1. get the table
	CatalogEntry const* ce = catalog_find_entry(pager, statement->table_name);
	if (!ce) {
		return exec_error(EXEC_ERROR_TABLE_NOT_FOUND);
	}
	TableDefinition const* td = &(ce->td);
	ExecResult result = exec_ok();
	
	// 2. resolve columns
	uint8_t column_indices[MAX_COLS];
	uint8_t column_count;
	if (!resolve_columns(
		td,
		statement,
		column_indices,
		&column_count,
		&result
	)) {
		return result;
	}
	
	// 3. choose cursor
	BTree* btree = table_open(pager, td);
	Cursor* c = NULL;
	WhereClause const* wc = &(statement->opt_where_clause);
	uint8_t where_mapped_column_index; // temporary solution since there's only one where in this subset of SQL...
	if (statement->has_where_clause) {
		if (!find_first_column_index_of_name(td, wc->column_name, &where_mapped_column_index)) {
			result = exec_error(EXEC_ERROR_COLUMN_NOT_FOUND);
			goto cleanup;
		}
		if (!where_clause_is_valid(&(wc->value), td, where_mapped_column_index)) {
			result = exec_error(EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH);
			goto cleanup;
		}
	}

	// "find one thing" case optimization (as opposed to scan)
	bool is_pk_eq_seek = false;
	if (statement->has_where_clause && wc->op == OP_EQ) {
		if (td->columns[where_mapped_column_index].flags & COL_FLAG_PRIMARY_KEY) {
			is_pk_eq_seek = true;
			Value const* value = &(wc->value);
			assert(value->type == VAL_INTEGER); // if fails, it's my implementation error
			c = cursor_table_find(btree, value->as_integer);
		} else {
			c = cursor_table_start(btree);
		}
	} else {
		c = cursor_table_start(btree);
	}
	
	// 4. scan
	Value row_values[MAX_COLS] = { 0 }; // grr
	Value projected[MAX_COLS] = { 0 };
	if (is_pk_eq_seek) {
		if (!cursor_at_end(c)) {
			row_deserialize(td, (uint8_t*) cursor_get_row(c), row_values);
			for (uint8_t i = 0; i < column_count; i++) {
				projected[i] = row_values[column_indices[i]];
			}
			callback(projected, column_count, context);
		}
	} else {
		while (!cursor_at_end(c)) {
			debug_cursor("start of not pk branch", c);
			row_deserialize(td, (uint8_t*) cursor_get_row(c), row_values);
			if (
				!statement->has_where_clause
				|| eval_where(wc, row_values, td, &result)
			) {
				for (uint8_t i = 0; i < column_count; i++) {
					projected[i] = row_values[column_indices[i]];
				}
				callback(projected, column_count, context);
			}
			if (result.status != EXEC_OK) { goto cleanup; }
			cursor_advance(c);
			debug_cursor("moved", c);
		}
	}

	// 5. cleanup
cleanup:
	if (c) { cursor_close(c); }
	table_close(btree);
	return result;
}

static ExecResult execute_delete(
	Pager* pager,
	DeleteStatement const* statement
) {
	// 1. get the table
	CatalogEntry const* ce = catalog_find_entry(pager, statement->table_name);
	if (!ce) {
		return exec_error(EXEC_ERROR_TABLE_NOT_FOUND);
	}
	TableDefinition const* td = &(ce->td);
	ExecResult result = exec_ok();

	// 2. choose cursor
	BTree* btree = table_open(pager, td);
	Cursor* c = NULL;
	WhereClause const* wc = &(statement->opt_where_clause);
	uint8_t where_mapped_column_index; // temporary solution since there's only one where in this subset of SQL...
	if (statement->has_where_clause) {
		if (!find_first_column_index_of_name(td, wc->column_name, &where_mapped_column_index)) {
			result = exec_error(EXEC_ERROR_COLUMN_NOT_FOUND);
			goto cleanup;
		}
		if (!where_clause_is_valid(&(wc->value), td, where_mapped_column_index)) {
			result = exec_error(EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH);
			goto cleanup;
		}
	}

	// "find one thing" case optimization (as opposed to scan)
	bool is_pk_eq_seek = false;
	if (statement->has_where_clause && wc->op == OP_EQ) {
		if (td->columns[where_mapped_column_index].flags & COL_FLAG_PRIMARY_KEY) {
			is_pk_eq_seek = true;
			Value const* value = &(wc->value);
			assert(value->type == VAL_INTEGER); // if fails, it's my implementation error
			c = cursor_table_find(btree, value->as_integer);
		} else {
			c = cursor_table_start(btree);
		}
	} else {
		c = cursor_table_start(btree);
	}
	
	// 3. scan
	Value row_values[MAX_COLS];
	if (is_pk_eq_seek) {
		if (!cursor_at_end(c)) { cursor_delete(c); }
	} else {
		while (!cursor_at_end(c)) {
			row_deserialize(td, (uint8_t*) cursor_get_row(c), row_values);
			if (
				!statement->has_where_clause
				|| eval_where(wc, row_values, td, &result)
			) {
				cursor_delete(c);
			} else {
				cursor_advance(c);
			}
			if (result.status != EXEC_OK) { goto cleanup; }
		}
	}

	// 4. cleanup
cleanup:
	if (c) { cursor_close(c); }
	table_close(btree);
	return result;
}

static ExecResult execute_update(
	Pager* pager,
	UpdateStatement const* statement
) {
	// 1. get the table
	CatalogEntry const* ce = catalog_find_entry(pager, statement->table_name);
	if (!ce) {
		return exec_error(EXEC_ERROR_TABLE_NOT_FOUND);
	}
	TableDefinition const* td = &(ce->td);
	ExecResult result = exec_ok();

	// 1.1 type check set targets against the schema
	for (uint8_t i = 0; i < statement->set_count; i++) {
		uint8_t column_index;
		if (!find_first_column_index_of_name(
			td,
			statement->set_targets[i].column_name,
			&column_index
		)) {
			return exec_error(EXEC_ERROR_COLUMN_NOT_FOUND); // also can be checked earlier
		}
		if (td->columns[column_index].flags & COL_FLAG_PRIMARY_KEY) {
			return exec_error(EXEC_ERROR_PK_UPDATE);
		}

		if (!column_type_matches_value_type(
			td->columns[column_index].type,
			statement->set_targets[i].value.type
		)) {
			return exec_error(EXEC_ERROR_SET_CLAUSE_TYPE_MISMATCH);
		}
	}

	// 2. choose cursor
	BTree* btree = table_open(pager, td);
	Cursor* c = NULL;
	WhereClause const* wc = &(statement->opt_where_clause);
	uint8_t where_mapped_column_index; // temporary solution since there's only one where in this subset of SQL...
	if (statement->has_where_clause) {
		if (!find_first_column_index_of_name(td, wc->column_name, &where_mapped_column_index)) {
			result = exec_error(EXEC_ERROR_COLUMN_NOT_FOUND);
			goto cleanup;
		}
		if (!where_clause_is_valid(&(wc->value), td, where_mapped_column_index)) {
			result = exec_error(EXEC_ERROR_WHERE_CLAUSE_TYPE_MISMATCH);
			goto cleanup;
		}
	}

	// "find one thing" case optimization (as opposed to scan)
	bool is_pk_eq_seek = false;
	if (statement->has_where_clause && wc->op == OP_EQ) {
		if (td->columns[where_mapped_column_index].flags & COL_FLAG_PRIMARY_KEY) {
			is_pk_eq_seek = true;
			Value const* value = &(wc->value);
			assert(value->type == VAL_INTEGER); // if fails, it's my implementation error
			c = cursor_table_find(btree, value->as_integer);
		} else {
			c = cursor_table_start(btree);
		}
	} else {
		c = cursor_table_start(btree);
	}
	debug_cursor("aft. picked cursor", c);
	
	// 3. scan
	Value row_values[MAX_COLS] = { 0 };
	if (is_pk_eq_seek) {
		if (!cursor_at_end(c)) {
			row_deserialize(td, (uint8_t*) cursor_get_row(c), row_values);
			for (uint8_t i = 0; i < statement->set_count; i++) {
				uint8_t column_index;
				assert(find_first_column_index_of_name(
					td,
					statement->set_targets[i].column_name,
					&column_index
				)); // should always be true now after 1.1's check
				row_values[column_index] = statement->set_targets[i].value;
			}
			uint8_t new_row_bytes[CELL_SIZE] = { 0 };
			ExecStatus s = row_serialize(td, row_values, new_row_bytes);
			if (s != EXEC_OK) {
				result = exec_error(s);
				goto cleanup;
			}
			cursor_delete(c);
			cursor_insert(c, new_row_bytes);
		}
	} else {
		while (!cursor_at_end(c)) {
			debug_cursor("start of not pk branch", c);
			row_deserialize(td, (uint8_t*) cursor_get_row(c), row_values);
			bool not_skip = !statement->has_where_clause;
			fprintf(stderr, "\nnot_skip (1st check) = %s\n", not_skip ? "True" : "False");
			if (!not_skip) {
				not_skip |= eval_where(wc, row_values, td, &result);
				fprintf(stderr, "not_skip (2nd check) = %s\n", not_skip ? "True" : "False");
			}
			// if (
			// 	!statement->has_where_clause
			// 	|| eval_where(wc, row_values, td, &result)
			// ) {
			if (not_skip) {
				for (uint8_t i = 0; i < statement->set_count; i++) {
					uint8_t column_index;
					assert(find_first_column_index_of_name(
						td,
						statement->set_targets[i].column_name,
						&column_index
					));
					row_values[column_index] = statement->set_targets[i].value;
				}

				fprintf(stderr, "debugging row values: \n");
				for (uint16_t i = 0; i < td->column_count; i++) {
					print_value(&row_values[i]);
				}
				fprintf(stderr, "\n");

				uint8_t new_row_bytes[CELL_SIZE] = { 0 };
				ExecStatus s = row_serialize(td, row_values, new_row_bytes);
				if (s != EXEC_OK) {
					result = exec_error(s);
					goto cleanup;
				}
				cursor_delete(c);
				cursor_insert(c, new_row_bytes);
			} else {
				cursor_advance(c);
			}
			debug_cursor("moved", c);
			if (result.status != EXEC_OK) { goto cleanup; }
		}
	}

	// 4. cleanup
cleanup:
	if (c) { cursor_close(c); }
	table_close(btree);
	return result;
}

ExecResult execute(Pager* pager, const char* sql, SelectCallback cb, void* ctx) {
	TokenArray* tokens = tokenize(sql);
	ParseResult pr = parse(tokens);
	if (pr.is_error) {
		// surface parse errors as exec errors for test convenience
		puts("(I'm trapped with no flexible printing...)");
		fprintf(
			stderr,
			"%zu to %zu: %s\n",
			pr.error.position.start,
			pr.error.position.end,
			pr.error.message
		);
		return exec_error(EXEC_ERROR_PARSE);
	}
	ExecResult result;
	switch (pr.statement.type) {
		case STMT_CREATE_TABLE:
			result = execute_create(pager, &pr.statement.create_table_statement);
			break;
		case STMT_DROP_TABLE:
			result = execute_drop(pager, &pr.statement.drop_table_statement);
			break;
		case STMT_INSERT:
			result = execute_insert(pager, &pr.statement.insert_statement);
			break;
		case STMT_SELECT:
			result = execute_select(pager, &pr.statement.select_statement, cb, ctx);
			break;
		case STMT_DELETE:
			result = execute_delete(pager, &pr.statement.delete_statement);
			break;
		case STMT_UPDATE:
			result = execute_update(pager, &pr.statement.update_statement);
			break;
		default:
			// shouldn't get here
			result = exec_error(EXEC_ERROR_INTERNAL);
	}
	token_array_free(tokens);
	return result;
}

/**
 * Printing methods.
 */

void print_row(Value const* row, uint8_t col_count) {
	for (uint8_t i = 0; i < col_count; i++) {
		if (i > 0) { printf(" | "); }
		print_value(&row[i]);
	}
	printf("\n");
	fflush(stdout);
}

void print_row_callback(Value const* row, uint8_t col_count, void* ctx) {
	(void) ctx;
	print_row(row, col_count);
}
