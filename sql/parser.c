#include "parser.h"

#define EXPECT_TYPE(token, parser, type, err) \
    token = expect_type_and_advance(parser, type, &err); \
    if (!token) { return (ParseResult) { .error = err, .is_error = true }; }

#define EXPECT_KEYWORD(token, parser, keyword, err) \
    token = expect_keyword_and_advance(parser, keyword, &err); \
    if (!token) { return (ParseResult) { .error = err, .is_error = true }; }

#define EXPECT_COLUMN_TYPE(parser, out_type, out_max_length, err) \
    ok = expect_column_type_and_advance(parser, &err, &out_type, &out_max_length); \
    if (!ok) { return (ParseResult) { .error = err, .is_error = true }; }

#define EXPECT_VALUE_TYPE(token, parser, err) \
	token = expect_value_type_and_advance(parser, &err); \
    if (!token) { return (ParseResult) { .error = err, .is_error = true }; }

typedef struct {
	TokenArray const* token_array;
	size_t current;
} Parser;


static bool parse_u16(const StringRange s, uint16_t* out) {
	if (out == NULL || s.starting_char == NULL || s.length == 0) { return false; }

	uint32_t value = 0;

	for (size_t i = 0; i < s.length; i++) {
		char c = s.starting_char[i];
		if (c < '0' || c > '9') { return false; }
		uint32_t digit = (uint32_t) (c - '0');
		if (value > (UINT16_MAX - digit) / 10) { return false; }
		value = value * 10 + digit;
	}

	*out = (uint16_t) value;
	return true;
}

static bool parse_i64(const StringRange s, int64_t *out) {
	char buffer[64];
	if (s.length == 0 || s.length >= sizeof(buffer)) { return false; }

	memcpy(buffer, s.starting_char, s.length);
	buffer[s.length] = '\0';
	errno = 0;

	char *end;
	long long value = strtoll(buffer, &end, 10);

	if (errno == ERANGE || end != buffer + s.length) { return false; }

	*out = (int64_t) value;
	return true;
}

static bool parse_double(StringRange s, double *out) {
	char buffer[128];

	if (s.length == 0 || s.length >= sizeof(buffer)) { return false; }

	memcpy(buffer, s.starting_char, s.length);
	buffer[s.length] = '\0';

	errno = 0;

	char *end;
	double value = strtod(buffer, &end);

	if (errno == ERANGE || end != buffer + s.length) { return false; }

	*out = value;
	return true;
}

static bool parse_boolean(StringRange s, uint8_t *out) {
	if (!strncmp(s.starting_char, "TRUE", s.length)) {
		*out = 1; return true;
	} else if (!strncmp(s.starting_char, "FALSE", s.length)) {
		*out = 0; return true;
	}
	return false;
}

static Operator parse_operator(StringRange s) {
	if (s.length == 2 && !strncmp(s.starting_char, "!=", s.length)) {
		return OP_NEQ;
	} else if (s.length == 2 && !strncmp(s.starting_char, "<=", s.length)) {
		return OP_LTE;
	} else if (s.length == 2 && !strncmp(s.starting_char, ">=", s.length)) {
		return OP_GTE;
	} else if (s.length == 1 && !strncmp(s.starting_char, "=", s.length)) {
		return OP_EQ;
	} else if (s.length == 1 && !strncmp(s.starting_char, "<", s.length)) {
		return OP_LT;
	} else if (s.length == 1 && !strncmp(s.starting_char, ">", s.length)) {
		return OP_GT;
	}
	fatal("[parse operator] found a TOK_OP with literal not matched with the 6 expected\n");
}

static Value parse_value(Token const* token) {
	Value value;
	bool is_negative_for_int = false;
	switch (token->type) {
		case TOK_INT: {
			int64_t result;
			if (!parse_i64(token->literal, &result)) {
				fatal("failed to parse i64 of a TOK_INT token\n");
			}
			value.type = VAL_INTEGER;
			value.as_integer = is_negative_for_int ? -result : result;
			value.is_null = false;
			return value;
		}
		case TOK_REAL: {
			double result;
			if (!parse_double(token->literal, &result)) {
				fatal("failed to parse double of a TOK_REAL token\n");
			}
			value.type = VAL_REAL;
			value.as_real = result;
			value.is_null = false;
			return value;
		}
		case TOK_STRING: {
			memcpy(
				value.as_string,
				token->literal.starting_char + 1,
				(token->literal.length - 2) * sizeof(char)
			); // -2 for the opening and closing braces
			value.type = VAL_STRING;
			value.as_string[token->literal.length - 2] = '\0';
			value.is_null = false;
			return value;
		}
		case TOK_KEYWORD: {
			StringRange literal = token->literal;
			if (strncasecmp_compat(
				literal.starting_char,
				"NULL",
				literal.length
			) == 0) { // since parser hasn't advanced
				value.type = VAL_NULL;
				value.is_null = true;
				return value;
			}
			uint8_t result;
			if (parse_boolean(token->literal, &result)) {
				value.type = VAL_BOOLEAN;
				value.as_boolean = result;
				value.is_null = false;
				return value;
			}
		}
		default:
			fatal("got token with type other than the 5 expected value types\n");
	}
}

static Token const* peek(Parser* parser) {
	assert(parser->current < parser->token_array->count); // TODO: crash?
	return &parser->token_array->tokens[parser->current];
}

static void advance(Parser* parser) {
	parser->current++;
}

static bool check(Parser* parser, TokenType type) {
	return peek(parser)->type == type;
}

static bool match_keyword(Parser* parser, const char* keyword) {
	StringRange const* literal = &(peek(parser)->literal); // ptr to avoid copying
	return check(parser, TOK_KEYWORD) && strncasecmp_compat(
		literal->starting_char,
		keyword,
		literal->length
	) == 0;
}
// checks TOK_KEYWORD + literal

static Token const* expect_type_and_advance(Parser* parser, TokenType type, ParseError* err) {
	Token const* token = peek(parser);
	if (token->type != type) {
		snprintf(
			err->message,
			MAX_ERROR_MESSAGE_LENGTH,
			"expected token of type %s, got %s",
			token_type_name(type),
			token_type_name(token->type)
		);
		err->position = token->position;
		return NULL;
	}
	advance(parser);
	return token;
}

static Token const* expect_keyword_and_advance(Parser* parser, const char* keyword, ParseError* err) {
	Token const* token = peek(parser);
	if (!match_keyword(parser, keyword)) {
		snprintf(
			err->message,
			MAX_ERROR_MESSAGE_LENGTH,
			"expected keyword %s, got %.*s",
			keyword,
			(int) token->literal.length, token->literal.starting_char
		);
		err->position = token->position;
		return NULL;
	}
	advance(parser);
	return token;
}

// NOTE: "multi-return" pattern to handle `VARCHAR(<u16>)` case, which involves multiple tokens
static bool expect_column_type_and_advance(
	Parser* parser,
	ParseError* err,
	ColumnType* out_type,
	uint16_t* out_max_length
) {
	Token const* token = peek(parser);
	Token const* _temp; // placeholder
	if (match_keyword(parser, "INTEGER")) { *out_type = COL_INTEGER; *out_max_length = 0; advance(parser); return true; }
	if (match_keyword(parser, "REAL"))    { *out_type = COL_REAL;    *out_max_length = 0; advance(parser); return true; }
	if (match_keyword(parser, "BOOLEAN")) { *out_type = COL_BOOLEAN; *out_max_length = 0; advance(parser); return true; }
	if (match_keyword(parser, "VARCHAR")) {
		advance(parser);
		_temp = expect_type_and_advance(parser, TOK_LPAREN, err);
		if (!_temp) { return false; }
		Token const* varchar_length_token = expect_type_and_advance(parser, TOK_INT, err);
		if (!varchar_length_token) { return false; }
		uint16_t length_value;
		if (!parse_u16(
			varchar_length_token->literal,
			&length_value
		)) {
			snprintf(
				err->message,
				MAX_ERROR_MESSAGE_LENGTH,
				"invalid u16 value: %.*s",
				(int) varchar_length_token->literal.length,
				varchar_length_token->literal.starting_char
			);
			err->position = token->position;
			return false;
		}
		*out_type = COL_VARCHAR;
		*out_max_length = length_value;
		_temp = expect_type_and_advance(parser, TOK_RPAREN, err);
		if (!_temp) { return false; }
		return true;
	}
	snprintf(
		err->message,
		MAX_ERROR_MESSAGE_LENGTH,
		"expected column type but got '%.*s'",
		(int) token->literal.length,
		token->literal.starting_char
	);
	err->position = token->position;
	return false;
}

static Token const* expect_value_type_and_advance(
	Parser* parser,
	ParseError* err
) {
	Token const* token = peek(parser);
	if (
		check(parser, TOK_INT)
		|| check(parser, TOK_REAL)
		|| check(parser, TOK_STRING)
		|| match_keyword(parser, "TRUE")
		|| match_keyword(parser, "FALSE")
		|| match_keyword(parser, "NULL")
	) {
		advance(parser);
		return token;
	}
	snprintf(
		err->message,
		MAX_ERROR_MESSAGE_LENGTH,
		"expected a value type token, got %s",
		token_type_name(token->type)
	);
	err->position = token->position;
	return NULL;
}


ParseResult parse_create_statement(Parser* parser) {
	ParseError error = { 0 };
	Token const* _temp; // use for placeholders
	Token const* table_name_token;
	Token const* column_i_name_token;
	bool ok;
	ColumnType current_column_type;
	uint16_t current_column_max_length;

	// First token verified by dispatch
	EXPECT_KEYWORD(_temp, parser, "CREATE", error);
	EXPECT_KEYWORD(_temp,  parser, "TABLE",  error);
	EXPECT_TYPE(table_name_token, parser, TOK_IDENT, error);
	EXPECT_TYPE(_temp, parser, TOK_LPAREN, error);

	CreateTableStatement cts;
	snprintf(
		cts.table_name,
		MAX_TABLE_NAME_LENGTH,
		"%.*s",
		(int) table_name_token->literal.length,
		table_name_token->literal.starting_char
	);
	cts.column_count = 0;
	bool primary_key_column_declared = false;
	while (cts.column_count < MAX_COLS && !check(parser, TOK_RPAREN)) {
		ColumnDefinition* col = &cts.columns[cts.column_count];

		if (cts.column_count > 0) {
			EXPECT_TYPE(_temp, parser, TOK_COMMA, error);
		}

		EXPECT_TYPE(column_i_name_token, parser, TOK_IDENT, error);
		if (column_i_name_token->literal.length >= MAX_COLUMN_NAME_LENGTH) {
			snprintf(
				error.message,
				MAX_ERROR_MESSAGE_LENGTH,
				"unsupported column name length (too long)"
			);
			error.position = column_i_name_token->position;
			return (ParseResult) { .error = error, .is_error = true };
		}

		// Check for duplicate column names
		for (uint16_t i = 0; i < cts.column_count; i++) {
			if (
				strlen(cts.columns[i].name) == column_i_name_token->literal.length
				&& strncmp(
				cts.columns[i].name,
				column_i_name_token->literal.starting_char,
				column_i_name_token->literal.length
			) == 0) {
				snprintf(
					error.message,
					MAX_ERROR_MESSAGE_LENGTH,
					"column name already existed: %s",
					column_i_name_token->literal.starting_char
				);
				error.position = column_i_name_token->position;
				return (ParseResult) { .error = error, .is_error = true };
			}
		}

		snprintf(
			col->name,
			MAX_COLUMN_NAME_LENGTH,
			"%.*s",
			(int) column_i_name_token->literal.length,
			column_i_name_token->literal.starting_char
		);

		EXPECT_COLUMN_TYPE(parser, current_column_type, current_column_max_length, error);
		col->type = current_column_type;
		col->max_length = current_column_max_length;

		// parse optional constraints: NOT NULL, PRIMARY KEY
		col->flags = 0;
		while (
			match_keyword(parser, "NOT")
			|| match_keyword(parser, "PRIMARY")
		) {
			if (match_keyword(parser, "NOT")) {
				advance(parser);
				EXPECT_KEYWORD(_temp, parser, "NULL", error);
				col->flags |= COL_FLAG_NOT_NULL;
			}
			else if (match_keyword(parser, "PRIMARY")) {
				if (primary_key_column_declared) {
					snprintf(
						error.message,
						MAX_ERROR_MESSAGE_LENGTH,
						"declared more than one primary key columns"
					);
					error.position = column_i_name_token->position;
					return (ParseResult) { .error = error, .is_error = true };
				}
				if (cts.column_count != 0) {
					snprintf(
						error.message,
						MAX_ERROR_MESSAGE_LENGTH,
						"primary key is not in column 0, disagrees with hardcoded behaviour"
					);
					error.position = column_i_name_token->position;
					return (ParseResult) { .error = error, .is_error = true };
				}
				primary_key_column_declared = true;
				if (current_column_type != COL_INTEGER) {
					snprintf(
						error.message,
						MAX_ERROR_MESSAGE_LENGTH,
						"primary key is not of type integer, disagrees with hardcoded behaviour"
					);
					error.position = column_i_name_token->position;
					return (ParseResult) { .error = error, .is_error = true };
				}
				advance(parser);
				EXPECT_KEYWORD(_temp, parser, "KEY", error);
				col->flags |= COL_FLAG_PRIMARY_KEY;
			}
		}
		if (cts.column_count == 0
			&& !primary_key_column_declared) {
			snprintf(
				error.message,
				MAX_ERROR_MESSAGE_LENGTH,
				"primary key not declared in column 0, disagrees with hardcoded behaviour"
			);
			error.position = column_i_name_token->position;
			return (ParseResult) { .error = error, .is_error = true };
		}
		cts.column_count++;
	}

	EXPECT_TYPE(_temp, parser, TOK_RPAREN, error);
	EXPECT_TYPE(_temp, parser, TOK_SEMI, error);

	return (ParseResult) {
		.statement = {
			STMT_CREATE_TABLE,
			{ .create_table_statement = cts }
		},
		.is_error = false
	};
}

ParseResult parse_drop_statement(Parser* parser) {
	ParseError error = { 0 };
	Token const* _temp; // use for placeholders
	Token const* table_name_token;

	// First token verified by dispatch
	EXPECT_KEYWORD(_temp, parser, "DROP", error);
	EXPECT_KEYWORD(_temp, parser, "TABLE",  error);
	EXPECT_TYPE(table_name_token, parser, TOK_IDENT, error);
	EXPECT_TYPE(_temp, parser, TOK_SEMI, error);
	DropTableStatement dts;
	snprintf(
		dts.table_name,
		MAX_TABLE_NAME_LENGTH,
		"%.*s",
		(int) table_name_token->literal.length,
		table_name_token->literal.starting_char
	);
	return (ParseResult) {
		.statement = {
			STMT_DROP_TABLE,
			{ .drop_table_statement = dts }
		},
		.is_error = false
	};
}

ParseResult parse_insert_statement(Parser* parser) {
	ParseError error = { 0 };
	Token const* _temp; // use for placeholders
	Token const* table_name_token;
	Token const* column_i_value_token;

	// First token verified by dispatch
	EXPECT_KEYWORD(_temp, parser, "INSERT", error);
	EXPECT_KEYWORD(_temp, parser, "INTO", error);
	EXPECT_TYPE(table_name_token, parser, TOK_IDENT, error);
	EXPECT_KEYWORD(_temp, parser, "VALUES", error);
	EXPECT_TYPE(_temp, parser, TOK_LPAREN, error);

	InsertStatement statement;
	if (table_name_token->literal.length >= MAX_TABLE_NAME_LENGTH) {
		snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "unsupported table name length (too long)");
		error.position = table_name_token->position;
		return (ParseResult){ .error = error, .is_error = true };
	}
	snprintf(
		statement.table_name,
		MAX_TABLE_NAME_LENGTH,
		"%.*s",
		(int) table_name_token->literal.length,
		table_name_token->literal.starting_char
	);
	statement.value_count = 0;
	while (statement.value_count < MAX_COLS && !check(parser, TOK_RPAREN)) {
		Value* value = &statement.values[statement.value_count];

		if (statement.value_count > 0) {
			EXPECT_TYPE(_temp, parser, TOK_COMMA, error);
		}

		EXPECT_VALUE_TYPE(column_i_value_token, parser, error);
		*value = parse_value(column_i_value_token);
		statement.value_count++;
	}
	if (statement.value_count >= MAX_COLS && !check(parser, TOK_RPAREN)) {
		snprintf(
			error.message,
			MAX_ERROR_MESSAGE_LENGTH,
			"specified too many values, maximum is %u",
			MAX_COLS
		);
		error.position = peek(parser)->position;
		return (ParseResult) { .error = error, .is_error = true };
	}

	EXPECT_TYPE(_temp, parser, TOK_RPAREN, error);
	EXPECT_TYPE(_temp, parser, TOK_SEMI, error);

	return (ParseResult) {
		.statement = {
			STMT_INSERT,
			{ .insert_statement = statement }
		},
		.is_error = false
	};
}

ParseResult parse_select_statement(Parser* parser) {
	ParseError error = { 0 };
	Token const* _temp; // use for placeholders
	Token const* table_name_token;
	Token const* column_name_token;
	Token const* operator_token;
	Token const* value_token;
	SelectStatement statement;
	statement.has_where_clause = false;
	statement.is_star = false;

	// First token verified by dispatch
	EXPECT_KEYWORD(_temp, parser, "SELECT", error);

	if (check(parser, TOK_STAR)) {
		// Verified, just pass
		_temp = expect_type_and_advance(parser, TOK_STAR, &error);
		statement.is_star = true;
	} else {
		int number_columns = 0;
		while (number_columns < MAX_COLS && !match_keyword(parser, "FROM")) {
			if (number_columns > 0) {
				EXPECT_TYPE(_temp, parser, TOK_COMMA, error);
			}
			EXPECT_TYPE(column_name_token, parser, TOK_IDENT, error);
			// NOTE: if name too long, for sure it's not in the table, so reject before a prefix of it is taken which would allow a long supposedly invalid name.
			if (column_name_token->literal.length >= MAX_COLUMN_NAME_LENGTH) {
				snprintf(
					error.message,
					MAX_ERROR_MESSAGE_LENGTH,
					"column name does not exist"
				);
				error.position = column_name_token->position;
				return (ParseResult) { .error = error, .is_error = true };
			}
			snprintf(
				statement.column_names[number_columns],
				MAX_COLUMN_NAME_LENGTH,
				"%.*s",
				(int) column_name_token->literal.length,
				column_name_token->literal.starting_char
			);
			number_columns++;
		}
		if (number_columns >= MAX_COLS) {
			snprintf(
				error.message,
				MAX_ERROR_MESSAGE_LENGTH,
				"specified too many columns, maximum is %u",
				MAX_COLS
			);
			// TODO: might consider advancing a bit more to get a better `.position` e.g. highlighting from the comma to further
			error.position = peek(parser)->position;
			return (ParseResult) { .error = error, .is_error = true };
		}
		else if (number_columns == 0) {
			snprintf(
				error.message,
				MAX_ERROR_MESSAGE_LENGTH,
				"expected column name or `*`"
			);
			error.position = peek(parser)->position;
			return (ParseResult) { .error = error, .is_error = true };
		}
		statement.column_count = number_columns;
	}

	EXPECT_KEYWORD(_temp, parser, "FROM", error);
	EXPECT_TYPE(table_name_token, parser, TOK_IDENT, error);
	if (table_name_token->literal.length >= MAX_TABLE_NAME_LENGTH) {
		snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "column name does not exist (too long)");
		error.position = table_name_token->position;
		return (ParseResult){ .error = error, .is_error = true };
	}
	snprintf(
		statement.table_name,
		MAX_TABLE_NAME_LENGTH,
		"%.*s",
		(int) table_name_token->literal.length,
		table_name_token->literal.starting_char
	);
	if (match_keyword(parser, "WHERE")) {
		statement.has_where_clause = true;
		advance(parser);
		WhereClause* wc = &statement.opt_where_clause;
		EXPECT_TYPE(column_name_token, parser, TOK_IDENT, error);
		if (column_name_token->literal.length >= MAX_COLUMN_NAME_LENGTH) {
			snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "column name does not exist (too long)");
			error.position = column_name_token->position;
			return (ParseResult){ .error = error, .is_error = true };
		}
		snprintf(
			wc->column_name,
			MAX_COLUMN_NAME_LENGTH,
			"%.*s",
			(int) column_name_token->literal.length,
			column_name_token->literal.starting_char
		);
		EXPECT_TYPE(operator_token, parser, TOK_OP, error);
		wc->op = parse_operator(operator_token->literal);
		EXPECT_VALUE_TYPE(value_token, parser, error);
		wc->value = parse_value(value_token);
	}

	EXPECT_TYPE(_temp, parser, TOK_SEMI, error);

	return (ParseResult) {
		.statement = {
			STMT_SELECT,
			{ .select_statement = statement }
		},
		.is_error = false
	};
}

ParseResult parse_delete_statement(Parser* parser) {
	ParseError error = { 0 };
	Token const* _temp; // use for placeholders
	Token const* table_name_token;
	Token const* column_name_token;
	Token const* operator_token;
	Token const* value_token;
	DeleteStatement statement;
	statement.has_where_clause = false;

	// First token verified by dispatch
	EXPECT_KEYWORD(_temp, parser, "DELETE", error);
	EXPECT_KEYWORD(_temp, parser, "FROM", error);
	EXPECT_TYPE(table_name_token, parser, TOK_IDENT, error);
	if (table_name_token->literal.length >= MAX_TABLE_NAME_LENGTH) {
		snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "table name too long");
		error.position = table_name_token->position;
		return (ParseResult){ .error = error, .is_error = true };
	}
	snprintf(
		statement.table_name,
		MAX_TABLE_NAME_LENGTH,
		"%.*s",
		(int) table_name_token->literal.length,
		table_name_token->literal.starting_char
	);

	// NOTE:Copied over from select, check bindings. Don't refactor yet, will do after everything compiles
	if (match_keyword(parser, "WHERE")) {
		statement.has_where_clause = true;
		advance(parser);
		WhereClause* wc = &statement.opt_where_clause;
		EXPECT_TYPE(column_name_token, parser, TOK_IDENT, error);
		if (column_name_token->literal.length >= MAX_COLUMN_NAME_LENGTH) {
			snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "column name does not exist (too long)");
			error.position = column_name_token->position;
			return (ParseResult){ .error = error, .is_error = true };
		}
		snprintf(
			wc->column_name,
			MAX_COLUMN_NAME_LENGTH,
			"%.*s",
			(int) column_name_token->literal.length,
			column_name_token->literal.starting_char
		);
		EXPECT_TYPE(operator_token, parser, TOK_OP, error);
		wc->op = parse_operator(operator_token->literal);
		EXPECT_VALUE_TYPE(value_token, parser, error);
		wc->value = parse_value(value_token);
	}

	EXPECT_TYPE(_temp, parser, TOK_SEMI, error);

	return (ParseResult) {
		.statement = {
			STMT_DELETE,
			{ .delete_statement = statement }
		},
		.is_error = false
	};
}

ParseResult parse_update_statement(Parser* parser) {
	ParseError error = { 0 };
	Token const* _temp; // use for placeholders
	Token const* table_name_token;
	Token const* column_name_token;
	Token const* operator_token;
	Token const* value_token;
	UpdateStatement statement;
	statement.has_where_clause = false;

	// First token verified by dispatch
	EXPECT_KEYWORD(_temp, parser, "UPDATE", error);
	EXPECT_TYPE(table_name_token, parser, TOK_IDENT, error);
	if (table_name_token->literal.length >= MAX_TABLE_NAME_LENGTH) {
		snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "table name too long");
		error.position = table_name_token->position;
		return (ParseResult){ .error = error, .is_error = true };
	}
	snprintf(
		statement.table_name,
		MAX_TABLE_NAME_LENGTH,
		"%.*s",
		(int) table_name_token->literal.length,
		table_name_token->literal.starting_char
	);

	EXPECT_KEYWORD(_temp, parser, "SET", error);

	uint8_t set_count = 0;
	while (
		set_count < MAX_COLS
		&& !match_keyword(parser, "WHERE")
		&& !check(parser, TOK_SEMI)
	) {
		SetTarget* target = &statement.set_targets[set_count];
		if (set_count > 0) {
			EXPECT_TYPE(_temp, parser, TOK_COMMA, error);
		}

		EXPECT_TYPE(column_name_token, parser, TOK_IDENT, error);
		if (column_name_token->literal.length >= MAX_COLUMN_NAME_LENGTH) {
			snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "column name does not exist (too long)");
			error.position = column_name_token->position;
			return (ParseResult){ .error = error, .is_error = true };
		}
		snprintf(
			target->column_name,
			MAX_COLUMN_NAME_LENGTH,
			"%.*s",
			(int) column_name_token->literal.length,
			column_name_token->literal.starting_char
		);

		EXPECT_TYPE(_temp, parser, TOK_OP, error);
		if (parse_operator(_temp->literal) != OP_EQ) {
			snprintf(
				error.message,
				MAX_ERROR_MESSAGE_LENGTH,
				"expected operator ="
			);
			error.position = _temp->position;
			return (ParseResult){ .error = error, .is_error = true };
		}

		EXPECT_VALUE_TYPE(value_token, parser, error);
		target->value = parse_value(value_token);

		set_count++;
	}
	if (set_count == 0) {
		snprintf(
			error.message,
			MAX_ERROR_MESSAGE_LENGTH,
			"SET clause requires at least 1 assignment, got none"
		);
		error.position = peek(parser)->position;
		return (ParseResult) { .error = error, .is_error = true };
	} else if (
		set_count >= MAX_COLS
		&& !match_keyword(parser, "WHERE")
		&& !check(parser, TOK_SEMI)
	) {
		snprintf(
			error.message,
			MAX_ERROR_MESSAGE_LENGTH,
			"specified too many columns, maximum is %u",
			MAX_COLS
		);
		error.position = peek(parser)->position;
		return (ParseResult) { .error = error, .is_error = true };
	}
	statement.set_count = set_count;

	if (match_keyword(parser, "WHERE")) {
		statement.has_where_clause = true;
		advance(parser);
		WhereClause* wc = &statement.opt_where_clause;
		EXPECT_TYPE(column_name_token, parser, TOK_IDENT, error);
		if (column_name_token->literal.length >= MAX_COLUMN_NAME_LENGTH) {
			snprintf(error.message, MAX_ERROR_MESSAGE_LENGTH, "column name does not exist (too long)");
			error.position = column_name_token->position;
			return (ParseResult){ .error = error, .is_error = true };
		}
		snprintf(
			wc->column_name,
			MAX_COLUMN_NAME_LENGTH,
			"%.*s",
			(int) column_name_token->literal.length,
			column_name_token->literal.starting_char
		);
		EXPECT_TYPE(operator_token, parser, TOK_OP, error);
		wc->op = parse_operator(operator_token->literal);
		EXPECT_VALUE_TYPE(value_token, parser, error);
		wc->value = parse_value(value_token);
	}

	EXPECT_TYPE(_temp, parser, TOK_SEMI, error);

	return (ParseResult) {
		.statement = {
			STMT_UPDATE,
			{ .update_statement = statement }
		},
		.is_error = false
	};
}


ParseResult parse(TokenArray const* tokens) {
	// Single statement dispatcher.
	Parser parser = { tokens, 0 };
	if        (match_keyword(&parser, "CREATE")) {
		return parse_create_statement(&parser);
	} else if (match_keyword(&parser, "DROP"))   {
		return parse_drop_statement(&parser);
	} else if (match_keyword(&parser, "INSERT")) {
		return parse_insert_statement(&parser);
	} else if (match_keyword(&parser, "SELECT")) {
		return parse_select_statement(&parser);
	} else if (match_keyword(&parser, "DELETE")) {
		return parse_delete_statement(&parser);
	} else if (match_keyword(&parser, "UPDATE")) {
		return parse_update_statement(&parser);
	} else {
		ParseError error;
		Token const* token = peek(&parser);
		snprintf(
			error.message,
			MAX_ERROR_MESSAGE_LENGTH,
			"unrecognized statement: got '%.*s",
			(int) token->literal.length,
			token->literal.starting_char
		);
		error.position = token->position;
		return (ParseResult) {
			.error = error,
			.is_error = true
		};
	}
}
