# Region occupancy: whether each region is solid or empty

Status: **v3** (2026-12-19), after two rounds of pressure testing (see "Pressure test"). Approved by the
owner on 2026-12-20 (DEC-028), and built the same day (see "As built").

## Why

- forgedcc asked for it, and the owner accepted it on 2026-12-19
  ([host-requests.md](../design/host-requests.md)). A section that fills solids, a volume and a
  weight all need to know which regions are solid.
- Faces can't tell: a room inside thick walls and a solid block inside another solid have the same
  faces. So whatever makes the complex has to state it.

## Accepted by the owner

- A region attribute with three values: solid, empty, unknown. Nothing guesses.
- Booleans state it first, then generators and modeling operators.
- Full materials come later, and the attribute must not conflict with them.

## The attribute

- New header `topo/occupancy.h`:
  - `enum class Occupancy : uint8_t { Unknown = 0, Solid = 1, Empty = 2 }`. The numbers are
    serialised, so they never change.
  - `RegionOccupancy = AttrDef<"medium.occupancy", attr::Column<uint8_t>>`, on the region group, in the
    namespace that design 03 §8 keeps for media. Its default is 0. `register_column_types()` registers `Column<uint8_t>`.
- **Solid** means filled with something other than air, as in design 01 §5 ("medium ≠ air"). So
  water is solid here. **Empty** means air.
- **It is an optional column, not a builtin one.** A complex nobody has stated anything about has no
  column and reads as unknown. Its bytes, hash and cost stay as they are, and the UTCX format
  doesn't change.
- **Reading:** `Occupancy occupancy(const Complex<C> &, RegionRef)`.
  - Region 0 is always Empty, whatever is stored.
  - Unknown for a missing column, one of that name with another type, a dead region, a value above 2, or `regions_dirty`.
- **Writing, outside an editor:** `bool set_occupancy(Complex<C> &, RegionRef, Occupancy)`. Refused
  for region 0, a dead region and `regions_dirty`.
- **An operand's identity:** stating occupancy changes a complex's content hash, so a stated operand is
  a new entry in `OperandStore`. A tree uses it after `set_leaf`.
- **Known limit:** the ground below an open terrain sheet is part of region 0, so it reads as Empty.
  The world box (design 01 §6) is what makes it a region of its own.

## Splits and merges

Regions are rebuilt whole, and custom columns are carried by persistent id. That isn't enough here:
- a solid cut in two gets at least one new id, so its value would be lost;
- a solid that merges with a room keeps the id of one of them, so its value would be wrong.

**Rule: a rebuilt region keeps a value only if every face side that was there before agrees on it.**
- Each live side votes with the value of the region it was in. An Unknown region votes Unknown.
- A side that was in region 0 votes Unknown. The outside may have been absorbed, and nobody said
  that it is now solid.
- Only the sides of a new face (`.f.region` NONE) don't vote.
- All votes are Solid: Solid. All are Empty: Empty. Anything else, or no votes: Unknown.
- Region 0's stored value is always written as 0.
- The result replaces the value carried by id. Other custom columns keep the rule by id.

| Edit, then a rebuild | Result |
|---|---|
| A solid cut in two by new faces | both halves Solid |
| A room divided by a partition | both parts Empty |
| A solid extended: its end face replaced by new faces | Solid |
| The wall between two solids removed | Solid |
| The wall between a solid and a room, or an unstated region, removed | Unknown |
| The same, and then the coplanar faces joined | Unknown |
| A new closed shell inside a solid | the new region Unknown, the solid stays Solid |
| A new pillar in a room, standing on its floor with the foot imprinted | the pillar **Empty**, as the floor under it votes; its maker must state it |
| A block built onto a solid's wall with new faces | the new block Unknown |
| Two separate solids put together so that they share one wall | the one whose own wall was dropped becomes Unknown, the other stays Solid |
| A void inside a solid, some of its faces removed | Unknown |
| The same, all of its faces removed in one go | Solid |
| Every face of a solid replaced in one go | Unknown |
| A shell moved from one region into another | the destination keeps its value if both had the same one, else Unknown |
| A shell moved from outside into a region | that region Unknown |
| A solid joined with what was outside air | Unknown |
| A room opened to the outside | its space joins region 0: Empty |
| That room closed again after a rebuild | Unknown |
| A rebuild with nothing changed | the same values |

The rule loses some values that a person would keep, as when a shell moves in from outside. The maker
states them again. It can claim Solid or Empty without full evidence in two cases:
- **New faces don't vote.** Without this, every cut and extrusion would lose its value.
- **A region that has lost every face leaves no vote.** A rebuild can't tell which region took its
  space. It is the wanted result when a pillar or a void is deleted. But it depends on when regions are
  rebuilt: with a rebuild before the last face goes, the result is Unknown.

So **an operator that adds, attaches or removes a solid states the values of the regions it touched**,
after its rebuild.

**What the editor must do for it.** The old region of a side is `.f.region`, which edits don't
maintain today:
- `flip_face` swaps the side hints but not `.f.region`. It must swap both.
- A face made by `split_face`, `connect_loops` or `imprint` starts with NONE. It must get its
  parent's pair.
- Where two faces become one (`join_faces`, `disconnect_loops`, both places in `unimprint`), each side
  of the survivor gets:
  - the other's region, if one of the two is NONE;
  - its own, if both regions have the same value;
  - region 0 otherwise, which votes Unknown. Region 0 exists in every built complex and keeps its
    index, so this needs no marker and passes through `compact`.
- `make_face` stays at NONE.

**These writes happen only if the complex has the occupancy column.** Every other complex keeps its
bytes and hashes, even while its regions are dirty, so the goldens of `test_edit_random` stay. It is
safe because values are only stated while regions are clean. A column added while they are dirty
holds nothing but Unknown until after the rebuild.

**In the rebuild:** one pass over the faces in `RegionBuilder::write()`, before `write_faces`
replaces `.f.region`. It too runs only if the old region group has the column.

## Booleans

- `csg::evaluate` knows each result region's label. After `copy_attributes`, the output step writes
  a value for every bounded region. An operand with a column of this name and another type is a
  `BadOperand`, as two operands whose columns clash are today.

| The result region's label | Value |
|---|---|
| Solid | Solid, except as below |
| Air, or none (an enclosed gap) | Empty |
| Solid, where the operand says Empty | Unknown |

- **Why the exception:** a leaf's regions are solid unless a rule says otherwise. So a house whose room
  is stated Empty, cut with an ordinary leaf, is evaluated with its room as solid. Writing Solid would
  overwrite a statement with a default. Writing Empty would contradict the result's geometry.
  - It applies with or without a rule for the region, because a rule that only gives a name says Solid too.
  - `compile` marks such labels, one byte each. A label that several regions share is marked if one of
    them is.
  - **Limit:** only the label that wins is looked at. The intersection of a block and a house's Empty
    room is Solid if the block comes first in the tree, and Unknown if the house does. With
    `occupancy_rules` it is empty either way, which is right.
- **What a tree means doesn't change**, because stored trees depend on it.
- **New helper:** `occupancy_rules(const Complex<Lattice> &)` gives a leaf's `LabelRule`s: Air for each
  region stated Empty. A caller that cuts buildings uses it and gets Empty rooms. A building with
  one-face walls also needs `thin = true` on its leaf: without it, a leaf whose regions are all air has
  no faces in the result.
- An unstated region that is solid by default comes out Solid, since the Boolean treated it so.
- `kEngineVersion` becomes 4. The golden of `test_csg_repair` changes, as it hashes whole results.
  It is re-pinned only after checking that the old value passes with the column removed. That of
  `test_csg_names` hashes names and positions, and stays.

## Editor

- `set_occupancy(Editor<C> &, span<const pair<RegionRef, Occupancy>>)`, a plain function over the
  editor (DEC-027). It adds the column if needed, then writes with `set_attr_bulk`.
- It checks for itself what `set_attr_bulk` doesn't: region 0, dead regions, `regions_dirty` and the
  value's range. It refuses before it adds the column.
- **Undo steps:** the column is one and the values are another. Adding a column and rebuilding regions
  are barriers, which can't be inside a transaction. So an operator that makes a solid and states it
  takes up to four: the edit, the rebuild, the column and the values. If a later one is refused, the
  operator undoes the earlier ones, as `unwrap` does.
- No coredcc command yet. The first modeling operator or forgedcc's need decides its form.

## Generators

- Regions don't exist while a generator emits faces, but it names them with side hints. So:
  `state_occupancy(Complex<C> &, span<const pair<PersistentId, Occupancy>>)`, called after
  `build_regions`, gives each region the value stated for its winning hint.
  - Winning hints aren't stored, so it counts them again with `HintVotes`.
  - Two regions that win the same hint both get the value.
  - It is refused while regions are dirty, and for the unbounded hint.
  - It returns how many of the hints no region won.
- UberTopo's only generators today are the test ones. `Truth` in `tests/gen/buildings.h` records the
  values: walls, pillars and nested solids Solid, rooms and cavities Empty. Only the new tests write them
  into a complex, so the models and their hashes stay as they are.

## Later: materials

- A medium will say what a region is made of. Then air means Empty, any other medium means Solid,
  and no medium leaves `occupancy` as it is. The validator reports a region whose two disagree.
- So `occupancy` stays useful for a maker that knows "solid" but not the material.

## Work items

| Item | Contents | Tests |
|---|---|---|
| O1 | `topo/occupancy.h`, registration, read and write | missing column, another type, region 0, dirty, bad value; save and load; freeze; hash unchanged without the column |
| O2 | `.f.region` in the editor's primitives; the vote in the rebuild | every row of the table above; flip, imprint and `connect_loops`, then a rebuild; compact while dirty; undo and redo; `double` and `Lattice`; a random edit test against a brute-force check; the join rule on a row of cells where the middle one loses every side, shown to fail if the survivor just keeps its own region; the time of a rebuild with and without the column |
| O3 | Booleans, `occupancy_rules` | a wall with a door, an enclosed gap, air and thin leaves, a thick house with and without rules, a thin one with rules and `thin` on and off, an intersection in both orders, a repaired result; goldens |
| O4 | Editor function, `state_occupancy`, the building generators | `room_grid` thick and thin, `nested_solids`, `sealed_cavity` |
| O5 | Docs: design 01, 03 and 08, a decision record, host-requests.md, index.md; tell forgedcc-1 | |

Order: O1, O2, then O3 and O4 in either order, then O5.

## As built (2026-12-20)

Built as planned. What the plan left open, or that came out of the work:

- **Files:** `topo/occupancy.h` (attribute, `occupancy`, `set_occupancy`, `state_occupancy`),
  `topo/edit/edit_occupancy.h` (the editor function), `topo/edit/editor_impl_occupancy.h` (`.f.region` on
  splits, joins and flips), the vote in `topo/regions/region_write_impl.h`, `csg/tree.h`
  (`occupancy_rules`, `Compiled::doubtful`) and `csg/output.cc`.
- **`state_occupancy` returns a bool.** The number of hints that no region won is an optional output. Of two
  values for one hint, the later counts. `kNoId` is refused like the unbounded hint.
- **Frozen complexes** refuse all three ways of stating a value.
- **Inside a transaction** the editor function works if the column is there already. If it isn't, the result
  is `OpenTransaction`, because adding a column is a barrier.
- **Tests:** `test_occupancy`, `test_occupancy_edit`, `test_occupancy_random`, `test_csg_occupancy`.
  `test_csg_repair` now pins two hashes: with the column (new), and with it removed (the old value, which
  still passes).
- **Each rule was broken on purpose, to see a test fail.** Two breaks got past the hand-written tests at
  first: the join rule, and a new face joined with an old one. `test_middle_absorbed` and `test_new_joined`
  were added for them.
- **Cost of a rebuild** (`bench_regions city`, two runs, clang-cl Release, medians of 9):

  | Faces | Without the column | With it |
  |---|---|---|
  | 11,360 | 5.1, 4.6 ms | 5.3, 5.1 ms |
  | 36,576 | 13.3, 13.5 ms | 18.3, 14.3 ms |
  | 111,636 | 43.9, 39.7 ms | 44.6, 42.5 ms |

  2 to 10% more in five of the six pairs. The 18.3 ms wasn't repeated in the second run.
- **Suites:** clang-cl Release (139 tests) and MSVC with the address sanitizer (121) pass; each skips
  `test_blend_mesh`. The ten coredcc tests pass against the pinned coredcc.
- **Not run:** gcc and clang on Linux.

## Not in this plan

- Materials, densities, volumes and weights.
- Carrying other region columns through splits.
- A coredcc command.

## Pressure test

### Round 1 (2026-12-19, fresh context, on draft 1)
It built a prototype of the attribute, the vote and the Boolean step, and ran a scenario program and
25 existing tests.

| Found | Changed in v2 |
|---|---|
| Solid, Empty, Solid in a row: walls removed and coplanar faces joined gave Solid | a joined side with two values goes to region 0, which votes Unknown |
| Unknown regions didn't vote, so Solid merged with Unknown gave Solid | they vote |
| A shell moved between regions changed the destination's value, unmentioned | in the table |
| Outside air absorbed into a solid read as Solid | region 0 votes Unknown |
| A house with an Empty room came out of a Boolean all Solid | Unknown there; `occupancy_rules` |
| The editor's writes changed all six goldens of `test_edit_random` | written only if the column exists |
| `test_csg_names`' golden doesn't change | corrected |
| `set_attr_bulk` accepts region 0 and dirty regions | the editor function checks |
| Region 0 could store Solid | always 0 |
| Stating a value takes up to four undo steps, not two | stated |
| Stating a value changes an operand's hash | stated |
| The name could collide, and made `evaluate` fail | `medium.occupancy`, not copied |
| `state_occupancy` left cases open | specified |

**Held by running:** unstated complexes keep their hashes; flips keep values; undo and redo restore exact
hashes. **By reading:** the plan covers every place where the editor makes or joins faces; nothing reads
`.f.region` while regions are dirty in a way that changes behaviour.

### Round 2 (2026-12-19, the same reviewer, on draft 2)
It built the new rules as a prototype and ran the table, a random test and 30 existing tests.

| Found | Changed in v3 |
|---|---|
| A region that loses every face leaves no vote, so "one case only" was false | a second stated case, with rows |
| The mix policy can't leave a column out | a clash is `BadOperand` |
| The Boolean exception misses some intersections, by child order | stated; `occupancy_rules` is right |
| A thin-walled building with `occupancy_rules` vanishes without `thin` | stated |
| A new pillar on an Empty room's floor reads Empty; solids that are put together lose a value | rows, and the rule for operators |
| A rule that only names a region counted as stating Solid | the exception covers rules |
| The planned tests could miss a broken join rule | a test made for it |

**Held by running:**
- 214,186 random edits: all 18,186 bounded regions matched the model, none wrongly known and none
  needlessly Unknown. They included undo, redo, rollback, compaction, and columns added while regions
  were dirty.
- Every row of draft 2's table, in `double` and `Lattice`.
- The goldens of `test_edit_random` and `test_csg_names` stay. Only that of `test_csg_repair` changes.
- 80 repaired Boolean results had the right values.
- A rebuild of 43,200 faces took 15.5 ms with the column and 14.1 ms without.

**Not checked:** the editor function, `state_occupancy` and the generators; `float`; saving while regions
are dirty; the coredcc tests; compilers other than clang-cl.
