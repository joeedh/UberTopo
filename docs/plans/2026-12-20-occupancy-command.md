# A document command that marks a space as solid or empty

Status: **v2** (2026-12-20), after a pressure test by reading (see "Pressure test"). Approved by the owner on
2026-12-20, and built the same day (see "As built").

- **Builds on** [region occupancy](2026-12-19-region-occupancy.md) (DEC-028).
- **Read at:** UberTopo `7d1fa3c`, coredcc `a1b0e39` (the pin).

## Why

- forgedcc asked for it on 2026-12-20 (forgedcc `docs/plans/2026-12-20-cut-view-open-rooms.md`, "For
  ubertopo-1", commit `58cc642`). Its cut view will read the marks to leave rooms open.
- Nothing in a document can set a mark today, so a user would see no difference.

**The request:**
1. A command that marks a space solid, empty or unknown, as one undo step, also when the column is
   added. The outside is refused. Out-of-date regions are rebuilt in the same step, or refused.
2. A way to name a space: a face and a side.
3. Reading the mark on each side of a face, if it is cheap.

## The command

`ubertopo.complex.setOccupancy`, in a new header `dcc/complex_occupancy.h`.

| Input | Kind | Default |
|---|---|---|
| `face` | pointer to `ubertopo.Face` | none: required |
| `side` | enum `FRONT` 0, `BACK` 1 | `FRONT` |
| `value` | enum `UNKNOWN` 0, `SOLID` 1, `EMPTY` 2 | none: required |

- **The face names the block too,** so there is no `block` input. coredcc's pointer inputs take a path
  or an `@block(...)` text, and forgedcc's `faceAt` returns such a text.
- **Front** is the side the face's normal points to (`.f.region[0]`). For a face seen from inside a
  room, the room is in front.
- **Nothing is remembered between runs** (`NotRemembered` on every input), so a call that leaves an
  input out never gets an old one.
- **The enum numbers** are `topo::Occupancy`'s, checked with a `static_assert`.

**What it does,** as an `EditCommand<double, …>`. Everything that can be refused is refused in steps 1 to
3, before anything is committed:
1. Resolves `face` with `coredcc::resolve`, and requires a struct of type `ubertopo.Face`. The input's type
   alone doesn't ensure that: `@block(...)` text isn't resolved when it is parsed, and a reference
   without a type passes. The face's id then comes from the resolved item.
2. Refuses a column named `medium.occupancy` that is another type, whatever the value.
3. Finds the region on that side. If the regions are dirty, it finds it on a scratch copy of the complex, with
   `build_regions`. Region 0 is refused: "the space in front of this face is the outside, which is
   always empty".
4. If the regions are dirty, rebuilds them through the session.
5. If the region now has the value, stops here. `UNKNOWN` without a column is such a case, so it
   adds no column.
6. Adds the column through the session, if it is missing.
7. Calls `topo::set_occupancy` in a transaction. The operator stays a plain function over `Editor<C>`
   (DEC-027), and the column exists by then, so it can run inside one.

- **One undo step:** an `EditCommand` owns any number of transactions and undoes them together.
- **Why a scratch copy:** a commit drops the journal's redo history. If the command rebuilt first and then
  refused the outside, the content would come back, but not the redo of an edit undone before it.
- **If a later step still fails** (the real rebuild doesn't validate, say), `exec` takes back what was
  committed, and that redo history is lost. This is so for every command with several transactions.
- **`target()`** is the block that `face` belongs to. **`canRun`** also does steps 1 and 2. It doesn't
  check for the outside, which can need a rebuild.
- **Nothing to change** is a success. It still makes an undo step that does nothing, as any coredcc command
  does. On dirty regions it keeps the rebuild, so that the mark can be read.
- **Messages:** a failed rebuild and a column of another type get sentences of their own, since the editor
  gives no detail for either.

**New in `EditSession`:** `ensure_column<Def>(Grp)`, next to `rebuild_regions()` and `compact()`. It
records the barrier's handle, which a command can't do itself because `record` is private.

## Reading it back

Two read-only enum properties on `ubertopo.Face`: `occupancyFront` and `occupancyBack`, with the items
of `value`.
- A face that is gone reads `UNKNOWN`.
- They read `UNKNOWN` while the regions are dirty, for the outside too. `topo::occupancy()` says Empty
  for region 0 even then, so the getter checks `regions_dirty` first.
- Otherwise they are `topo::occupancy()` of the region on that side, so the outside reads `EMPTY`.
- They can't be written. A write would mark a whole region through one of its faces, and the command
  says that more plainly.

## Also changed

- `topo/occupancy.h`: the comment on `occupancy()` says that region 0 reads Empty also while the
  regions are dirty, and that a reader of `.f.region` must check `regions_dirty`. No behaviour changes.
- `register_complex` registers the command and the two properties.
- Docs: this plan, `docs/index.md`, and the dcc line in design 01's occupancy section.

## Costs

- Each barrier keeps a snapshot of the whole complex for undo. The first mark on a complex with dirty
  regions takes two; a later mark on clean regions takes none.
- On dirty regions the command builds them twice, once on the scratch copy.
- Complexes nobody marks keep their bytes and hashes, as before.

## Not in this plan

- Marks by primitives and modeling commands, and Booleans in documents.
- Marking several spaces in one call. A script can group calls with coredcc's undo groups.
- A collection of regions in the datapath.

## Tests

`tests/dcc/test_dcc_occupancy.cc`, on the dcc rig:
- A box inside a box (a room with walls): mark the room Empty and the walls Solid, by front and by back, with
  faces wound both ways.
  The properties read it on every face of both.
- The first mark, a later one and one on dirty regions are each one undo step. Undo restores the
  content hash from before, and redo the one from after.
- The value that is already there, and `UNKNOWN` without a column: on clean regions the hash stays; on
  dirty ones only the rebuild is kept. No column appears.
- Refused, with the hash unchanged: the outside, on clean and on dirty regions; a face that is gone; a
  deleted block; a missing `face` or `value`; a column of that name with another type, also for
  `UNKNOWN`.
- Refused as not being a face: `@block(...)` alone, a vertex path without a type, and a vertex path
  labelled `ubertopo.Face`.
- Undo an edit, be refused on dirty regions, then redo the edit: the redo works.
- `canRun` for a good face, a face that is gone and a deleted block.
- A face given as text, as `faceAt` writes it.
- Writing the properties is refused.
- While the regions are dirty, both properties read `UNKNOWN`.
- Marked, saved and loaded: the marks are the same, and can be changed.
- `test_dcc_random` gets the command as one more operation, so undo, redo and groups meet it. The rig must
  learn about it in `check_block` (which commands hold transactions), and the test in `expect_rec` and
  `probe_at` (what undo and redo must give).
- Each rule above is broken once on purpose, to see that a test fails.

## Pressure test

A fresh agent read v1 against the code, 2026-12-20. It built nothing. The two findings marked * were then
checked in the code again.

| Claim of v1 | Result |
|---|---|
| A failure changes nothing | **Broke***: a refusal after the rebuild lost the redo history |
| A pointer input narrows to `ubertopo.Face` | **Broke***: a reference without a type, or with a wrong label, passes |
| A required enum input that is left out is refused | Survived |
| `topo::set_occupancy` works inside a transaction when the column exists | Survived |
| Rebuilding regions keeps every face's row and id | Survived |
| A column and a rebuild undo and redo as part of one command | Survived |
| A command that commits nothing is harmless to undo and redo | Survived; it leaves an undo step |
| The getters may be called on a dirty complex | Survived, as `regions_dirty` is checked first |

**What changed in v2:**
- All refusals come before the first commit, with a scratch copy when the regions are dirty.
- The face is resolved and its type checked.
- `canRun`, `target()`, "nothing to change" and the messages are specified.
- More tests, and what the random test needs.

## As built

- `dcc/complex_occupancy.h` has the command, `side_occupancy()` and the registration. `complex_api.h` has the
  two properties, and `edit_command.h` has `EditSession::ensure_column<Def>(Grp)`.
- `kFaceStruct` moved to `complex_block.h`, since both headers need it.
- **The column check (step 2) is only in `canRun`.** coredcc asks `canRun` before every `exec`, so a second
  check in `edit()` could never refuse anything.
- The column check also refuses a `uint8` column with other flags or another default, because the
  editor won't add or write through one.

**Tests:**
- `test_dcc_occupancy` covers the cases above, and two marks in one undo group and regions that can't be
  rebuilt.
- `test_dcc_random` marks random sides, and adds sheets that leave the regions dirty. In its 40,000 steps
  it made 1,668 marks, 370 of them on dirty regions. 1,209 were refused, 18 of those on dirty regions with
  edits to redo, and no refusal cost a redo.
- **Rules broken on purpose:** 16 single changes, one at a time.
  - 14 were caught, most by the new test alone.
  - One was the second column check, now removed. Without the check that is left, the test fails.
  - One took away the properties' read-only flag, which changes nothing: coredcc treats a property without a
    setter as read-only.
- **MSVC:** the address sanitizer build of `test_dcc_spatial.cc` needs `/bigobj`. This isn't new, and the
  build files don't set it.
- **Runs on the final code:**
  - clang-cl Release: the 15 document tests and the 4 occupancy tests pass.
  - MSVC with the address sanitizer and litestl's write guard: the 11 document tests pass.
  - Not run: the rest of the suite, since outside `dcc/` only a comment changed; gcc and clang on Linux.
