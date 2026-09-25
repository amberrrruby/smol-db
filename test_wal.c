#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include "wal.h"
#include "crc32.h"

#define TEST_WAL_PATH "test_stage4.wal"

static void cleanup(void) {
    unlink(TEST_WAL_PATH);
}

// Read the nth record (0-indexed) directly from the WAL file
static WalRecord read_record(int fd, int n) {
    WalRecord rec;
    pread(fd, &rec, sizeof(WalRecord), (off_t)n * sizeof(WalRecord));
    return rec;
}

static uint32_t checksum_of(WalRecord *rec) {
    uint32_t stored = rec->checksum;
    rec->checksum = 0;
    uint32_t computed = crc32((const uint8_t *)rec, sizeof(WalRecord));
    rec->checksum = stored;
    return computed;
}

// --- tests ---

static void test_open_close(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);
    wal_close();
    // file should exist after close
    assert(access(TEST_WAL_PATH, F_OK) == 0);
    cleanup();
    printf("PASS test_open_close\n");
}

static void test_double_open_rejected(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);
    assert(wal_open(TEST_WAL_PATH) == -1);  // second open must fail
    wal_close();
    cleanup();
    printf("PASS test_double_open_rejected\n");
}

static void test_begin_write_before_open(void) {
    Page image[PAGE_SIZE] = {0};
    uint64_t lsn = wal_begin_write(0, 0, image);
    assert(lsn == 0);  // sentinel — WAL not open
    printf("PASS test_begin_write_before_open\n");
}

static void test_lsn_monotonic(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);

    Page image[PAGE_SIZE];
    memset(image, 0, PAGE_SIZE);

    uint64_t prev = 0;
    for (int i = 0; i < 5; i++) {
        uint64_t lsn = wal_begin_write((uint32_t)i, prev, image);
        assert(lsn == (uint64_t)(i + 1));  // LSNs start at 1
        assert(lsn > prev);
        prev = lsn;
    }

    wal_close();
    cleanup();
    printf("PASS test_lsn_monotonic\n");
}

static void test_flushed_lsn_tracking(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);

    assert(wal_get_flushed_lsn() == 0);

    Page image[PAGE_SIZE];
    memset(image, 0, PAGE_SIZE);

    wal_begin_write(0, 0, image);
    assert(wal_get_flushed_lsn() == 1);

    wal_begin_write(1, 1, image);
    assert(wal_get_flushed_lsn() == 2);

    wal_close();
    cleanup();
    printf("PASS test_flushed_lsn_tracking\n");
}

static void test_record_contents(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);

    Page image[PAGE_SIZE];
    memset(image, 0xAB, PAGE_SIZE);  // distinct pattern

    uint64_t lsn = wal_begin_write(7, 3, image);
    assert(lsn == 1);

    wal_close();

    // read back and verify directly
    int fd = open(TEST_WAL_PATH, O_RDONLY);
    assert(fd != -1);

    WalRecord rec = read_record(fd, 0);
    assert(rec.lsn == 1);
    assert(rec.page_no == 7);
    assert(rec.page_lsn_before == 3);
    assert(memcmp(rec.page_image, image, PAGE_SIZE) == 0);
    assert(rec.checksum == checksum_of(&rec));

    close(fd);
    cleanup();
    printf("PASS test_record_contents\n");
}

static void test_file_size_is_multiple_of_record(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);

    Page image[PAGE_SIZE];
    memset(image, 0, PAGE_SIZE);

    int n = 8;
    for (int i = 0; i < n; i++)
        wal_begin_write((uint32_t)i, 0, image);

    wal_close();

    int fd = open(TEST_WAL_PATH, O_RDONLY);
    off_t size = lseek(fd, 0, SEEK_END);
    close(fd);

    assert(size == (off_t)(n * sizeof(WalRecord)));

    cleanup();
    printf("PASS test_file_size_is_multiple_of_record\n");
}

static void test_checksum_detects_corruption(void) {
    cleanup();
    assert(wal_open(TEST_WAL_PATH) == 0);

    Page image[PAGE_SIZE];
    memset(image, 0, PAGE_SIZE);
    wal_begin_write(0, 0, image);
    wal_close();

    // flip a byte in the page image region
    int fd = open(TEST_WAL_PATH, O_RDWR);
    uint8_t corrupt = 0xFF;
    pwrite(fd, &corrupt, 1, offsetof(WalRecord, page_image) + 100);

    WalRecord rec = read_record(fd, 0);
    close(fd);

    assert(rec.checksum != checksum_of(&rec));  // must not match

    cleanup();
    printf("PASS test_checksum_detects_corruption\n");
}

// gcc -Wall -Wextra -Wpedantic -std=c11 crc32.c wal.c test_wal.c -o test_wal.exe
int main(void) {
    crc32_init();
    test_open_close();
    test_double_open_rejected();
    test_begin_write_before_open();
    test_lsn_monotonic();
    test_flushed_lsn_tracking();
    test_record_contents();
    test_file_size_is_multiple_of_record();
    test_checksum_detects_corruption();
    printf("\nAll WAL tests passed.\n");
    return 0;
}
