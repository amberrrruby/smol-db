#include "wal.h"
#include "crc32.h"
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>

static WAL global_wal_storage;
static WAL* global_wal = NULL; // the pointer to the above, NULL indicating not opened / initialized

// Error message utils
static void fatal(const char* msg) {
	fprintf(stderr, "fatal: %s\n", msg);
	exit(EXIT_FAILURE);
}


int wal_open(const char *path) {
	if (global_wal) { return -1; } // "hey an existing instance of global WAL existed. something wrong"
	int fd = open(path, O_RDWR | O_CREAT | O_APPEND, 0644);
	if (fd == -1) { return 1; } // only error codes, no error messages!
	
	global_wal_storage.fd = fd;
	global_wal_storage.next_lsn = 1;
	global_wal_storage.flushed_lsn = 0;
	global_wal = &global_wal_storage;
	return 0;
}

void wal_close(void) {
	if (!global_wal) { return; } // NOTE: could return a status int (-1) later
	fsync(global_wal->fd);
	close(global_wal->fd);
	global_wal = NULL;
}

uint64_t wal_begin_write(uint32_t page_no, uint64_t page_lsn_before, const Page *page_image) {
	if (!global_wal) { return 0; } // LSNs start at 1, this is a sentinel
	WalRecord record;
	memset(&record, 0, sizeof(record));

	record.lsn = global_wal->next_lsn++;
	record.page_no = page_no;
	record.page_lsn_before = page_lsn_before;
	// record.page_image = page_image;
	memcpy(&record.page_image, page_image, PAGE_SIZE);
	record.checksum = crc32((const Page*) &record, sizeof(WalRecord));

	// Write the WAL record onto disk
	if (write(global_wal->fd, &record, sizeof(WalRecord)) != (ssize_t) sizeof(WalRecord)) { // cast since originally, ssize_t =?= size_t, signed / unsigned warning will occur
		fatal("[wal] walrecord write to disk failed");
	}

	fsync(global_wal->fd);
	global_wal->flushed_lsn = record.lsn;

	return record.lsn;
}

void wal_flush(void) {
	if (!global_wal) { return; }
	fsync(global_wal->fd);
	global_wal->flushed_lsn = global_wal->next_lsn - 1; // we've flushed everything
}

uint64_t wal_get_flushed_lsn(void) {
	if (!global_wal) { return UINT64_MAX; }
	return global_wal->flushed_lsn;
}
