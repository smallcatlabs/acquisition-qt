# Why an item costs 3,700 bytes in the C++ application and 260 to 560 in the Rust implementation

Taken on 2026-12-30. C++: the worktree `control-021` at `1688012f`, Release, GCC, glibc, one core. Rust: `smallcatlabs/acquisition` at `76409a62f`, release build made outside its tree. "B" is bytes; "B an item" divides by the items held.

## The short answer

I loaded **the same 260,026 items** (the C++ repository's fixtures, repeated, each item with an id of its own) into both and read the allocator's bytes in use on the same machine.

| | B an item |
| --- | ---: |
| C++, as `items_benchmark` builds the items (at 26,052 items) | 3,677 |
| C++, with ids as long as they need to be (see "A correction") | 3,543 |
| Rust, the corpus loaded from its kept file | 263 |

The gap on equal terms is 3,280 B an item. It is made of:

| Cause | B an item | How known |
| --- | ---: | --- |
| 1. Properties and requirements are kept in several forms, each item with its own maps, lists and nested lists | about 1,130 | containers measured, replacement counted from declarations |
| 2. Equal texts are held once for each item (icon address, names, category, property names and values) | 1,108 | measured, by sharing them in place |
| 3. The place is copied whole into every item | about 300 | declarations |
| 4. The rest of the object: id as UTF-16 text, five more text members, containers that are nearly always empty, sockets in several forms | about 510 | declarations and measured blocks |
| 5. Each item owns several small blocks where one would do | 139 | measured, two prototypes |
| 6. Rows in a table against one heap object an item | about 65 | what is left, measured at both ends |

**One heap object for each item is not the problem.** Causes 1 to 5 can go with `Item` still an object behind a `shared_ptr`. A prototype of that form, filled from the same items, takes **329 B an item**, and a plainer one with ordinary members **469 B**.

## A correction to the C++ figure

`items_benchmark` gives each item a new id (`renumber`, `tests/items_benchmark.cpp`) by joining two strings. Qt leaves spare room in a string made that way, and the item keeps it: the id's block is 273 B. The application reads an id with `QString::fromUtf8`, which allocates the exact length; with the renumbering turned off the block is 161 B. So the benchmark overstates the application by **112 B an item**. The real account's run shows the same (244 MB of ids held, 139 MB if exact).

- Real account at a million: 3,744 reported, **about 3,630** in the application (estimated by subtracting 112).
- One call, `item.id->squeeze()`, corrects the benchmark. I have not changed it.

The benchmark also does not count two texts, because `Item` has no reader for them: the inventory id (39 B an item here) and the reasons of the legacy verdicts (53 B here). They are inside its "neither object nor text" line.

## What the Rust figure counts

"405 to 558 MB at a million" is in `audits/corpus-layout-2026-12/STEPS.md`, "The allocator, both ways (#569)", column "Held", world `owner-1000000`. It is:

- the **dirty memory of a whole program** (private pages written, read with macOS `vmmap`), not the heap in use and not the items alone;
- 405 MB for `acq-mcp` and 558 MB for `acq-desktop`, both on the mimalloc allocator, on an Apple M4;
- the reading **after the first search**. After a series of searches the same programs read 619 and 645 MB. At their worst, with one search answering while the next corpus is made, they read 816 and 746 MB, with peaks of 825 and 909 MB;
- over the owner's 44,103 items repeated 22.7 times, so the vocabulary is counted once. The audit's own allowance for that raises 387 to about 545 B an item.

The audit's figure for the items alone is **298 B an item** by the allocator's count (387 by dirty pages), at `owner-1000000`, step 5. The first cost, 7,380 B, was dirty pages at 44,008 items; the comparable allocator figure was 6,440. On my Linux run the allocator count is 263 B and the resident size 588 B: the difference is pages the load used and glibc kept.

So the two figures given to me do not count the same thing, and the mismatch **hides** part of the gap:

| | C++ 3,744 | Rust 405 to 558 |
| --- | --- | --- |
| Instrument | allocator's bytes in use | dirty pages of the process |
| The items | yes | yes |
| The program around them, freed pages the allocator keeps | no | yes |
| Indexes by id, the search's own lists | no | yes |
| Prices | the price in the item's note only | the resolved price of every item |
| Raw replies | no; freed after the load | no; in the store on disk |

What the C++ application holds beside the items, measured at 260,026 items with the application's classes:

| | B an item |
| --- | ---: |
| The refresh worker's lists and its index from id to source (`SourceExclusiveItems`) | 130 |
| The items manager's copy (`SourceKeyedItems`) | 41 |
| One search, nothing filtered out: its buckets and `VisibleIndex` | 127 |
| Added once that search is sorted by name in the by-item view: sort keys kept | 259 |

That is about 300 B an item, or 560 with the sorted by-item view, on top of the item. I did not run the whole window; each further search tab with results adds its own share.

## Budget of one item, side by side

Same 260,026 items. **C++ columns:** "in the object" is `sizeof` of the members; "in blocks" is the size of every heap block the members own, `malloc_usable_size` plus the 8-byte header, a shared block counted once. **Rust:** sizes counted from the declaration of `Fixed` (`crates/acquisition-search/src/corpus/form.rs`), whose fields add up to its 128 B; the rest are the program's own byte counts (`Corpus::bytes`).

| For what | C++ object | C++ blocks | C++ total | Rust | How Rust holds it |
| --- | ---: | ---: | ---: | ---: | --- |
| Item id | 24 | 160 | **184** | **33** | 32 raw bytes and a flag |
| Place | 344 | 45 | **389** | **1** and the cell | said once for the location; container is a byte |
| Name, type line | 48 | 98 | **146** | **8** | two numbers of shared strings |
| Base type, category, class | 72 | 119 | **191** | **12** | three numbers |
| Icon | 24 | 358 | **382** | **4** | a number |
| Properties | 168 | 1,023 | **1,191** | **11** | 4 B each, in one run for the location |
| Requirements | 72 | 427 | **499** | **6** | 4 B each, in the same run, and a level in "numbers" |
| Sockets | 72 | 24 | **96** | in "rare" | a number of a shared list |
| Modifier lines, utility lines, crucible nodes | 88 | 54 | **142** | **about 18** | 4 B a line |
| Legacy verdict | 24 | 66 | **90** | **0** | not held |
| Note, price | 80 | 1 | **81** | **14** | 4 B and a list of distinct prices for the location; note in "rare" |
| Flags, influences, numbers, padding | 80 | 4 | **84** | **42** | small numbers 20, flags 4, rarity and frame 2, run position and counts 16 |
| Shown rows and help texts C++ does not hold; first and last seen | | | 0 | **28** | five numbers and two times |
| "Rare": what few items have | | | | **21** | a side list for the location |
| Bookkeeping: reference counts, allocator header, list of items, places, table | | | **69** | **14** | where each item lies, index of ids, tables, location ids |
| Not in the program's own count | | | | **49** | the allocator's figure less the count |
| **Total** | **1,096** | | **3,543** | **263** | |

Notes on the table:

- The C++ rows add up to the measured total within 1 B; the Rust rows within 2 B. The split of Rust's one run (35.7 B) among lines, properties and requirements uses the C++ counts of each, so those three are estimates and their sum is measured.
- I did not trace Rust's last 49 B. At 26,052 items the same remainder is 297 B, so much of it looks like a fixed amount of several MB.
- An average item here has 4.2 modifier lines, 2.9 properties and 1.5 requirements. The real account has 3.7 lines and 3.3 properties.
- The object takes 1,120 B of heap with the `shared_ptr` control block (16) and the allocator header (8).

### Where C++'s 1,690 B for properties and requirements go

| | B an item |
| --- | ---: |
| `m_properties`, `m_numeric_properties`, `m_requirements`: map nodes, about 80 to 96 B an entry | 492 |
| `m_text_properties`, `m_text_requirements`: the lists | 321, of which 54 is spare capacity |
| The list of values inside each entry, one block for (nearly always) one value | 196 |
| Elemental damage list | 2 |
| The characters of names and values | 439 |
| Members in the object | 240 |

All of it is made from 617 distinct properties and 221 distinct requirements.

## What kind each difference is

**The same information, held more expensively.**
- The id: 64 hexadecimal digits as UTF-16 are 128 B of characters and 56 B of overhead. They are 32 B of information.
- Every short text is 24 B in the object and a block with 16 B of Qt header, 2 of terminator, 8 of allocator header and rounding. An item owns about 14 such blocks. UTF-16 itself costs about 370 B an item, but this stops mattering once equal texts are shared.
- Properties in three forms (text map, number map, display list), requirements in two, sockets in three. **`Item::socket_groups()` has no reader in `src/`**, only a test, and costs 40 B an item.
- Eight containers are nearly always empty and take 24 B each: influences (12% of items have any), legacy (23%), utility lines (3%), elemental damage (3%), note (1%), crucible nodes (2%), granted skills (none here).

**Held once in Rust and once for each item in C++.** Distinct values among the 26,052-item fixture world: 342 icons, 303 base types, 321 type lines, 212 names, 55 categories, 600 places, 116 legacy reasons. In the real account of 26,122 items: 2,997 icons, 2,455 base types, 5,362 names. The place is the clearest case: 344 B copied into every item, of which only the cell, the size, the container, "socketed" and the inventory id are the item's own.

**Held by C++ and not by Rust.**
- The legacy verdict (90 B). The search filter reads it for every item, the tooltip and the local control for one. Rust has no such feature.
- The affix side and the source bits of a modifier line: 8 B a line against 4. The search reads the source bits; only the copied game text reads the side.
- The numeric form of a property. The armour, DPS, level and similar filters read it for every item. Rust works numbers out from each distinct value, once a search.

**Held by Rust and not by C++.** First and last seen, rarity as a word, help texts, the displayed level rows, the resolved price of every item. So Rust's smaller figure is not from knowing less.

**Read from disk when asked.** Neither holds the raw reply. Rust's `show` of one item reads its stored body again. The C++ tooltip, details panel and copied text read `Item`. Only the full property display, the granted skills, the utility lines and the crucible headers are used for one item at a time and could be read from the store instead. Once equal values are shared this saves little, and I do not recommend it.

**Structure.** About 65 B an item: the control block, the allocator header, one or two 16-byte pointers in lists and one owned block. Rust's rows for a location are one block.

## What the Rust design depends on

| Rust | The C++ application | Needed for the saving? |
| --- | --- | --- |
| Shared values are named by a number, in tables that only grow until the next whole load | `ModLineTable` already works this way for modifier lines | Yes, and the precedent is there |
| Items are read through small handles that look values up | Callers read `Item` members and get references to `QString` and `std::map` | For causes 1, 3 and 4: the accessors change, the callers mostly do not |
| A location's items are one unchangeable body; a landed tab replaces the body | A delta replaces the source's list of `shared_ptr<Item>`; buckets, `VisibleIndex` and the selection hold the pointers | Only for the last 65 B |
| A new price writes a column beside the body | Prices are in `BuyoutManager` by id; only the note's price is in the item | No |
| The next corpus is made beside the old one; a search keeps the old alive | One set of items, changed on the main thread by row operations | No |
| A search tests each distinct value once and the items by number; the window asks for the 40 rows it shows | `Search` tests `Item` objects; the Qt model holds buckets of pointers for all rows | No for memory. It is why Rust's searches are fast |

The Qt model does not store `Item` pointers in its indexes (`ItemsModel::index` uses row numbers and a bucket's serial), but 81 source files name `Items`, `shared_ptr<Item>` or `const Item &`.

One dependency to know before touching the id: the id indexes in the worker, `VisibleIndex` and the sort keys are cheap today because Qt shares the item's own buffer. If `Item` held 32 raw bytes and `id()` made a `QString`, every index would allocate its own 160 B copy. The id type has to change everywhere at once.

## The ladder

Starting at 3,543 B an item (the fixtures, ids exact). For the real account add roughly 90 B at the start. "Measured" means I did it to the 260,026 items and read the allocator.

| Step | Saves | Leaves | Sure? | Touches | Costs |
| --- | ---: | ---: | --- | --- | --- |
| 0. Correct the benchmark's ids | (112) | 3,543 | measured | one line of `tests/items_benchmark.cpp` | nothing; saves the application nothing |
| 1. Hold equal texts once: at the end of `Item`'s constructor, exchange each text for the copy in a pool | **1,108** | 2,435 | measured; real account about 1,000 to 1,050, estimated from its text lines | `item.cpp`, a small pool beside `ModLineTable`. No reader changes | about 2 us an item in my trial, on a load of 10 us; a lock, since items are built on two threads; texts stay until the session's game data goes |
| 1a. Of that, the icon alone | 357 | | measured | one line and the pool | |
| 2. Drop `socket_groups`; build the display lists at their exact size | 94 | 2,341 | 54 measured, 40 from blocks and `sizeof` | `item.h`, `item.cpp`, one test | nothing |
| 3. The item points at one shared place and keeps only its own placement | about 304 | 2,037 | declarations | `ItemLocation` splits in two; `itemsfromwire`, `refreshworker` (`RebaseLocation` becomes one write a tab), about 85 uses of `location()` | one more pointer to follow; who owns the place must be stated |
| 4. Properties and requirements by id, each distinct one held once with its display form, search key and number | about 1,073 | 964 | containers measured, new form counted; checked by the prototype | `item.*`, a table like `ModLineTable`, `column.cpp`, `filterspec.cpp`, `itemtooltiptext.cpp`, legacy rules, about 11 test uses | a search looks through at most a few ids in place of a map of texts; I expect it to be faster and did not measure it |
| 5. The id as 32 bytes (`ItemId`) | about 152 | 812 | declarations | `buyoutmanager`, `buyoutrepo`, `visibleindex`, `sourceexclusiveitems`, `sortkey`, the control, tests | a new type through many files, and a second form for an id that is not 64 hex digits or is absent |
| 6. Type line, base, category, class, icon, size and frame behind one shared record | about 128 | 684 | declarations | `item.*` only | one more pointer to follow |
| 7. What few items have, in one optional block | about 132 | 552 | declarations; 31% of the fixtures' items need the block, a real account probably fewer | `item.*` only | accessors return an empty value where there is no block |
| 8. Sockets as eight bytes, and no table pointer that counts references | about 57 | 495 | declarations | `item.*`, the socket filter | the table's lifetime rests on the session |
| 9. All ids of an item in one block, name by number | 139 | **358** | measured: 469 against 329 for the two prototypes | `item.*` | hand-written spans in place of `std::vector` |
| **Here an item stops being an object of its own** | | | | | |
| 10. Rows for each location, handles in place of `shared_ptr<Item>` | about 65 to 95 | 263 to 290 | from the Rust figure | `Search`, `Bucket`, `ItemsModel`, `VisibleIndex`, the refresh deltas, the selection, 81 files | the application's shape |

The "leaves" column includes about 29 B for the list of items, the places and the tables, so step 9's 358 is the prototype's 329 on the ladder's terms. The estimated steps agree with the measurement: they reach 495 at step 8, and the prototype of that form measures 469 plus 29, or 498.

**The floor with an item kept as an object is about 330 B** (358 with everything counted), against 263 for rows.

### What that means for a million items in 1 GB

What stands beside the items (300 B an item, 560 with a sorted by-item view) counts against the target too.

| After step | Items | With the rest | At a million |
| --- | ---: | ---: | ---: |
| today | 3,543 | 3,840 to 4,100 | 3.8 to 4.1 GB |
| 1 and 2 | 2,341 | 2,640 to 2,900 | 2.6 to 2.9 GB |
| 4 | 964 | 1,260 to 1,520 | 1.3 to 1.5 GB |
| 8 | 495 | 795 to 1,055 | 0.8 to 1.1 GB |
| 9 | 358 | 660 to 920 | 0.7 to 0.9 GB |

These are heap bytes of the items and lists. The game data (67 MB in the real run), Qt and the window come on top.

### What I would do

Steps 1 and 2 first: they save a third for one small class, and no reader changes. Then 4, which removes the most and extends an idea the code already has, and 3. After those four an item is at 964 B and the code is simpler than now: one form of a property, one place. Steps 6 to 8 are contained in `item.*` and can wait for a reason. Step 5 is the most work for its bytes. I would not do 9 or 10 for memory; past step 8 the sort keys and the id indexes are the larger target.

If step 4 is certain to follow, step 1 can leave out property and requirement texts (438 of its 1,108 B), since step 4 removes them anyway. The ladder counts them once.

## What I could not establish

- **The real account's figures for each member.** I measured fixtures only. They have more legacy verdicts, and probably more names, than a real stash. The probe below, run by the maintainer with `--store`, would settle it.
- **A real million.** Every world here repeats a few thousand items, so shared tables look almost free. In the real 26,122 items the distinct texts other than ids cost about 160 B an item, and fall with size at a rate nobody has measured. The Rust audit has the same reservation.
- **Speed after any step.** I timed only the sharing of texts. A trial of step 4 with the benchmark's refilter lines would settle whether it speeds up the armour and DPS filters.
- **The whole application's memory** with its window, several search tabs and a refresh running, and the C++ peak during a refresh.
- **Rust's 49 B** outside its own count, and its Linux figure on mimalloc, which its programs use. My run used glibc, in the project's `corpus-bytes` example.
- I did not repeat the C++ run at a million; the million figures are from the runs in `results/mods2`.

## How it was measured

In `/tmp/claude-1001/s/009968165517/scratchpad/memgap/`:

- `probe4.cpp` is `tests/items_benchmark.cpp` with `probe.inc` (blocks by member), `proto.inc` (steps 1 and 2 in place, and the two prototypes) and `app.inc` (what stands beside the items). It was compiled with the benchmark's own flags and `-fno-access-control`, and linked against the built `libacquisition_core.a`. `probe.cpp` to `probe3.cpp` are its earlier stages. Outputs: `probe-26000.txt`, `probe2-26000.txt`, `probe2-260000.txt`, `probe3-260000.txt`, `probe4-260000.txt`.
- `mkworld.py` writes the same fixture items as responses the Rust project's `responses-world` example ingests; `rust/rustheap.py` runs its `corpus-bytes load` with a small library that prints `mallinfo2` at each checkpoint (one malloc arena). Outputs: `rust/rust-260000.txt`, `rust/rust-heap-26000.txt`, and `rust/rust-260000-default-arenas.txt` for the resident size with glibc's default arenas.
- The Rust world gives each stash as a top-level tab, without folders or parents. Item counts are equal in both (260,026).

The probe programs, the Rust build and its worlds are deleted, since they lay in memory-backed `/tmp`; the sources and outputs are kept.
