/**
 * gcc -std=c11 -Wall -Wextra -Wpedantic -g
 * sql/repl.c sql/executor.c sql/tokenizer.c sql/parser.c
 * btree.c cursor.c wal.c crc32.c buffer_pool.c utils.c
 * -o sql/repl.exe 2> err.txt
 */

#include "repl.h"

static const char EMPTY_TABLE_NAME[MAX_TABLE_NAME_LENGTH] = { 0 };
int main(int argc, char* argv[]) {
	// If an argument is provided, it should be the DB file to open.
	Pager* pager;
	if (argc == 2) {
		const char* path = argv[1];
		bool file_existed = access(path, F_OK) == 0;
		pager = pager_open(path);
		bp_init(pager);
		if (!file_existed) {
			btree_init(pager);
			catalog_init();
		}
	} else if (argc == 1) {
		remove("_smol_db_repl_session.db");
		remove("_smol_db_repl_session.db.wal");
		pager = pager_open("_smol_db_repl_session.db");
		bp_init(pager);
		btree_init(pager);
		catalog_init();
	} else {
		fprintf(stderr, "Expected only one filepath argument.");
		return 1;
	}

	char buffer[1024] = { 0 };
	puts("\n==== smol db REPL ====");
	while (true) {
		printf("\n[db]> ");
		fflush(stdout);
		if (!fgets(buffer, sizeof(buffer), stdin)) {
			// EOF (Ctrl+D)
			break;
		}
		buffer[strcspn(buffer, "\n")] = '\0';

		if (buffer[0] == '\0') { continue; }

		printf("REPL got: %s\n", buffer);
		if (strcmp(buffer, ".exit") == 0) {
			puts("\n==== REPL shutting down. ====\n");
			break;
		} else if (strcmp(buffer, ".tables") == 0) {
			puts("\n==== Tables available in this session: ====\n");
			Page* catalog_page = global_catalog_page;
			uint8_t num_tables = 0;
			for (uint8_t i = 0; i < CATALOG_PAGE_MAX_ENTRY_COUNT; i++) {
				CatalogEntry const* ce = catalog_page_get_entry_star(catalog_page, i);
				if (memcmp(ce->td.name, EMPTY_TABLE_NAME, MAX_TABLE_NAME_LENGTH) != 0) {
					printf("| %d: %s\n", i, ce->td.name);
					num_tables++;
				}
			}
			printf(
				"(%d table%s listed.)\n",
				num_tables,
				num_tables == 1 ? "" : "s"
			);
		} else if (strncmp(buffer, ".schema ", 8) == 0) {
			const char* table_name = buffer + 8;
			printf("\n==== Schema for table `%s`: ====\n\n", table_name);
			CatalogEntry const* ce = catalog_find_entry(pager, table_name);
			if (!ce) {
				printf("Table `%s` not found.\n", table_name);
			} else {
				for (uint16_t i = 0; i < ce->td.column_count; i++) {
					ColumnDefinition const* col = &(ce->td.columns[i]);
					printf("| %s\ttype=%d\tflags=%d\n", col->name, col->type, col->flags);
				}
			}
		} else {
			ExecResult result = execute(
				pager,
				buffer,
				print_row_callback,
				NULL
			);
			if (result.status != EXEC_OK) {
				printf("\nexecutor error: \n%s\n", result.message);
			} else {
				puts("(Query executed successfully.)");
			}
		}
	}
	bp_flush_all();
	pager_close(pager);
	if (argc == 2) {
		char wal_path[1024];
		snprintf(wal_path, sizeof(wal_path), "%s.wal", argv[1]);
		remove(wal_path);
	} else if (argc == 1) {
		remove("_smol_db_repl_session.db");
		remove("_smol_db_repl_session.db.wal");
	}
	return 0;
}
