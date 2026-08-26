#include "crc32.h"

static uint32_t table[256];
static int initialized = 0;

void crc32_init(void) {
	for (int i = 0; i < 256; i++) {
		uint32_t c = (uint32_t)i;
		for (int j = 0; j < 8; j++) { c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1); }
		table[i] = c;
	}
	initialized = 1;
}

uint32_t crc32(const uint8_t *buf, size_t len) {
	uint32_t crc = 0xFFFFFFFFu;
	for (size_t i = 0; i < len; i++) { crc = (crc >> 8) ^ table[(crc ^ buf[i]) & 0xFF]; }
	return crc ^ 0xFFFFFFFFu;
}
