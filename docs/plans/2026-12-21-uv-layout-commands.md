# Commands that list, delete and rename UV layouts

Status: **v2, built** (2026-12-21), after a pressure test and the owner's approval ("yes to 1 and 2.").

- **Asked by** forgedcc (`docs/plans/2026-12-20-c4b-image-textures.md`, "For ubertopo-1", 2). This is stage 2 of
  [the UV commands](2026-12-20-uv-commands.md).
- **Ready for it:** the complex carries render geometry, so coredcc accepts an active UV set on one.
- **In the way:** the editor can't undo removing or renaming a column.

## One barrier for several columns

`Editor::edit_columns(edits, id)` takes a list of edits, each one of:
- **Add:** as `add_column` now;
- **Remove:** a dynamic column, by group and name;
- **Rename:** a dynamic column, from one name to another in its group.

How it works:
- **All or nothing.** The whole list is checked before anything is written, so a refusal costs no redo history. Refused:
  - an Add whose name holds a column of another type, default or flags. One that matches exactly is dropped from the
    list, and a list with nothing left is Ok with no transaction, as `add_column` is today;
  - a Remove or Rename of a builtin or missing column, or of one that holds geometry references;
  - a Rename to a name that is taken, and two edits of one name.
- **One transaction, one snapshot.** Undo restores the snapshot, as for every barrier.
- **Redo runs the list again** and restores the schema stamp of each group that the first run recorded, as `add_column`
  does for its one group.
- **A rename is a new function in litestl,** `AttrGroup::rename(from, to)`, for dynamic columns. It keeps the column's
  pages, stamps and place, so it costs nothing in time or memory. Copying the column in UberTopo would need no litestl
  change, but it would double the layout's memory and lose the column's mixing policy.
- **`add_column` becomes a list of one.** `OpKind::AddColumn` goes, and `EditColumns` takes its place. Journals aren't
  saved, so no file holds the old kind.
- **Caches are kept,** in both directions. The triangles, grid and BVH read none of these columns. Today the undo of an
  added column rebuilds all three, which on the daylit road means about 2 s of triangulating.
- **Where:** a new `topo/edit/editor_impl_columns.h`, because two of the editor's files are near the 40 KB limit.

### Adding layouts gets cheaper too

- **A first unwrap takes 2 transactions in place of up to 6,** and one snapshot in place of five. The command adds every
  column that its options need in one call. One function in `uv/` lists those columns, for the command and for
  `uv::unwrap`. `page` is among them only when packing.
- **`create_layout(Editor&)`** adds its three columns in one barrier.
- **`UnwrapReport`:** `columns_added` counts columns, as now. `undo_steps` becomes the number of transactions.
- **`CLAUDE.md`** says each added column is its own undo step, as the owner accepted (W17). That note would become:
  "An operation that adds columns takes one undo step for all of them, plus one for its values."

### What a delete or rename costs

- Its snapshot counts as a whole copy of the complex in coredcc's 256 MB history, though most pages are shared. On a
  complex of more than about 250 MB, one delete or rename drops the older undo steps.
- A record that holds only the changed columns would avoid that. It needs more changes in litestl, so it is left for
  when it is needed.

## The commands

| Command | Inputs | Outputs |
|---|---|---|
| `ubertopo.complex.listLayouts` | `block` | `layouts` (a list of names, in byte order), `active` (a name, or empty), `unnameable` (a count) |
| `ubertopo.complex.deleteLayout` | `block`, `layout` | `wasActive` |
| `ubertopo.complex.renameLayout` | `block`, `layout`, `name` | `wasActive` |

- **List** is a plain command with `NoUndo`, not an `EditCommand`, which could clear undo history. `active` is given only
  if a layout has that name.
- **A name with a NUL:** the core API or a damaged file can make such a layout, and coredcc stops the program on one. The
  list leaves it out, and a third output, `unnameable`, counts them.
- **Delete** removes every column of the layout in every group: coord, seam, pin, chart, page, and any role a newer
  version added.
- **Rename** renames the same columns.
- **The active set:** if the layout is the active UV set, `core.attribute.setActive` runs as a sub-command. It clears the
  name after a delete, and writes the new one after a rename. One undo takes both back.
  - `register_complex` registers that command, since a host need not have.
  - If coredcc couldn't read the block's active names (a file from a newer version), it reports none. The layout is still
    deleted or renamed, and the unread names stay as they are.
  - If a name was left active with no layout behind it, renaming a layout to that name makes the layout active.
- **What doesn't follow a rename:** a shader node that names the layout. forgedcc keeps that name as plain text.

Refused, before anything is written:
- no layout of that name;
- for a rename: an empty name, one with a NUL, the name it has already, and a name under which any `uv.<name>.` column
  exists, a layout or not;
- a column of the layout that holds geometry references (from a newer version);
- a frozen complex.

## Stages

One stage, in this order: `AttrGroup::rename` in litestl, with its tests; `edit_columns` with its tests; the users of `add_column`; the three commands.

- **litestl:** the commit goes to a feature branch there, and has to be pushed before UberTopo's CI can fetch it.
  UberTopo's submodule pointer then moves to it, and a host that supplies its own litestl needs the new function too.

## Tests

- **`edit_columns`,** against the same edits made directly on a copy: hash equal after the edit, the undo and the redo.
  Lists that mix all three kinds and several groups; each refusal, with the redo side kept; later transactions undone
  and redone across it; an attribute's values kept by a rename.
- **Caches:** adding, removing and renaming a column, with undo and redo, triangulates nothing.
- **A random sequence** of column edits, value writes, new vertices, undo and redo, in `test_edit_columns` (push tier).
  It is apart from the editor's random test, whose recorded hashes stay.
- **Existing tests that count transactions** change: `test_uv_layout` and `test_dcc_unwrap`.
- **The commands:** one undo step each, with the active set, and without; both refusals and outputs; names to escape;
  save and load after a rename; a
  host without coredcc's scene types; an active name that no layout has; a layout whose name holds a NUL.
- **RenderGeometry:** after a delete, `uv:<name>` is no longer given; after a rename, the new name has the same values.
- **`test_dcc_random`** (full tier) deletes and renames layouts between its other steps.
- **Bytes:** a first unwrap holds one snapshot.

## The owner's decisions (2026-12-21)

1. **The litestl change:** add `AttrGroup::rename` and push it to a feature branch there. Approved.
2. **`CLAUDE.md`:** change the note on undo steps. Approved.

## Pressure test (2026-12-21)

A fresh-context agent read v1 against the code, without building anything. The undo design holds: neighbouring
transactions, stamps, hashes and the render geometry's version all stay right.

| # | Severity | Finding | Change |
|---|---|---|---|
| B1 | Blocker | Listing a layout whose name holds a NUL stops the host | Left out, and counted |
| M1 | Major | Adding a column that exists must stay Ok | Dropped from the list |
| M2 | Major | A rename by copying costs memory and loses the mixing policy | `AttrGroup::rename` in litestl |
| M3 | Major | Undo would rebuild every cache | Kept |
| M4 | Major | v1's steps gave 3 transactions, not 2 | One call adds every column |
| M5 | Major | Nothing registers `setActive` for a complex | `register_complex` does |
| M6 | Major | The cost to coredcc's history wasn't stated | Stated |
| m1–m9 | Minor | Tests and comments that count transactions, pinned hashes, unread and stale active names, other groups, file sizes | Taken |

## As built (2026-12-21)

- **litestl:** `da28365`, on its `master`.
- **Caches:** `test_edit_columns` compares the kept triangles with fresh ones after every edit, undo and redo, and
  requires that the triangles and the BVH aren't built again.
- **Active names need coredcc's scene types.** In a host that hasn't registered them, no block has an active set, and the
  commands work without one.
- **`listLayouts`** has `undo`, `byteSize` and `discard` slots that do nothing, because coredcc wants them of every
  command.
- **Checked** on Windows: the push tier; the full-tier tests this bears on (`test_dcc_random`, `test_dcc_tess_refresh`,
  `test_uv_api_long`, `test_uv_gate`, `test_edit_random`); the new and changed tests under MSVC's ASan.
