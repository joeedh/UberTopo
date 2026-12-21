# UV layout commands

Status: **v2** (2026-12-20), after a pressure test (see "Pressure test"). Stage 1 is built (see "As built").

- **Asked by** forgedcc on 2026-12-20 (forgedcc `docs/plans/2026-12-20-c4b-image-textures.md`, "For
  ubertopo-1", commit `e396175` on branch `image-textures-4-plan`). That plan says the owner agreed the same day
  to have these ahead of UberTopo's current order. coredcc's strategy records it too (`f68b5e8`).
- **Builds on** the UV API (`uv/api.h`, [W17](2026-12-08-uv-w17-api.md)) and `EditCommand`
  ([delegated undo](2026-11-29-delegated-undo.md)).
- **Read at:** UberTopo `a73e372`, coredcc `d4f718a` (the pin).

## Why

forgedcc's materials read images through a mesh's UVs. A complex can hold UV layouts, but only C++ code can make
one: no document command does. forgedcc's stage 4 waits for the unwrap command only.

## Stages

| Stage | What | Status |
|---|---|---|
| 1 | `ubertopo.complex.unwrap` | built |
| 2 | List, delete and rename layouts | outlined below; gets its own plan |
| 3 | B3's first half: the complex as a source of coredcc's render geometry | its own plan, after stage 1 |

**The name:** UberTopo's own render geometry will name a layout `uv:<decoded layout name>`, the name
`uv::layouts(k)` gives. coredcc refuses a NUL in a set's name, so the command refuses it in a layout's name.

## Stage 1: the command

`ubertopo.complex.unwrap`, in a new header `dcc/complex_unwrap.h`.

| Input | Kind | Default | `UnwrapOptions` |
|---|---|---|---|
| `block` | pointer to a `ubertopo.Complex` block | none: required | |
| `layout` | string | none: required | `layout` |
| `charting` | enum `SEAMS`, `AUTO`, `SEAMS_THEN_AUTO` | `AUTO` | `charting.mode` |
| `maxAngle` | float, radians, 1° to 90° | `kChartMaxAngle` (75°) | `charting.charting.max_angle` |
| `includeApertures` | bool | false | `include_apertures` |
| `pack` | enum `NONE`, `TEXTURE`, `LIGHTMAP` | `TEXTURE` | `pack.mode` |
| `pageLayout` | enum `UDIM`, `PLAIN`; `LIGHTMAP` ignores it | `UDIM` | `pack.pages` |
| `density` | float, 0 to 10⁶ texels per unit; 0 fits the charts to `maxPages` | 0 | `pack.density_mode`, `pack.density` |
| `resolution` | int, 1 to 16384 | 4096 | `pack.resolution` |
| `padding` | float, −1 to 256 texels; negative takes the mode's default | −1 | `pack.padding` |
| `maxPages` | int, 0 to 4096; 0 is one page when fitting, else no limit | 0 | `pack.max_pages` |

coredcc clamps a number to its range; it doesn't refuse it. It refuses NaN.

| Output | Kind | What |
|---|---|---|
| `created` | bool | the layout was made |
| `charts` | int | charts |
| `faces` | int | faces in a chart |
| `excluded` | int | faces in none |
| `failed` | int | pieces no method gave an acceptable layout |
| `unplaced` | int | charts packing couldn't place |
| `shrunk` | int | charts too large for a page at `density`, so given a lower one |
| `pageCount` | int | pages used |
| `texelDensity` | float | texels per unit; 0 when nothing was placed |

- **The scope is the whole complex.** `uv::unwrap` can take some faces, but nothing asks for that yet.
- **A missing layout is made,** with the columns `create_layout` gives it (coord, seam, pin).
- **`AUTO` is the default,** as in `AutoOptions`. It replaces the layout's seams, and the description says so.
  `UnwrapOptions` defaults to `SEAMS`, but a new layout has no seams, and nothing can draw any yet.
- **With the defaults,** every UV of a placed chart lies in 0 to 1: one page, and the first UDIM tile.
- **Faces without a place get no UV.** `uv::unwrap` leaves an excluded face's old UVs, and writes an unplaced chart's
  at world scale; both would overlap placed charts. A new option, `UnwrapOptions::clear_unplaced` (off by default),
  makes them unset, and the command turns it on. A pinned corner keeps its UV, which is its pin's target.
- **Several plain or lightmap pages** all lie in 0 to 1. Only the layout's page column tells them apart.
- **Not remembered:** no input keeps its last value, as for `setOccupancy`.

### One undo step

`EditCommand` undoes the transactions it has handles for. `uv::unwrap` commits up to four transactions of its own,
one per added column and one for the values, and reports only the last one's id.

- **`UnwrapReport` gets `txns`:** the ids of everything it committed, oldest first, and empty unless
  the code is `Ok`. `undo_steps` is its size.
- **`EditSession` gets `adopt(id)`,** which records a transaction committed through `editor()`, and an
  `ensure_column` that takes the column's name at run time. The layout's own columns go through the second.
- **When `uv::unwrap` refuses,** it has undone its own barriers, and `EditCommand::exec` undoes the columns the
  command added. `Internal` (a caught exception) leaves them today, and maybe an open transaction: it will roll back
  and undo them too.
- **The cost:** each added column is a barrier with a snapshot, and a first unwrap adds five. The journal counts a
  snapshot in full, though it shares most of its memory. So for a complex over about 50 MB, one first unwrap fills
  coredcc's 256 MB history and drops the older undo steps. Stage 2's barrier over several columns will cut it to one.

### Limits in `pack()`

A large density, or many pages, could use all memory:
- **A chart larger than a page is rasterized in full before it is found not to fit.** Its box is compared with the page
  first. Coverage is never narrower than the box, so this changes no result.
- **Pages:** bitmaps are limited to 2 GiB together. That is over 999 pages at 4096, as many as UDIM has, and 64 at
  16384. A chart past the limit is `Overflow`, as past the other caps.

### What is refused

Before the first commit, because a commit drops the journal's redo side:
- an empty layout name, or one with a NUL;
- a column under one of the layout's names with another type, default or flags;
- a frozen complex, and one with no live faces;
- packing with a padding that leaves no texel of the page free.

`canRun` checks these. Not before the first commit: `TooLarge` (more corners than a 32-bit number holds) is found
while charting. The command is then taken back in full, and only the redo side is lost.

### Linking

- `ubertopo_dcc` gets `ubertopo_uv`. A host links it through the CMake target, so forgedcc changes nothing.
- `uv/` still doesn't include coredcc (DEC-027).

## Stage 2: outline only

- **The editor can't remove a column with undo.** Delete needs a new barrier for it. Rename needs either a rename
  barrier, or a copy to new columns and a removal.
- **A layout is up to five columns** in three groups. One barrier that removes several columns takes one snapshot
  in place of five.
- **The active set:** delete and rename run `core.attribute.setActive` as a sub-command. coredcc refuses that on a
  complex until B3's first half, so it is skipped until then.

## Tests (stage 1)

`tests/dcc/test_dcc_unwrap.cc`:
- **Same result as the API:** the command's complex has the content hash of a copy given `create_layout` and the
  bulk `unwrap`, for each charting and pack mode.
- **One undo step:** undo gives the first hash and no layout, and redo gives the unwrapped hash; for a new layout,
  for an existing one, and for two layouts in turn.
- **The outputs** match the API's report, and `created` is false the second time.
- **Each refusal** leaves the hash and the redo side as they were.
- **The defaults** put every UV in 0 to 1.
- **No stale UVs:** a second unwrap that excludes a face the first one charted leaves that face unset.
- **The ends of the ranges** (density 10⁶, 4096 pages, 16384 texels, padding 256) end in bounded time and memory.
- **A name to escape** (`UVMap.001`, `a:b`, one that isn't ASCII) comes back from `uv::layouts`.
- **Save and load** keep the layout.

`tests/test_uv_api.cc`: `txns` has `undo_steps` ids, and undoing them newest first restores the hash.

`tests/dcc/test_dcc_random.cc` (full tier): the unwrap is one of the random edits.

## Pressure test (2026-12-20)

A fresh-context agent read v1 against the code. It found the undo design, the linking and the names sound.

| # | Severity | Finding | Change |
|---|---|---|---|
| B1 | Blocker | Large `density`, `maxPages`, `resolution` or `padding` can use unbounded memory in `pack()` | Limits in `pack()`, and a range on every number |
| M1 | Major | Unplaced charts and excluded faces can lie outside 0 to 1, or over other charts | `clear_unplaced` |
| M2 | Major | After `Internal`, `unwrap` leaves its barriers and maybe an open transaction | It takes them back |
| M3 | Major | A first unwrap can fill coredcc's history | Stated as a cost; stage 2 fixes it |
| M4 | Major | coredcc clamps a number, and can't state an open range | The tables; 1° is the smallest angle |
| M5 | Major | `faces_written` counts excluded faces | `faces` counts charted ones |
| m1–m3, m5 | Minor | `shrunk` missing; `pages` easy to confuse; the column check belongs in `canRun`; the random test lists its commands by hand | Taken |
| m6 | Minor | A block's editor has no UV propagation rules, so an edit that splits or merges edges would treat UVs by the columns' defaults | Open: no document command does that yet |

## As built (stage 1, 2026-12-20)

- **As planned,** in `dcc/complex_unwrap.h`. `uv::layout_columns_ok` is the column check.
- **A NUL in a name** can't reach the command: coredcc asserts on one in any string. The check stays.
- **Tested,** clang-cl Release: the push tier (138 tests, `test_blend_mesh` skipped for want of data), and from the
  full tier `test_uv_api_long`, `test_uv_expect_pack_long`, `test_uv_determinism_long`, `test_uv_fallback_sweep`,
  `test_dcc_random` (four seeds, about 300 unwraps each) and `test_dcc_tess_refresh`. Under MSVC's
  AddressSanitizer: `test_dcc_unwrap`, `test_uv_api`, `test_uv_layout`, `test_dcc_occupancy`.
- **Rules broken on purpose:** 8, all caught, one of them only after a test was tightened.
- **Not tested:** the clean-up after `Internal`, since no test can make the unwrap throw.
- **Not run:** gcc and clang on Linux.
- **The random test's** count of marks refused on dirty regions with edits to redo is now taken over all seeds. The new
  kind of step made it 0 in one seed.
- **Time:** the command runs on the calling thread and can't be cancelled. Packing long thin strips has taken minutes
  (`design/uv.md`, "Limits the owner accepted").
