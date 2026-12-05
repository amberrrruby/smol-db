#include <assert.h>
#include "buffer_pool.h"
#include "wal.h"

#define INVALID_FRAME UINT32_MAX

static Frame frames[POOL_SIZE];
static Page data[POOL_SIZE][PAGE_SIZE];
static uint64_t g_timestamp = 0;
static FrameId page_to_frame[MAX_PAGES];
static Pager* pager;

// Error message utils
static void fatal(const char* msg) {
	fprintf(stderr, "fatal: %s\n", msg);
	exit(EXIT_FAILURE);
}

void bp_init(Pager* p) {
    pager = p;
    for (int i = 0; i < MAX_PAGES; i++) { page_to_frame[i] = INVALID_FRAME; }
	for (FrameId i = 0; i < POOL_SIZE; i++) { frames[i].page_no = INVALID_FRAME; }
}

// NOTE: future implementation note: PageNo type: good, (... uh I think it's uint32_t) bad. Use a typename so I won't need to lookup
//
// FrameId bp_pin(uint32_t page_no) {
// 	FrameId frame_id = page_to_frame[page_no];
// 	if (frame_id == INVALID_FRAME) { // if not in pool: cache miss
// 		// Clock algorithm.
// 		FrameId clock_hand_start_point = the_clock_hand;
// 		while (frames[the_clock_hand].pin_count > 0
// 			|| frames[the_clock_hand].referenced) {
// 			if (frames[the_clock_hand].referenced) {
// 				frames[the_clock_hand].referenced = false;
// 			}
// 		    the_clock_hand = (the_clock_hand + 1) % POOL_SIZE;
// 		    assert(the_clock_hand != clock_hand_start_point);
// 		}
// 		if (frames[the_clock_hand].page_no != INVALID_FRAME) {
// 			if (frames[the_clock_hand].dirty) {
// 				pager_write_page(pager, frames[the_clock_hand].page_no, data[the_clock_hand]); // TODO: new pager function required
// 				// "Write page ($2) from ($3) onto disk"
// 			}
// 			FrameId old_page_no = frames[the_clock_hand].page_no;
// 			page_to_frame[old_page_no] = INVALID_FRAME;
// 		}
// 		page_to_frame[page_no] = the_clock_hand;
//
// 		pager_read_page(pager, page_no, data[the_clock_hand]); // TODO: new pager function required
// 		// "Read page ($2) from disk onto ($3)"
// 		frames[the_clock_hand].page_no = page_no;
// 		frames[the_clock_hand].pin_count = 1;
// 		frames[the_clock_hand].dirty = false;
// 		frames[the_clock_hand].referenced |= true;
// 		return the_clock_hand;
// 	} else {
// 		frames[frame_id].pin_count++;
// 		return frame_id;
// 	}
// }

static void evict_frame(FrameId victim) {
	if (frames[victim].dirty) {
		uint64_t page_lsn = page_get_lsn((Page*) frames[victim].data);
		if (page_lsn > wal_get_flushed_lsn()) { wal_flush(); }
		pager_write_page(pager, frames[victim].page_no, data[victim]);
		frames[victim].dirty = false;
	}

	if (frames[victim].page_no != INVALID_FRAME) {
		page_to_frame[frames[victim].page_no] = INVALID_FRAME;
	}
}

FrameId bp_pin(uint32_t page_no) {
	// Check if it's already in buffer pool cache (check for cache hit)
	FrameId frame_id = page_to_frame[page_no];
	if (frame_id != INVALID_FRAME) {
		frames[frame_id].pin_count++;
		frames[frame_id].access_history[1] = frames[frame_id].access_history[0];
		frames[frame_id].access_history[0] = ++g_timestamp;
		return frame_id;
	}
	
	// Cache miss: find a victim for eviction
	FrameId victim = INVALID_FRAME; uint64_t min_time = UINT64_MAX;
	for (FrameId i = 0; i < POOL_SIZE; i++) {
		if (frames[i].pin_count > 0) { continue; } // pinned frames don't get evicted
		uint64_t h = frames[i].access_history[1];
		if (h < min_time) { min_time = h; victim = i; }
	}

	if (victim == INVALID_FRAME) { fatal("buffer pool exhausted, all frames pinned"); }

	// Evicting the victim
	evict_frame(victim);

	pager_read_page(pager, page_no, data[victim]);
	page_to_frame[page_no] = victim;
	frames[victim].page_no = page_no;
	frames[victim].pin_count = 1;
	frames[victim].access_history[0] = ++g_timestamp;
	frames[victim].access_history[1] = 0;

	return victim;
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
	// pager_close(pager);
}
