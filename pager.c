#include "pager.h"

#include "buffer_pool.h"

// Error message utils
// static void fatal(const char* msg) {
// 	fprintf(stderr, "fatal: %s\n", msg);
// 	exit(EXIT_FAILURE);
// }

// static ssize_t pread_compat(int fd, void* buf, size_t count, off_t offset) {
//     if (lseek(fd, offset, SEEK_SET) == -1) return -1;
//     return read(fd, buf, count);
// }
//
// static ssize_t pwrite_compat(int fd, const void* buf, size_t count, off_t offset) {
//     if (lseek(fd, offset, SEEK_SET) == -1) return -1;
//     return write(fd, buf, count);
// }
//

Pager* pager_open(const char* filename) {
	int fd = open(filename, O_RDWR | O_CREAT, 0644);
	if (fd == -1) { fatal("[pager] failed to open file"); }

	Pager* pgr = (Pager*) calloc(1, sizeof(Pager));
	if (pgr == NULL) { fatal("[pager] malloc failed allocating pager"); }
	pgr->fd = fd;

	char wal_path[strlen(filename) + 5];
	snprintf(wal_path, sizeof(wal_path), "%s.wal", filename);

	if (wal_recover(filename, wal_path) < 0) {
		fatal("[wal] WAL is corrupted");
	}
	
	off_t size = lseek(fd, 0, SEEK_END); // Only compute size now since file might have grown from recovery.
	pgr->num_pages = (uint32_t) size / PAGE_SIZE;
	
	!!!! TODO: deal with wal close and separate this out !!!!
	if (wal_open(wal_path) == -1) { fatal("[wal] failed to open wal"); }

	return pgr;
}

// buffer pool uses this! not the other way round...
void pager_read_page(Pager* pgr, uint32_t page_num, Page* dest) {
    ssize_t n = pread_compat(pgr->fd, dest, PAGE_SIZE, (off_t)page_num * PAGE_SIZE);
    if (n == -1) { fatal("[pager] pread_compat failed"); }
}

void pager_write_page(Pager* pgr, uint32_t page_num, Page* src) {
	if (pwrite_compat(
		pgr->fd,
		src,
		PAGE_SIZE,
		(off_t) page_num * PAGE_SIZE
	) == -1) { fatal("[pager] pwrite_compat failed"); }
}

// If pager is completely empty, it allocates a catalog page AND a new page.
void pager_alloc_page(Pager* pgr, uint32_t* new_page_num) {
	assert(pgr->num_pages > 0); // if fails, catalog page is not initialized, pager is not passed into btree_init.

	FrameId catalog_page_fid = bp_pin(0);
	Page* catalog_page = bp_get_page(catalog_page_fid);
	uint32_t head = catalog_page_get_free_list_head(catalog_page);

	if (head != 0) {
		// Pop from free list
		// Page* freed_page = pager_get_page(pgr, head);
		FrameId freed_page_fid = bp_pin(head);
		Page* freed_page = bp_get_page(freed_page_fid);
		uint32_t next;
		memcpy(&next, freed_page, sizeof(uint32_t));
		bp_unpin(freed_page_fid, false);

		// WAL: WRITE STARTS HERE (CATALOG PAGE)
		catalog_page_set_free_list_head(catalog_page, next);
		// WAL: WRITE ENDS HERE (CATALOG PAGE)
		uint64_t catalog_page_lsn = wal_begin_write(
			0,
			page_get_lsn(catalog_page),
			catalog_page
		);
		page_set_lsn(catalog_page, catalog_page_lsn);

		bp_unpin(catalog_page_fid, true);

		*new_page_num = head;

	} else {
		// Free list empty - extend file
		if (pgr->num_pages == TABLE_MAX_PAGES) {
			fprintf(stderr, "failed to allocate new page as pager is full\n");
			exit(EXIT_FAILURE);
		}

		uint32_t last_page_num = pgr->num_pages;
		uint8_t zeros[PAGE_SIZE] = { 0 };
		if (pwrite_compat(pgr->fd, zeros, PAGE_SIZE, (off_t) last_page_num * PAGE_SIZE) == -1) {
			fatal("[pager] pwrite_compat failed to extend new page");
		}
		pgr->num_pages++;

		// change num_pages on catalog page
		// WAL: WRITE STARTS HERE (CATALOG PAGE)
		catalog_page_set_num_pages(catalog_page, pgr->num_pages);
		// WAL: WRITE ENDS HERE (CATALOG PAGE)
		uint64_t catalog_page_lsn = wal_begin_write(
			0,
			page_get_lsn(catalog_page),
			catalog_page
		);
		page_set_lsn(catalog_page, catalog_page_lsn);

		bp_unpin(catalog_page_fid, true); // no worries, catalog_init has bumped this so that pin count is always > 0. catalog page still stays in the pool.

		*new_page_num = last_page_num;
	}
}

void pager_free_page(Pager* pgr, uint32_t page_number) {
	//     head
	//      [] -> [] -> [] -> null
	// ^^^^ free page added here

	// Page* catalog_page = pager_get_page(pgr, 0);
	FrameId catalog_page_fid = bp_pin(0);
	Page* catalog_page = bp_get_page(catalog_page_fid);

	uint32_t current_head = catalog_page_get_free_list_head(catalog_page); // Read out the current free list head's page number.
	
	// WAL: WRITE STARTS HERE (FREED PAGE)
	// Page* freed_page = pager_get_page(pgr, page_number);
	FrameId freed_page_fid = bp_pin(page_number);
	Page* freed_page = bp_get_page(freed_page_fid);
	memset(freed_page, 0, PAGE_SIZE); // how did I miss this?!?
	memcpy(freed_page, &current_head, sizeof(uint32_t)); // Write next_free directly onto the first 4 bytes of the freed page
	// WAL: WRITE ENDS HERE (FREED PAGE)
	uint64_t freed_page_lsn = wal_begin_write(
		page_number,
		page_get_lsn(freed_page),
		freed_page
	);
	page_set_lsn(freed_page, freed_page_lsn);
	bp_unpin(freed_page_fid, true);

	// WAL: WRITE STARTS HERE (CATALOG PAGE)
	catalog_page_set_free_list_head(catalog_page, page_number);
	// WAL: WRITE ENDS HERE (CATALOG PAGE)
	uint64_t catalog_page_lsn = wal_begin_write(
		0,
		page_get_lsn(catalog_page),
		catalog_page
	);
	page_set_lsn(catalog_page, catalog_page_lsn);
	bp_unpin(catalog_page_fid, true);
}

// Post-order traversal of the B+-tree. Recursion is fine due to B+-tree advantages.
static void _pager_free_page_recursive(Pager* pager, uint32_t page_number) {
	if (page_number == 0 || page_number == PAGER_SENTINEL) {
		fprintf(stderr, "[WARN] _pager_free_page_recursive: tried to free page number %x, defensively returned\n", page_number);
		return;
	}
	// Page* page = pager_get_page(pager, page_number);
	FrameId page_fid = bp_pin(page_number);
	Page* page = bp_get_page(page_fid);

	// Base case
	if (page_get_node_type(page) == NODE_LEAF) {
		bp_unpin(page_fid, false);
		pager_free_page(pager, page_number);
		return;
	}

	// Recursive case
	uint32_t ptr_count = internal_page_get_key_count(page) + 1;
	uint32_t child_pages[TABLE_MAX_KEYS + 1]; // #ptrs = #keys + 1
	for (uint32_t i = 0; i < ptr_count; i++) {
		child_pages[i] = internal_page_get_ptr(page, i);
	}
	bp_unpin(page_fid, false);
	for (uint32_t i = 0; i < ptr_count; i++) {
		_pager_free_page_recursive(pager, child_pages[i]);
	}
	pager_free_page(pager, page_number);
}

void pager_close(Pager* pgr) {
	fsync(pgr->fd);
	close(pgr->fd);
	free(pgr);
}
