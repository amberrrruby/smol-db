// test/test_recovery.c
// !gcc -std=c11 -Wall -Wextra -g test_recovery.c btree.c wal.c crc32.c -o test_recovery.exe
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

static const TableDefinition table_def = {
	"Main",
	3,
	{
		{"id",    COL_INTEGER, 0,   0},
		{"name",  COL_VARCHAR, 32,  0},
		{"email", COL_VARCHAR, 251, 0},
	},
};
static const TableDefinition* MAIN_TABLE_DEFINITION = &table_def;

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
		catalog_init();
		BTree* btr = table_create(pgr, MAIN_TABLE_DEFINITION);

		for (int i = 0; i < total_rows; i++) {
			uint8_t r[CELL_SIZE];
			Value vals[MAX_COLS];
			memset(vals, 0, sizeof(vals));
			vals[0].as_integer = i;
			snprintf(vals[1].as_string, 32, "user%u", i);
			snprintf(vals[2].as_string, 251, "user%u@example.com", i);
			serialize_row(btree_get_table_definition(btr), vals, r);
			btree_insert(btr, r);

			if (i == kill_after) {
				raise(SIGKILL);
			}
		}

		table_close(btr);
		pager_close(pgr);
		_exit(0);
	}

	// parent: wait for child to die
	int status;
	waitpid(pid, &status, 0);
	assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);

	// reopen — pager_open calls wal_recover internally
	Pager* pgr = pager_open(DB_PATH);
	BTree* btr = table_open(pgr, MAIN_TABLE_DEFINITION);

	// all rows up to and including kill_after must be present
	for (int i = 0; i <= kill_after; i++) {
		uint8_t out[CELL_SIZE];
		bool found = btree_lookup(btr, (IdType) i, &out);
		if (!found) {
			fprintf(stderr, "FAIL trial kill_after=%d: row %d missing\n", kill_after, i);
			assert(false);
		}
		assert(*(IdType*) out == i);
	}

	table_drop(btr);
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
