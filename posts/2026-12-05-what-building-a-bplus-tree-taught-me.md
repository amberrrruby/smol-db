---
layout: post
title: "What building a B+-tree storage engine taught me"
date: 2026-12-05
---

So I was in a recitation session for a data structures course, and learned about this data structure called the B-tree.
Tutor said "no one is building one from scratch because it's too damn difficult to get it right".
I thought "how difficult could it be", and so I started getting my hands dirty a few weeks before my third semester starts.
Initially I found [this tutorial](https://cstack.github.io/db_tutorial/), which builds a mini clone of SQLite, and I kind of followed along.
With some assistance from Claude the Clanker, my vague memory from the recitation and some online reading, I also managed to expand that to support deletion as well
Then I managed to "finish" (you'll see why) the data structure part just before Week 1 of the semester.

To make things even more "fun", I thought why not add more stuff on to it?
So I then thought of including a mini buffer pool implementation (first with clock algorithm eviction, then LRU-2), a WAL, a free list for pages, supporting a flexible schema and multiple tables, a cursor API, then finally a SQL frontend.
(And as you might have expected, Claude came up with these ideas.)
Hence this somewhat became "baby's first steps of systems programming".
Did I manage to deliver all of them? Maybe.
Did I manage to *learn* what are the workings behind each feature proposed?
But oh boy, if there's a list of my takeaways from this project, "knowing how does a B+-tree work" or "how does a buffer pool work" would sit way at the bottom of the list.
I would like to invite you to take a look at the codebase itself - it would perhaps make fantastic material for a book called "Red Flags in Software Engineering".
I'll tell you why, and also what's on the top of the list.

For context, the current state of the codebase does not compile.
The entry point executable `./sql/repl.exe` was generated before I tried integrating the buffer pool into existing codebase.
I have also committed the executable if you want to play around with it.
But if you want to compile it on your machine, you might have to go back a commit or two.
(Mine's compiled on WSL)

# I. Tests, tests, tests!

Looking back I couldn't comprehend why I thought overlooking this was a good idea.
For almost the whole of "iteration 1" of the project (iteration 0 was building the B+-tree), I delegated test cases to Claude and said "OK I'll just learn how does this work, you generate the tests".
Perhaps I forgot to also add "make no mistakes", because **it definitely caused a lot of trouble**.
If it's not because of the huge break I took, and went through a software engineering course that made me more conscious about how I should look at software development, I would simply continue sit on the ticking time bomb thinking "this is fine".

Back from the break, I continued with the SQL executor.
And because I had some (tiny but non-zero) experience messing with parsers and interpreters,
I thought I'd do the bulk of the work by myself, only using Claude when I need a sanity check.

And that included writing tests myself. Little did I know I was just about to trigger a chain reaction that might drive me crazy.



# II. "Messy is fine; wrong is not"

(About APIs, abstractions, code structure, refactoring)
Similarly I could not comprehend how I'm able to say this with a flat face.
Messy is NOT fine, and wrong is definitely not as well.

In the B+-tree data structure implementation, one can find multiple related instances.
There's casually 500+ lines in `btree_delete`, copied codeblocks, and a stray duplicate definition of `Pager` that I did not catch for 3 whole months.

Exception handling are also not planned out well.
This is especially annoying in a language like C, where exceptions aren't "really a native thing" and the programmer has to figure out how to pass the message upwards.
And as a consequence of being too shortsighted, some exceptions that were below the executor would simply terminate the program as if they were assertion errors.

Another takeaway I've had, is the importance of abstractions.
When I had to move from fixed size rows and fixed schemas to variable schemas (not truly variable, you'll see why), the fact that so much is hardcoded into the B+-tree logic makes everything difficult to modify.
The original tutorial used a schema like this:

```c
typedef struct {
    uint32_t id; // Primary key.
    char username[32];
    char email[255];
} Row;
```

And in too many places of the codebase, I did the following:

```c
uint32_t key = *(uint32_t*) row;

// Which was worse than
uint32_t key = (Row*) row->id;

// Which might still be worse than this?
IdType key = row_get_id(row);
```

The fact that this is so embedded in the codebase restrained my attempt of supporting truly variable schemas - if the primary key is not in the first row, and if it's not an integer type, it will be rejected.

# III. Working in a C codebase

(About headers, C funky stuff, struct padding grr)
If you're slightly experienced in working in a C codebase, just reading the headers and includes would send you vomitting for days.
On top of the multiple issues mentioned above, not planning and separating layers well definitely contributed to the import mess.

(Oh right, and mention error handling)


# IV. Organizing a human brain

(About having a reference to the B+-tree implementation, being able to reason about it)

# V. Always not enough observability...

(About debugging)

Following the stray byte story above, if I didn't think of dumping the whole page and inspecting its contents I might just get stuck for another 3 hours.
Claude may or may not have caught it, or worse, hallucinate.



# VI. Tooling

(About build tools, GDB, libraries for above etc.)

Transitioning from a "single-file" project to a codebase with multiple components, I had almost no tools set up when I did so.
I wasn't aware of CMake, not even GDB (was told to install that for a course later on).

So I manually copy-pasted the long compile command every time, and of course that occassionally wasted me a few ten minutes because I forgot about linker errors.

# VII. Is AI a good tool for learning?

(About generating stuff)

I have no idea to be honest. I used Sonnet 4.6 (I think...) throughout the project, but only through the `claude.ai` webpage.
So I literally copy-pasted blocks of code, pasted whole Markdown files of context to move on to whatever I'm working on next.
A few bugs that should be caught earlier downstream aren't covered, and as I add more logic,
the false sense of security sets in more, until holes open up.

As an example, I was attempting to integrate the buffer pool into the current B+-tree implementation,
after finishing the REPL (which was already quite tiring after that itself surfaced a set of bugs).
I had to substitute all places where `pager_get_page` is used, with pin-unpin pairs, which itself is already quite a risky task.
Forget one unpin? Good luck grepping the 90+ sites finding where you've lost it, and tracing through early returns (that's how I learned about `goto`s the painful way).
What's worse: because I wrote the B+-tree operations in a recursive manner, I had to increase the maximum pin-count to address that.

But here's the thing: I had to read and reason through the B+-tree logic again to replace the calls. At that point I found a correctness bug in the B+-tree itself, and obviously I'm surprised because it was not caught by tests.
(But as a small scale the DB should still work, as long as the B+-tree doesn't grow to 3 levels or more...)
And that was just shortly after I found the careless mistake of not zeroing the page while freeing - this issue could've easily covered up the previous issue, unnoticed with tests that don't cover enough.

Realizing that I missed such an obvious case and having too much faith on AI work did mentally set me back a bit.
And by the time I had to cleanup `test_btree.c`, which had more than 30+ call sites, I gave up because I felt that the time spent isn't worth it anymore.

