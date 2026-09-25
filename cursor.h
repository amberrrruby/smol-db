#ifndef CURSOR_H
#define CURSOR_H

#include <stdbool.h>
#include "btree.h"

typedef struct Cursor Cursor;

Cursor* cursor_table_start(BTree* btree);
Cursor* cursor_table_find(BTree* btree, IdType key);
bool   cursor_at_end(Cursor* cursor);
void*  cursor_get_row(Cursor* cursor);
void   cursor_advance(Cursor* cursor);
void   cursor_previous(Cursor* cursor);
void   cursor_insert(Cursor* cursor, uint8_t row[CELL_SIZE]);
void   cursor_delete(Cursor* cursor);
void   cursor_close(Cursor* cursor);
BTree* cursor_get_btree(Cursor* cursor);

#endif
