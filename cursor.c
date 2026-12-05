#include "cursor.h"
#include "btree.h"
#include <stdlib.h>
#include <stdio.h>

struct Cursor {
	BTree* btree;
	uint32_t page_number;
	uint32_t cell_index;
	bool is_at_end;
};

// Error message utils
// have to copy over for now... sort this out sooner or later
// static void fatal(const char* msg) {
// 	fprintf(stderr, "fatal: %s\n", msg);
// 	exit(EXIT_FAILURE);
// }

Cursor* cursor_table_start(BTree* btree) {
	Pager* pager = btree_get_pager(btree);
	uint32_t page_number = btree_get_root_page_num(btree);
	// Page* page = pager_get_page(pager, page_number);
	FrameId page_fid = bp_pin(page_number);
	Page* page = bp_get_page(page_fid);

	while (page_get_node_type(page) == NODE_INTERNAL) {
		page_number = internal_page_get_ptr(page, 0);
		bp_unpin(page_fid, false);

		// page = pager_get_page(pager, page_number);
		page_fid = bp_pin(page_number);
		page = bp_get_page(page_fid);
	}
	bool is_at_end = leaf_page_get_cell_count(page) == 0;
	bp_unpin(page_fid, false);

	Cursor* c = malloc(sizeof(Cursor));
	if (c == NULL) { fatal("[cursor] malloc failed allocating cursor"); }

	*c = (Cursor) { btree, page_number, 0, is_at_end };
	return c;
}

Cursor* cursor_table_find(BTree* btree, IdType key) {
	// Copied over from btree.c: btree_lookup
	uint32_t current_page_number = btree_get_root_page_num(btree);
	// Page* current_page = pager_get_page(btree_get_pager(btree), current_page_number);
	FrameId current_page_fid = bp_pin(current_page_number);
	Page* current_page = bp_get_page(current_page_fid);

	while (page_get_node_type(current_page) == NODE_INTERNAL) {
		// Binary search routine - exclusive bounds.
		uint32_t left = 0;
		uint32_t right = internal_page_get_key_count(current_page);

		while (left < right) {
			uint32_t mid = left + ((right - left) >> 1);
			IdType curr = internal_page_get_key(current_page, mid);
			if (curr < key) { left = mid + 1; }
			else { right = mid; }
		}
		current_page_number = internal_page_get_ptr(current_page, right);
		bp_unpin(current_page_fid, false);

		// current_page = pager_get_page(btree_get_pager(btree), current_page_number);
		current_page_fid = bp_pin(current_page_number);
		current_page = bp_get_page(current_page_fid);
	}
	
	// We've made it to the leaf page.
	// Binary search routine - exclusive bounds.
	uint32_t current_page_cell_count = leaf_page_get_cell_count(current_page);
	uint32_t left = 0;
	uint32_t right = current_page_cell_count;

	while (left < right) {
		uint32_t mid = left + ((right - left) >> 1);
		void* cell_ptr = leaf_page_get_cell(current_page, mid);
		IdType curr = *(IdType*) cell_ptr;
		if (curr < key) { left = mid + 1; }
		else { right = mid; }
	}
	bool is_at_end = !(left < current_page_cell_count && (*(IdType*) leaf_page_get_cell(current_page, left)) == key);
	bp_unpin(current_page_fid, false);

	Cursor* c = malloc(sizeof(Cursor));
	if (c == NULL) { fatal("[cursor] malloc failed allocating cursor"); }
	*c = (Cursor) { btree, current_page_number, left, is_at_end };
	return c;
}

void* cursor_get_row(Cursor* cursor) {
	// Page* page = pager_get_page(btree_get_pager(cursor->btree), cursor->page_number);
	FrameId page_fid = bp_pin(cursor->page_number);
	Page* page = bp_get_page(page_fid);

	void* result = leaf_page_get_cell(page, cursor->cell_index);
	bp_unpin(page_fid, false);
	return result;
}

void cursor_advance(Cursor* cursor) {
	if (cursor->is_at_end) { fprintf(stderr, "[WARN?] tried to advance the cursor while it's already at .end(). Did a no-op, returned.\n"); return; }
	cursor->cell_index++;
	// Page* page = pager_get_page(btree_get_pager(cursor->btree), cursor->page_number);
	FrameId page_fid = bp_pin(cursor->page_number);
	Page* page = bp_get_page(page_fid);

	if (cursor->cell_index >= leaf_page_get_cell_count(page)) {
		// Cursor should go to the next page.
		uint32_t next_page_number = leaf_page_get_next_page_num(page);
		if (next_page_number == PAGER_SENTINEL) {
			cursor->is_at_end = true;
		} else {
			cursor->page_number = next_page_number;
			cursor->cell_index = 0;
		}
	}
	bp_unpin(page_fid, false);
}

void cursor_previous(Cursor* cursor) {
	// Pager* pager = btree_get_pager(cursor->btree);
	uint32_t page_number = cursor->page_number;

	// Page* page = pager_get_page(pager, page_number);
	FrameId page_fid = bp_pin(page_number);
	Page* page = bp_get_page(page_fid);

	if (cursor->is_at_end) {
		// There's no guarantee that the cursor got to .end() and has always touched the last element (aka one before .end()). For example something like `find` would jump around.
		// So we have to descend the tree and revalidate.
		bp_unpin(page_fid, false);

		page_number = btree_get_root_page_num(cursor->btree);

		// page = pager_get_page(pager, page_number);
		page_fid = bp_pin(page_number);
		page = bp_get_page(page_fid);
		while (page_get_node_type(page) == NODE_INTERNAL) {
			page_number = internal_page_get_ptr(
				page,
				internal_page_get_key_count(page) // #"ptr" = #"key" + 1
			);
			bp_unpin(page_fid, false);

			// page = pager_get_page(pager, page_number);
			page_fid = bp_pin(page_number);
			page = bp_get_page(page_fid);
		}
		cursor->page_number = page_number;
		cursor->cell_index = leaf_page_get_cell_count(page) - 1;
		cursor->is_at_end = false;

		bp_unpin(page_fid, false);
	} else if (cursor->cell_index == 0) {
		// check if it's the left most row
		// throw(?) if it is.
		uint32_t previous_page_number = leaf_page_get_previous_page_num(page);
		bp_unpin(page_fid, false);
		if (previous_page_number == PAGER_SENTINEL) {
			fprintf(stderr, "[WARN?] tried to previous the cursor while it's already at .begin(). Did a no-op, returned.\n");
			return;
		}
		// now we guarantee there's always a previous page
		cursor->page_number = previous_page_number;

		// Page* previous_page = pager_get_page(pager, previous_page_number);
		FrameId previous_page_fid = bp_pin(previous_page_number);
		Page* previous_page = bp_get_page(previous_page_fid);

		cursor->cell_index = leaf_page_get_cell_count(previous_page) - 1;

		bp_unpin(previous_page_fid, false);
	} else {
		bp_unpin(page_fid, false);
		cursor->cell_index--;
	}
}

bool cursor_at_end(Cursor* cursor) {
	return cursor->is_at_end;
}

void cursor_insert(Cursor* cursor, uint8_t row[CELL_SIZE]) {
	if (cursor->is_at_end) {
		btree_insert(cursor->btree, row);
		return;
	}
	IdType previous_key = *(IdType*) cursor_get_row(cursor);
	btree_insert(cursor->btree, row);
	Cursor* new_cursor = cursor_table_find(cursor->btree, previous_key);
	cursor->page_number = new_cursor->page_number;
	cursor->cell_index = new_cursor->cell_index;
	cursor->is_at_end = new_cursor->is_at_end;
	cursor_close(new_cursor);
}

void cursor_delete(Cursor* cursor) {
	if (cursor->is_at_end) {
		fatal("[cursor] tried to delete a row while cursor is one past the last row");
	}
	Cursor* copy = malloc(sizeof(Cursor));
	if (copy == NULL) { fatal("[cursor] malloc failed allocating cursor"); }
	copy->btree = cursor->btree;
	copy->page_number = cursor->page_number;
	copy->cell_index = cursor->cell_index;
	copy->is_at_end = cursor->is_at_end;
	cursor_advance(copy);
	bool has_next = !copy->is_at_end;
	IdType next_key = has_next ? *(IdType*) cursor_get_row(copy) : 0;
	cursor_close(copy);

	if (!btree_delete(cursor->btree, *(IdType*) cursor_get_row(cursor))) {
		fatal("[cursor] deletion failed");
	}

	if (!has_next) {
		cursor->is_at_end = true;
	} else {
		Cursor* next_cursor = cursor_table_find(cursor->btree, next_key);
		cursor->page_number = next_cursor->page_number;
		cursor->cell_index = next_cursor->cell_index;
		cursor->is_at_end = next_cursor->is_at_end;
		cursor_close(next_cursor);
	}
}

void cursor_close(Cursor* cursor) {
	free(cursor);
}

BTree* cursor_get_btree(Cursor* cursor) { return cursor->btree; }

void debug_cursor(const char* label, Cursor const* c) {
	printf("[cursor] %s: page=%u cell=%u is_at_end=%s\n",
		label,
		c->page_number,
		c->cell_index,
		c->is_at_end ? "true" : "false");
	fflush(stdout);
}
