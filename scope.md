# Storage Engine — Project Scope

A relational storage engine built from scratch in C11. Starts from the completed
B+ tree implementation and extends it into a self-contained, embeddable database:
disk-backed pages, a buffer pool with LRU eviction, WAL crash recovery, variable-length
schema, and a SQL frontend. Built to understand what SQLite and PostgreSQL's storage
layers actually do, not as a tutorial follow-along.

**Stack:** C11, no external dependencies. Test harness: assert-based C.
**Reference:** CMU 15-445 curriculum (buffer pool, B+ tree, executors, concurrency);
SQLite file format docs (page layout, WAL protocol) as design reference only.

---

## What this is — and isn't

**In scope:**
- Single-file embedded database (one `.db` file, one `.wal` file)
- Multiple tables, each backed by its own B+ tree
- Variable-length rows (slotted page layout)
- Types: `INTEGER` (int64), `REAL` (double), `VARCHAR(n)`, `BOOLEAN` (stored as INTEGER)
- WAL-based crash recovery (redo-only)
- Buffer pool with LRU-k eviction and dirty page tracking
- SQL subset: `CREATE TABLE`, `DROP TABLE`, `INSERT`, `SELECT`, `DELETE`, `UPDATE`
- `WHERE` clauses: `=`, `<`, `>`, `<=`, `>=`, `!=` on any column
- Index seek on primary key; full scan otherwise
- Primary key constraint enforced on insert
- `NOT NULL` constraint enforced on insert
- Cursor/iterator API as the public interface to scans
- Page-level reader-writer latching (concurrent reads, serialized writes)
- Clean embeddable C API (`db_open`, `db_exec`, `db_close`, cursor API)

**Explicitly out of scope:**
- Multi-statement transactions / ACID isolation
- Secondary indexes (a future stage, not part of this scope)
- Query optimizer / EXPLAIN
- JOINs, aggregates, subqueries
- Network protocol / client-server mode
- Full SQL compliance
- Slotted page layout (deferred to Iteration 2 — fixed-size rows used through Iteration 1)
- MVCC / snapshot isolation (requires transaction IDs, undo log, vacuum — a separate project)

---

## Architecture — layer model

```
┌─────────────────────────────────────────────┐
│              SQL Frontend                   │  tokenizer → parser → executor
├─────────────────────────────────────────────┤
│              Schema Catalog                 │  table defs, column types, pk
├─────────────────────────────────────────────┤
│         Cursor / Iterator API               │  public scan interface
├─────────────────────────────────────────────┤
│            B+ Tree Engine                   │  insert / lookup / delete / scan
├─────────────────────────────────────────────┤
│           Slotted Page Layer                │  variable-length record encoding
├─────────────────────────────────────────────┤
│         Buffer Pool (LRU-k, pin/unpin)      │  in-memory frame cache
├─────────────────────────────────────────────┤
│    WAL  ←→  Pager (pread/pwrite, freelist)  │  durability + disk I/O
└─────────────────────────────────────────────┘
```

No layer may reach upward. The B+ tree calls the buffer pool, never the SQL frontend.
The cursor API is the only interface between the executor and the tree.

---

## Component specifications

### 1. Pager + Free List

The pager wraps a single `.db` file. Pages are fixed-size (4096 bytes, matching OS
page size). Page 0 is the schema catalog page; page 1+ are data pages.

Free list: a singly-linked list of freed page numbers stored in page 0's header.
`pager_alloc()` checks the free list before extending the file.
`pager_free(page_no)` pushes to the free list.

The pager is not called directly by the B+ tree — all access goes through the buffer pool.

### 2. Buffer Pool

Fixed-size frame array (configurable, default 64 frames). Each frame holds one page.

- **Page table:** hash map of `page_no → frame_id` for O(1) lookup.
- **LRU-k eviction:** track last-k access timestamps per frame; evict the frame with
  the oldest k-th most recent access. k=2 is sufficient; it avoids the one-time scan
  problem that plagues plain LRU.
- **Pin/unpin:** callers pin a page before use, unpin when done. Pinned frames are not
  evictable. The B+ tree pins the pages it holds during a traversal.
- **Dirty tracking:** mark a frame dirty on write; flush to disk on eviction and on
  checkpoint. A dirty frame may only be flushed if `page_lsn <= flushed_lsn` (WAL rule).

API:
```c
FrameID  bp_pin(PageNo);
void     bp_unpin(FrameID, bool dirty);
Page*    bp_get_page(FrameID);
void     bp_flush_all(void);
```

### 3. WAL (Write-Ahead Log)

Append-only `.wal` file. Redo-only (no undo log needed given our single-writer model).

Log record format (fixed-size header):
```
[ LSN (8B) | page_no (4B) | page_lsn_before (8B) | page_image (4096B) ]
```

Protocol:
1. Before modifying a page, write the log record and `fsync` the WAL file.
2. Update the page's `page_lsn` to the new LSN.
3. A dirty page may only be flushed to the `.db` file if its `page_lsn <= flushed_lsn`.
4. Checkpoint: flush all dirty pages, write a checkpoint LSN record, truncate the WAL.

Recovery on startup:
1. Read the WAL from the last checkpoint LSN forward.
2. For each log record, if the page's on-disk `page_lsn < record's LSN`, replay the
   page image. Detect partial/torn writes by a checksum on each log record header.
3. Once replay is complete, open normally.

### 4. Slotted Page Layout

Replaces the fixed-size cell array from the B+ tree iteration.

```
[ node_type | is_root | parent_ptr | slot_count | free_space_ptr ]
[ slot[0]: offset, length ]
[ slot[1]: offset, length ]
...
[ ... free space ... ]
[ record[n-1] ]
...
[ record[0] ]
```

Slots grow from the top of the page body downward; records grow from the bottom upward.
Insertion: place record at `free_space_ptr - record_len`, write slot at `slot[slot_count]`,
increment `slot_count`, advance `free_space_ptr`.

Deletion: zero the slot's length (tombstone), compact lazily on split or on explicit
`page_compact()` call. No immediate reorganization.

The B+ tree's binary search operates on slot keys, not raw byte offsets.

### 5. Schema Catalog

Page 0 stores table definitions in a fixed-format region:

```
[ table_count (2B) ]
[ table[0]: name (64B), root_page_no (4B), col_count (2B), col[0..n] ]
...
```

Column descriptor:
```
[ name (32B) | type (1B) | max_len (2B) | flags (1B: NOT NULL, PRIMARY KEY) ]
```

On `CREATE TABLE`: validate, assign a new root page, write to page 0, flush.
On `DROP TABLE`: mark the table slot as deleted, add its pages to the free list.

The catalog is always pinned in the buffer pool (never evicted).

### 6. B+ Tree Engine

The existing implementation, adapted:
- Replace direct `Page*` access with `bp_pin(page_no)` / `bp_unpin(frame_id, dirty)`.
- Replace fixed-size cell access with slotted page API.
- Add `page_lsn` field to each page header; update on every write via WAL.
- Key type is `int64_t` (primary key column); value is the full serialized row.
- Rightmost child pointer for internal nodes stored as before.

No structural change to split/merge logic — it already works.

### 7. Cursor / Iterator API

```c
typedef struct Cursor Cursor;

Cursor* cursor_table_start(Table*);
Cursor* cursor_table_find(Table*, int64_t key);
bool    cursor_at_end(Cursor*);
Row*    cursor_get_row(Cursor*);
void    cursor_advance(Cursor*);
void    cursor_insert(Cursor*, Row*);
void    cursor_delete(Cursor*);
void    cursor_close(Cursor*);
```

The executor only touches tables through cursors. The cursor owns the pin on the current
leaf page; it unpins on advance and on close.

Reverse scan: `cursor_prev()` via the doubly-linked leaf chain (implement doubly-linked
list in this iteration — it was deferred from the B+ tree project).

### 8. SQL Frontend

**Tokenizer:** hand-written, no external lexer. Produces a flat token array.
Tokens: keyword, identifier, integer literal, real literal, string literal, punctuation.

**Parser:** recursive descent. Produces a statement union:
```c
typedef union Stmt {
    CreateTableStmt;
    DropTableStmt;
    InsertStmt;
    SelectStmt;   // with optional WhereClause
    DeleteStmt;
    UpdateStmt;
} Stmt;
```

**Executor:**
- `CREATE TABLE` → catalog write.
- `DROP TABLE` → catalog delete + free pages.
- `INSERT` → type-check values against schema, serialize row, `cursor_insert`.
- `SELECT` → if WHERE on pk and op is `=`, `cursor_table_find`; otherwise full scan
  with filter. Project requested columns.
- `DELETE` → scan with filter, `cursor_delete`.
- `UPDATE` → scan with filter, delete + reinsert (simplest correct approach).

Error handling: return typed error codes, not `exit()`. The caller (REPL or test) decides
what to do with errors.

**REPL:**
```
db> CREATE TABLE users (id INTEGER PRIMARY KEY, name VARCHAR(64), age INTEGER NOT NULL);
db> INSERT INTO users VALUES (1, 'alice', 22);
db> SELECT * FROM users WHERE id = 1;
1 | alice | 22
db> .exit
```

Meta-commands (`.exit`, `.tables`, `.schema <table>`) handled before SQL parsing.

### 9. Page-Level Reader-Writer Latching

Each buffer pool frame carries a `pthread_rwlock_t`.

- Readers acquire `rdlock` before reading a page, release on unpin.
- Writers acquire `wrlock` before any page modification, release on unpin.
- The B+ tree's traversal holds reader locks on internal nodes while descending;
  upgrades to writer lock only on the leaf (and parent, on split).
- The catalog page uses a separate mutex (always pinned, never evicted).

This enables concurrent `SELECT` queries with serialized `INSERT`/`DELETE`/`UPDATE`.
It is not full concurrency control — there is no deadlock detection. The locking order
(always top-down in the tree) prevents deadlock by construction.

---

## SQL subset grammar (informal)

```
stmt         := create_table | drop_table | insert | select | delete | update
create_table := CREATE TABLE name ( col_def (, col_def)* )
col_def      := name type [NOT NULL] [PRIMARY KEY]
type         := INTEGER | REAL | VARCHAR ( n ) | BOOLEAN
drop_table   := DROP TABLE name
insert       := INSERT INTO name VALUES ( val (, val)* )
select       := SELECT col_list FROM name [where_clause]
col_list     := * | name (, name)*
delete       := DELETE FROM name [where_clause]
update       := UPDATE name SET name = val (, name = val)* [where_clause]
where_clause := WHERE name op val
op           := = | != | < | > | <= | >=
val          := integer | real | string | TRUE | FALSE | NULL
```

---

## Test strategy

- **Unit tests:** one `.c` file per component (buffer pool, WAL, slotted page, catalog,
  cursor, parser, executor). Assert-based, no external deps.
- **Integration tests:** end-to-end SQL strings through the REPL layer; assert on output.
- **Crash recovery test:** write N rows, kill process mid-write with `raise(SIGKILL)`,
  reopen, assert all committed rows are present and no partial rows exist.
- **Concurrency test:** N reader threads + 1 writer thread running concurrently;
  assert no torn reads. Run under ThreadSanitizer.

---

## Resume bullet (target)

> Built a relational storage engine from scratch in C11: B+ tree with slotted-page
> variable-length records, LRU-k buffer pool, WAL crash recovery with partial-write
> detection, and a recursive-descent SQL frontend (SELECT / INSERT / DELETE / UPDATE /
> CREATE TABLE). Supports concurrent reads via page-level reader-writer latching.
> Zero external dependencies.
