int main(int argc, char* argv[]) {
	// If an argument is provided, it should be the DB file to open.
	Pager* pager;
	if (argc == 1) {
		pager = TODO;
	} else if (argc == 0) {
		pager = pager_open("_smol_db_repl_session.db");
	} else {
		fprintf(stderr, "Expected only one filepath argument.");
		return 1;
	}

	while (true) {

	}
	pager_close(pager);
}
