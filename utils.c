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

ssize_t pread_compat(int fd, void* buf, size_t count, off_t offset) {
    if (lseek(fd, offset, SEEK_SET) == -1) return -1;
    return read(fd, buf, count);
}

ssize_t pwrite_compat(int fd, const void* buf, size_t count, off_t offset) {
    if (lseek(fd, offset, SEEK_SET) == -1) return -1;
    return write(fd, buf, count);
}

size_t strnlen_compat(const char *s, size_t maxlen) {
    size_t len = 0;
    while (len < maxlen && s[len] != '\0') { len++; }
    return len;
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

void dump_page(Page* page, const char* state_label) {
    char filename[256];
    snprintf(filename, sizeof(filename), "%s.dump", state_label);

    FILE* f = fopen(filename, "w");
    if (!f) {
        fprintf(stderr, "[dump_page] failed to open %s\n", filename);
        return;
    }

    uint8_t const* bytes = (uint8_t const*)page;
    for (size_t i = 0; i < PAGE_SIZE; i += 16) {
        fprintf(f, "%04zx:  ", i);
        for (size_t j = 0; j < 16; j++) {
            if (i + j < PAGE_SIZE)
                fprintf(f, "%02x ", bytes[i + j]);
            else
                fprintf(f, "   ");
            if (j == 7) fprintf(f, " ");
        }
        fprintf(f, " |");
        for (size_t j = 0; j < 16 && i + j < PAGE_SIZE; j++) {
            uint8_t b = bytes[i + j];
            fprintf(f, "%c", (b >= 0x20 && b < 0x7f) ? b : '.');
        }
        fprintf(f, "|\n");
    }

    fclose(f);
}
