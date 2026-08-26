#include "pager.h"

// Error message utils
static void fatal(const char* msg) {
	fprintf(stderr, "fatal: %s\n", msg);
	exit(EXIT_FAILURE);
}

static ssize_t pread_compat(int fd, void* buf, size_t count, off_t offset) {
    if (lseek(fd, offset, SEEK_SET) == -1) return -1;
    return read(fd, buf, count);
}

static ssize_t pwrite_compat(int fd, const void* buf, size_t count, off_t offset) {
    if (lseek(fd, offset, SEEK_SET) == -1) return -1;
    return write(fd, buf, count);
}


Pager* pager_open(const char* filename) {
	int fd = open(filename, O_RDWR | O_CREAT, 0644);
	if (fd == -1) { fatal("[pager] failed to open file"); }
	off_t size = lseek(fd, 0, SEEK_END);

	Pager* pgr = (Pager*) calloc(1, sizeof(Pager));
	if (pgr == NULL) { fatal("[pager] malloc failed allocating pager"); }
	pgr->fd = fd;
	pgr->num_pages = (uint32_t) size / PAGE_SIZE;
	return pgr;
}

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

void pager_alloc_page(Pager* pgr, uint32_t* new_page_num) {
	// only extends num_pages and the file - no memory allocation
	*new_page_num = pgr->num_pages++;
	uint8_t zeros[PAGE_SIZE] = { 0 };
	if (pwrite_compat(
		pgr->fd,
		zeros,
		PAGE_SIZE,
		(off_t) (*new_page_num) * PAGE_SIZE
	) == -1) { fatal("[pager] pwrite_compat failed"); }
}

void pager_close(Pager* pgr) {
	close(pgr->fd);
	free(pgr);
}
