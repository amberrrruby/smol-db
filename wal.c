#include "wal.h"
#include "crc32.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static WAL global_wal_storage;
static WAL* global_wal = NULL; // the pointer to the above, NULL indicating not opened / initialized

// Error message utils
static void fatal(const char* msg) {
	fprintf(stderr, "fatal: %s\n", msg);
	exit(EXIT_FAILURE);
}

enum {
	NODE_TYPE_OFFSET = 0,
	NODE_TYPE_SIZE = sizeof(uint8_t),
	PARENT_OFFSET = NODE_TYPE_OFFSET + NODE_TYPE_SIZE,
	PARENT_SIZE = sizeof(uint32_t),
	PAGE_LSN_OFFSET = PARENT_OFFSET + PARENT_SIZE,
	PAGE_LSN_SIZE = sizeof(uint64_t),
	COMMON_HEADER_SIZE = PAGE_LSN_OFFSET + PAGE_LSN_SIZE
};

static uint64_t page_get_lsn(Page* page) {
	uint64_t lsn;
	memcpy(&lsn, page + PAGE_LSN_OFFSET, PAGE_LSN_SIZE);
	return lsn;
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

int wal_recover(const char *db_path, const char *wal_path) {
	int wal_fd = open(wal_path, O_RDONLY);
	if (wal_fd < 0) {
        // fprintf(stderr, "[recover] no WAL found\n");  // is WAL even there?
		if (errno == ENOENT) { return 0; } // no WAL, clean start
		return -1;
	}
    // fprintf(stderr, "[recover] WAL found, starting replay\n");

	int db_fd = open(db_path, O_RDWR);
	if (db_fd < 0) { close(wal_fd); return -1; } // opening DB file failed

	WalRecord rec;
	Page page_buf[PAGE_SIZE];
	int replayed = 0;

	while (1) {
		ssize_t n = read(wal_fd, &rec, sizeof(WalRecord));
		if (n == 0) { break; } // clean EOF
		if (n < (ssize_t) sizeof(WalRecord)) { break; } // torn record header - stop

		// verify checksum over the full record
		// START
		uint32_t saved = rec.checksum;
		rec.checksum = 0;
		uint32_t computed = crc32((const uint8_t*) &rec, sizeof(rec));
		rec.checksum = saved;
		if (computed != saved) { break; } // corrupt record — stop
		// END

		// read on-disk page
		off_t offset = (off_t) rec.page_no * PAGE_SIZE;
		ssize_t r = pread(db_fd, page_buf, PAGE_SIZE, offset);
		if (r < PAGE_SIZE) {
			// page not yet on disk (file shorter than expected) - treat as lsn 0
			memset(page_buf, 0, PAGE_SIZE);
		}

		uint64_t on_disk_lsn = page_get_lsn((Page*)page_buf);
		if (on_disk_lsn < rec.lsn) {
			// replay: write the before-image the WAL captured
			ssize_t w = pwrite(db_fd, rec.page_image, PAGE_SIZE, offset);
			if (w < PAGE_SIZE) { close(wal_fd); close(db_fd); return -1; }
			replayed++;
		}
		
        // fprintf(stderr, "[recover] record lsn=%lu page_no=%u\n", rec.lsn, rec.page_no);
        // fprintf(stderr, "[recover] on_disk_lsn=%lu, replaying=%s\n",
        //         on_disk_lsn, on_disk_lsn < rec.lsn ? "yes" : "no");
	}
    // fprintf(stderr, "[recover] done, replayed=%d\n", replayed);

	if (replayed > 0) { fsync(db_fd); }

	close(wal_fd);
	close(db_fd);

	// clean checkpoint: remove the WAL so the next open starts fresh
	unlink(wal_path);
	return 0;
}
