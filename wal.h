#ifndef WAL_H
#define WAL_H
#define _POSIX_C_SOURCE 200809L
// #include "pager.h"
#include <stdint.h>

typedef uint8_t Page;
#define PAGE_SIZE 4096

typedef struct {
    int      fd;
    uint64_t next_lsn;     // next LSN to assign (starts at 1)
    uint64_t flushed_lsn;  // highest LSN fsync'd to disk
} WAL;

typedef struct {
    uint64_t lsn;
    uint32_t page_no;
    uint64_t page_lsn_before;
    uint8_t page_image[PAGE_SIZE];
    uint32_t checksum;
} WalRecord;

// wal.h
int      wal_open(const char *path);          // opens/creates .wal file; returns 0 on success
void     wal_close(void);
uint64_t wal_begin_write(uint32_t page_no,
                         uint64_t page_lsn_before,
                         const uint8_t *page_image); // writes + fsyncs; returns new LSN
void     wal_flush(void);                     // fsync only; for explicit flush calls
uint64_t wal_get_flushed_lsn(void);

int wal_recover(const char *db_path, const char *wal_path);
// Returns 0 on success (including "no WAL file, nothing to do").
// Returns -1 on I/O error. Torn-write detection stops replay early — not an error.
#endif
