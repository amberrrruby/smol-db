#include "utils.h"

void fatal(const char* msg) {
	fprintf(stderr, "fatal: %s\n", msg);
	exit(EXIT_FAILURE);
}

int strncasecmp_compat(const char* a, const char* b, size_t n) {
	for (size_t i = 0; i < n; i++) {
		int diff = toupper((unsigned char)a[i]) - toupper((unsigned char)b[i]);
		if (diff != 0) return diff;
	}
	return 0;
}

const char* token_type_name(TokenType type) {
    switch (type) {
        case TOK_KEYWORD: return "keyword";
        case TOK_IDENT:   return "identifier";
        case TOK_INT:     return "integer literal";
        case TOK_REAL:    return "real literal";
        case TOK_STRING:  return "string literal";
        case TOK_LPAREN:  return "'('";
        case TOK_RPAREN:  return "')'";
        case TOK_COMMA:   return "','";
        case TOK_SEMI:    return "';'";
        case TOK_STAR:    return "'*'";
        case TOK_OP:      return "operator";
        case TOK_EOF:     return "end of input";
        case TOK_ERROR:   return "invalid token";
    }
    return "unknown";
}
