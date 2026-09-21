// test/test_recovery.c
// !gcc -std=c11 -Wall -Wextra -g test_recovery.c btree.c wal.c crc32.c -o test_recovery
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>

#include "btree.h"
#include "crc32.h"

#define DB_PATH  "test_recovery.db"
#define WAL_PATH "test_recovery.db.wal"
#define MAIN_TABLE_NAME "Main"

static void clean_slate(void) {
	unlink(DB_PATH);
	unlink(WAL_PATH);
}

static void run_trial(int kill_after, int total_rows) {
	clean_slate();

	pid_t pid = fork();
	assert(pid >= 0);

	if (pid == 0) {
		// child: open and insert rows until killed
		Pager* pgr = pager_open(DB_PATH);
		btree_init(pgr);
		catalog_page_create_table(pgr, MAIN_TABLE_NAME);
		BTree* btr = btree_open(pgr, MAIN_TABLE_NAME);

		for (int i = 0; i < total_rows; i++) {
			Row row = { .id = (uint32_t)i };
			snprintf(row.username, sizeof(row.username), "user%d", i);
			snprintf(row.email,    sizeof(row.email),    "user%d@test.com", i);
			btree_insert(btr, &row);

			if (i == kill_after) {
				raise(SIGKILL);
			}
		}

		btree_close(btr);
		pager_close(pgr);
		_exit(0);
	}

	// parent: wait for child to die
	int status;
	waitpid(pid, &status, 0);
	assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);

	// reopen — pager_open calls wal_recover internally
	Pager* pgr = pager_open(DB_PATH);
	BTree* btr = btree_open(pgr, MAIN_TABLE_NAME);

	// all rows up to and including kill_after must be present
	for (int i = 0; i <= kill_after; i++) {
		Row out;
		bool found = btree_lookup(btr, (uint32_t)i, &out);
		if (!found) {
			fprintf(stderr, "FAIL trial kill_after=%d: row %d missing\n", kill_after, i);
			assert(false);
		}
		assert(out.id == (uint32_t)i);
	}

	btree_close(btr);
	pager_close(pgr);
}

int main(void) {
	crc32_init();

	int kill_points[] = { 1, 5, 10, 20, 30, 50, 75, 100, 150, 199 };
	int total = 200;

	for (int i = 0; i < 10; i++) {
		run_trial(kill_points[i], total);
		printf("trial %2d (kill after %3d rows): PASS\n", i + 1, kill_points[i]);
	}

	clean_slate();
	return 0;
}
