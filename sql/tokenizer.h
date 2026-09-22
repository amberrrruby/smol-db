// Quotes won't get stripped in this stage. The quotes follow.
#ifndef TOKENIZER_H
#define TOKENIZER_H

#include <stddef.h>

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

TokenArray* tokenize(const char* input);
void token_array_free(TokenArray* array);

#endif

/*
 * identifier ::= [_a-zA-Z][_a-zA-Z0-9]* (uhh)
 * integer ::= [0-9]+
 * real ::= integer '.' integer
 * string ::= '"' [^"]* '"'
 *          | '\'' [^']* '\''
 * op ::= '=' | '!=' | '<' | '>' | '<=' | '>='
 * keywords ::=
 *     'CREATE' | 'DROP' | 'TABLE'
 *   | 'INSERT' | 'INTO' | 'VALUES'
 *   | 'SELECT' | 'FROM' | 'WHERE'
 *   | 'DELETE' | 'UPDATE' | 'SET' --statement keywords
 *
 *   | 'NOT' | 'NULL' | 'PRIMARY' | 'KEY' --col def keywords
 *
 *   | 'INTEGER' | 'REAL' | 'VARCHAR' | 'BOOLEAN' --type keywords
 *
 *   | 'TRUE' | 'FALSE' | 'NULL' --value keywords
 **/
