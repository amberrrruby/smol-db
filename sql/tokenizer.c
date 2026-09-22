#include "tokenizer.h"

#include <assert.h>
#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* RESERVED_KEYWORDS[] = {
	"CREATE",
	"DROP",
	"TABLE",
	"INSERT",
	"INTO",
	"VALUES",
	"SELECT",
	"FROM",
	"WHERE",
	"DELETE",
	"UPDATE",
	"SET",
	"NOT",
	"NULL",
	"PRIMARY",
	"KEY",
	"INTEGER",
	"REAL",
	"VARCHAR",
	"BOOLEAN",
	"TRUE",
	"FALSE",
};
static const size_t NUM_RESERVED_KEYWORDS = 22;

// Error message utils
static void fatal(const char* msg) {
	fprintf(stderr, "fatal: %s\n", msg);
	exit(EXIT_FAILURE);
}

static int _compat_strncasecmp(const char* a, const char* b, size_t n) {
	for (size_t i = 0; i < n; i++) {
		int diff = toupper((unsigned char)a[i]) - toupper((unsigned char)b[i]);
		if (diff != 0) return diff;
	}
	return 0;
}

TokenArray* token_array_new() {
	// Initializes and returns ownership of a token array with a capacity of 8.
	TokenArray* array = malloc(sizeof(TokenArray));
	if (array == NULL) { fatal("[tokenizer] malloc failed allocating TokenArray"); }
	// initialize an array of 8 tokens
	array->tokens = malloc(8 * sizeof(Token));
	if (array->tokens == NULL) { fatal("[tokenizer] malloc failed allocating TokenArray's tokens"); }
	array->count = 0;
	array->capacity = 8;
	return array;
}

void token_array_reserve(TokenArray* array, size_t new_capacity) {
	if (!new_capacity) {
		free(array->tokens);
		array->tokens = NULL;
		return;
	}
	void* new_block = realloc(array->tokens, sizeof(Token) * new_capacity);
	if (new_block == NULL) { fatal("[tokenizer] realloc failed reallocating TokenArray's tokens"); }
	array->tokens = new_block;
	array->capacity = new_capacity;
}

static inline void token_array_upsize(TokenArray* array) {
	token_array_reserve(array, (array->capacity << 1));
}

void token_array_append(TokenArray* array, Token* token) {
	if (array->count + 1 == array->capacity) {
		token_array_upsize(array);
	}
	array->tokens[array->count++] = *token;
}


void skip_whitespace(const String input, size_t* current_char_index) {
	while (
		*current_char_index < input.len
		&& isspace(input.chars[*current_char_index])
	) {
		(*current_char_index)++;
	}
}

char lookahead(
	const String input,
	const size_t current_char_index,
	const size_t offset
) {
	return current_char_index + offset >= input.len
	? '\0'
	: input.chars[current_char_index + offset];
}

bool is_keyword(const StringRange range) {
	for (size_t i = 0; i < NUM_RESERVED_KEYWORDS; i++) {
		size_t len = strlen(RESERVED_KEYWORDS[i]);
		if (
			range.length == len
			&& !_compat_strncasecmp(range.starting_char, RESERVED_KEYWORDS[i], len)
		) { return true; }
	}
	return false;
}

void append_error_token(
	const String input,
	TokenArray* token_array,
	const size_t start,
	const size_t end
) {
	// End should be one past whatever the token was.
	token_array_append(
		token_array,
		&(Token) {
			TOK_ERROR,
			{ &input.chars[start], end - start },
			{ start, end - 1 },
		}
	);
}

void parse_numeric(
	const String input,
	TokenArray* token_array,
	const size_t start,
	size_t* end
) {
	TokenType type = TOK_INT;
	while (
		*end < input.len
		&& isdigit(input.chars[*end])
	) { (*end)++; }

	if (
		*end < input.len
		&& input.chars[*end] == '.'
		&& isdigit(lookahead(input, *end, 1))
	) {
		type = TOK_REAL;
		(*end)++; // consume decimal point
		while (
			*end < input.len
			&& isdigit(input.chars[*end])
		) { (*end)++; }
	}
	// Guaranteed that input[start, end) is either an integer or a real.

	token_array_append(
		token_array,
		&(Token) {
			type,
			{ &input.chars[start], *end - start },
			{ start, *end - 1 },
		}
	);
}

void parse_string(
	const String input,
	TokenArray* token_array,
	const size_t start,
	size_t* end,
	char delimiter
) {
	(*end)++; // consume opening delimiter
	while (
		*end < input.len
		&& input.chars[*end] != delimiter
	) { (*end)++; }

	if (*end == input.len) {
		// INFO: Unclosed quotes.
		append_error_token(input, token_array, start, *end);
		return;
	}
	(*end)++; // consume the closing delimiter
	token_array_append(
		token_array,
		&(Token) {
			TOK_STRING,
			{ &input.chars[start], *end - start },
			{ start, *end - 1 },
		}
	);
}

void parse_identifier(
	const String input,
	TokenArray* token_array,
	const size_t start,
	size_t* end
) {
	(*end)++; // dispatch made it so that first character always match, so we consume it right away

	while (
		*end < input.len
		&& (isalnum(input.chars[*end]) || input.chars[*end] == '_')
	) { (*end)++; }

	StringRange range = { &input.chars[start], *end - start };
	token_array_append(
		token_array,
		&(Token) {
			is_keyword(range) ? TOK_KEYWORD : TOK_IDENT,
			range,
			{ start, *end - 1 },
		}
	);
}


TokenArray* tokenize(const char* str) {
	assert(str != NULL); // sanity check
	String input = { str, strlen(str) };
	TokenArray* array = token_array_new();
	size_t start = 0, end = 0;

	// For starting whitespace
	skip_whitespace(input, &end);
	start = end;

	while (end < input.len) {
		if (input.chars[end] == '(') {
			token_array_append(
				array,
				&(Token) {
					TOK_LPAREN,
					{ &input.chars[end], 1 },
					{ start, end },
				}
			);
			end++;
		} else if (input.chars[end] == ')') {
			token_array_append(
				array,
				&(Token) {
					TOK_RPAREN,
					{ &input.chars[end], 1 },
					{ start, end },
				}
			);
			end++;
		} else if (input.chars[end] == ',') {
			token_array_append(
				array,
				&(Token) {
					TOK_COMMA,
					{ &input.chars[end], 1 },
					{ start, end },
				}
			);
			end++;
		} else if (input.chars[end] == ';') {
			token_array_append(
				array,
				&(Token) {
					TOK_SEMI,
					{ &input.chars[end], 1 },
					{ start, end },
				}
			);
			end++;
		} else if (input.chars[end] == '*') {
			token_array_append(
				array,
				&(Token) {
					TOK_STAR,
					{ &input.chars[end], 1 },
					{ start, end },
				}
			);
			end++;
		} else if (
			(input.chars[end] == '!'
			|| input.chars[end] == '<'
			|| input.chars[end] == '>')
			&& lookahead(input, end, 1) == '='
		) {
			token_array_append(
				array,
				&(Token) {
					TOK_OP,
					{ &input.chars[end], 2 },
					{ start, end + 1 },
				}
			);
			end += 2;
		} else if (
			input.chars[end] == '='
			|| input.chars[end] == '<'
			|| input.chars[end] == '>'
		) {
			token_array_append(
				array,
				&(Token) {
					TOK_OP,
					{ &input.chars[end], 1 },
					{ start, end },
				}
			);
			end++;
		} else if (isdigit(input.chars[end])) {
			parse_numeric(input, array, start, &end);
		} else if (
			input.chars[end] == '\"'
			|| input.chars[end] == '\''
		) {
			parse_string(input, array, start, &end, input.chars[end]);
		} else if (
			isalpha(input.chars[end])
			|| input.chars[end] == '_'
		) {
			parse_identifier(input, array, start, &end);
		} else {
			// INFO: Unrecognized character.
			append_error_token(input, array, start, end + 1);
			end++;
		}
		// Here, start still stays at the token's starting point, and end is one past the token.
		skip_whitespace(input, &end);
		// End has taken care of the whitespace in front of the token. Now it's on a non-whitespace.
		start = end;
	}
	token_array_append(
		array,
		&(Token) {
			TOK_EOF,
			{ &input.chars[end], 0 },
			{ start, end },
		}
	);
	return array;
}

void token_array_free(TokenArray* array) {
	free(array);
}
