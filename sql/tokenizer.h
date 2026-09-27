// Quotes won't get stripped in this stage. The quotes follow.
#ifndef TOKENIZER_H
#define TOKENIZER_H

#include <stddef.h>
#include "../utils.h"

TokenArray* tokenize(const char* input);
void token_array_free(TokenArray* array);

#endif

/*
 * identifier ::= [_a-zA-Z][_a-zA-Z0-9]*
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
