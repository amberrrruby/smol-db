#include <assert.h>
#include "buffer_pool.h"

#define INVALID_FRAME UINT32_MAX

static Frame frames[POOL_SIZE];
static Page data[POOL_SIZE][PAGE_SIZE];
static FrameId the_clock_hand = 0;
static FrameId page_to_frame[MAX_PAGES];
static Pager* pager;

void bp_init(Pager* p) {
    pager = p;
    for (int i = 0; i < MAX_PAGES; i++) { page_to_frame[i] = INVALID_FRAME; }
	for (FrameId i = 0; i < POOL_SIZE; i++) { frames[i].page_no = INVALID_FRAME; }
}

// NOTE: future implementation note: PageNo type: good, (... uh I think it's uint32_t) bad. Use a typename so I won't need to lookup
FrameId bp_pin(uint32_t page_no) {
	FrameId frame_id = page_to_frame[page_no];
	if (frame_id == INVALID_FRAME) { // if not in pool: cache miss
		// Clock algorithm.
		FrameId clock_hand_start_point = the_clock_hand;
		while (frames[the_clock_hand].pin_count > 0
			|| frames[the_clock_hand].referenced) {
			if (frames[the_clock_hand].referenced) {
				frames[the_clock_hand].referenced = false;
			}
		    the_clock_hand = (the_clock_hand + 1) % POOL_SIZE;
		    assert(the_clock_hand != clock_hand_start_point);
		}
		if (frames[the_clock_hand].page_no != INVALID_FRAME) {
			if (frames[the_clock_hand].dirty) {
				pager_write_page(pager, frames[the_clock_hand].page_no, data[the_clock_hand]); // TODO: new pager function required
				// "Write page ($2) from ($3) onto disk"
			}
			FrameId old_page_no = frames[the_clock_hand].page_no;
			page_to_frame[old_page_no] = INVALID_FRAME;
		}
		page_to_frame[page_no] = the_clock_hand;

		pager_read_page(pager, page_no, data[the_clock_hand]); // TODO: new pager function required
		// "Read page ($2) from disk onto ($3)"
		frames[the_clock_hand].page_no = page_no;
		frames[the_clock_hand].pin_count = 1;
		frames[the_clock_hand].dirty = false;
		frames[the_clock_hand].referenced |= true;
		return the_clock_hand;
	} else {
		frames[frame_id].pin_count++;
		return frame_id;
	}
}

void bp_unpin(FrameId fid, bool dirty) {
	frames[fid].pin_count--;
	frames[fid].dirty |= dirty;
}

Page* bp_get_page(FrameId fid) {
	return (Page*) data[fid];
}

void bp_flush_all(void) {
	for (FrameId i = 0; i < POOL_SIZE; ++i) {
		if (frames[i].dirty) {
			pager_write_page(pager, frames[i].page_no, data[i]);
			frames[i].dirty = false;
		}
	}
	pager_close(pager);
}
