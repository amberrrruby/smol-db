#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define COLUMN_USERNAME_SIZE 32
#define COLUMN_EMAIL_SIZE 255
#define sizeOfAttribute(Struct, Attribute) sizeof(((Struct*)0)->Attribute)
#define TABLE_MAX_PAGES 100

const uint32_t ID_SIZE = sizeOfAttribute(Row, id);
const uint32_t USERNAME_SIZE = sizeOfAttribute(Row, username);
const uint32_t EMAIL_SIZE = sizeOfAttribute(Row, email);
const uint32_t ID_OFFSET = 0;
const uint32_t USERNAME_OFFSET = ID_OFFSET + ID_SIZE;
const uint32_t EMAIL_OFFSET = USERNAME_OFFSET + USERNAME_SIZE;
const uint32_t ROW_SIZE = ID_SIZE + USERNAME_SIZE + EMAIL_SIZE;

const uint32_t PAGE_SIZE = 4096;
const uint32_t ROWS_PER_PAGE = PAGE_SIZE / ROW_SIZE;
const uint32_t TABLE_MAX_ROWS = ROWS_PER_PAGE * TABLE_MAX_PAGES;

typedef struct {
	uint32_t numRows;
	void* pages[TABLE_MAX_PAGES];
} Table;

Table* newTable();
void* rowSlot(Table*, uint32_t);
void freeTable(Table*);

Table* newTable() {
	Table* tb = (Table*)malloc(sizeof(Table));
	table->numRows = 0;
	for (uint32_t i = 0; i < TABLE_MAX_PAGES; i++) {
		tb->pages[i] = NULL;
	}

	return tb;
}

void freeTable(Table* tb) {
	for (int i = 0; table->pages[i]; i++) {
		free(table->pages[i]);
	}
	free(table);
}

void* rowSlot(Table* table, uint32_t rowNum) {
	uint32_t pageNum = rowNum / ROWS_PER_PAGE;
	void* page = table->pages[pageNum];
	if (page == NULL) {
		// Allocate memory only when we try to access page
		page = table->pages[pageNum] = malloc(PAGE_SIZE);
	}
	uint32_t rowOffset = rowNum % ROWS_PER_PAGE;
	uint32_t byteOffset = rowOffset * ROW_SIZE;
	return page + byteOffset;
}


typedef struct {
	char* buffer;
	size_t bufferLength;
	ssize_t inputLength;
} InputBuffer;

InputBuffer* newInputBuffer();
void readInput(InputBuffer*);
void closeInputBuffer(InputBuffer*);

InputBuffer* newInputBuffer() {
	InputBuffer* inputBuffer = (InputBuffer*) malloc(sizeof(InputBuffer));
	inputBuffer->buffer = NULL; inputBuffer->bufferLength = 0; inputBuffer->inputLength = 0;

	return inputBuffer;
}

void readInput(InputBuffer *ib) {
	char buffer[1024];

	if (fgets(buffer, sizeof(buffer), stdin) == NULL) {
		fprintf(stderr, "Error reading input.\n");
		exit(EXIT_FAILURE);
	}

	size_t len = strlen(buffer);

	if (len > 0 && buffer[len - 1] == '\n') {
		buffer[--len] = '\0';
	}

	free(ib->buffer);
	ib->buffer = malloc(len + 1);
	memcpy(ib->buffer, buffer, len + 1);
	ib->bufferLength = len + 1;
	ib->inputLength = len;
}

void closeInputBuffer(InputBuffer* ib) { free(ib->buffer); free(ib); }


typedef struct {
	uint32_t id;
	char username[COLUMN_USERNAME_SIZE];
	char email[COLUMN_EMAIL_SIZE];
} Row;

void printRow(Row*);
void serializeRow(Row*, void*);
void deserializeRow(void*, Row*);

void printRow(Row* row) {
	printf("(%d, %s, %s)\n", row->id, row->username, row->email);
}

void serializeRow(Row* source, void* destination) {
	memcpy(destination + ID_OFFSET, &(source->id), ID_SIZE);
	memcpy(destination + USERNAME_OFFSET, &(source->username), USERNAME_SIZE);
	memcpy(destination + EMAIL_OFFSET, &(source->email), EMAIL_SIZE);
}

void deserializeRow(void* source, Row* destination) {
	memcpy(&(destination->id), source + ID_OFFSET, ID_SIZE);
	memcpy(&(destination->username), source + USERNAME_OFFSET, USERNAME_SIZE);
	memcpy(&(destination->email), source + EMAIL_OFFSET, EMAIL_SIZE);
}


typedef enum {
	META_COMMAND_SUCCESS,
	META_COMMAND_UNRECOGNIZED_COMMAND
} MetaCommandResult;

typedef enum {
	PREPARE_SUCCESS,
	PREPARE_UNRECOGNIZED_STATEMENT
} PrepareResult;

MetaCommandResult doMetaCommand(InputBuffer*, Table*);

MetaCommandResult doMetaCommand(InputBuffer* ib, Table* tb) {
	if (strcmp(ib->buffer, ".exit") == 0) {
		closeInputBuffer(ib);
		freeTable(tb);
		exit(EXIT_SUCCESS);
	} else {
		return META_COMMAND_UNRECOGNIZED_COMMAND;
	}
}


typedef enum {
	STATEMENT_INSERT,
	STATEMENT_SELECT
} StatementType;

typedef struct {
	StatementType type;
	Row rowToInsert; // only used by insert statements
} Statement;

PrepareResult prepareStatement(InputBuffer*, Statement*);
ExecuteResult executeInsert(Statement*, Table*);
ExecuteResult executeSelect(Statement*, Table*);
ExecuteResult executeStatement(Statement*, Table*);

PrepareResult prepareStatement(InputBuffer* ib, Statement* statement) {
	if (strncmp(ib->buffer, "insert", 6) == 0) {
		statement->type = STATEMENT_INSERT;
		int argsAssigned = sscanf(
			ib->buffer,
			"insert %d %s %s",
			&(statement->rowToInsert.id),
			statement->rowToInsert.username,
			statement->rowToInsert.email
		);
		if (argsAssigned < 3) {
			return PREPARE_SYNTAX_ERROR;
		}
		return PREPARE_SUCCESS;
	}
	if (strcmp(ib->buffer, "select") == 0) {
		statement->type = STATEMENT_SELECT;
		return PREPARE_SUCCESS;
	}

	return PREPARE_UNRECOGNIZED_STATEMENT;
}

ExecuteResult executeInsert(Statement* stmt, Table* tb) {
	if (tb->numRows >= TABLE_MAX_ROWS) {
		return EXECUTE_TABLE_FULL;
	}

	Row* rowToInsert = &(stmt->rowToInsert);

	serializeRow(rowToInsert, rowSlot(tb, tb->numRows));
	tb->numRows += 1;

	return EXECUTE_SUCCESS;
}

ExecuteResult executeSelect(Statement* stmt, Table* tb) {
	Row row;
	for (uint32_t i = 0; i < tb->numRows; i++) {
		deserializeRow(rowSlot(tb, i), &row);
		printRow(&row);
	}

	return EXECUTE_SUCCESS;
}

ExecuteResult executeStatement(Statement* stmt, Table* tb) {
	switch (statement->type) {
		case (STATEMENT_INSERT):
			return executeInsert(stmt, tb);
		case (STATEMENT_SELECT):
			return executeSelect(stmt, tb);
	}
}


void printPrompt();
int main(int, char**);

void printPrompt() { printf("db > "); }

int main(int argc, char* argv[]) {
	Table* table = newTable();
	InputBuffer* inputBuffer = newInputBuffer();

	while (1) {
		printPrompt();
		readInput(inputBuffer);

		if (inputBuffer->buffer[0] == '.') {
			switch (doMetaCommand(inputBuffer)) {
				case (META_COMMAND_SUCCESS):
					continue;
				case (META_COMMAND_UNRECOGNIZED_COMMAND):
					printf("Unrecognized command '%s'\n", inputBuffer->buffer);
					continue;
			}
		}

		Statement statement;
		switch (prepareStatement(inputBuffer, &statement)) {
			case (PREPARE_SUCCESS):
				break;
			case (PREPARE_SYNTAX_ERROR):
				printf("Syntax error - couldn't parse statement.\n");
				continue;
			case (PREPARE_UNRECOGNIZED_STATEMENT):
				printf("Unrecognized keyword at start of '%s'.\n", inputBuffer->buffer);
				continue;
		}

		switch (executeStatement(&stmt, tb)) {
			case (EXECUTE_SUCCESS):
				printf("Executed.\n");
				break;
			case (EXECUTE_TABLE_FULL):
				printf("Error: Table full.\n");
				break;
		}
	}
}
