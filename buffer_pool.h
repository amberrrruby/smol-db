#include <stdint.h>
#include <stdbool.h>
#include "pager.h"   // Page, Pager, MAX_PAGES

typedef struct Frame {
	uint32_t page_no;
	uint32_t pin_count;
	bool dirty;
	uint64_t access_history[2]; // [0]: most recent, [1] 2nd most recent
} Frame;

typedef uint32_t FrameId;
#define POOL_SIZE 64 // had to bump it because btree methods are not well-written for saving pins...

void bp_init(Pager* p);
FrameId bp_pin(uint32_t page_no);
void bp_unpin(FrameId fid, bool dirty);
Page* bp_get_page(FrameId fid);
void bp_flush_all(void);
