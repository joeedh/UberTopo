# Stage 2: the rule that lets marked sheets cross, built

Part of [Sheets that cross each other on purpose](../2026-12-28-crossing-sheets.md). Built on 2026-12-28. The decision is [DEC-032](../../decisions.md#dec-032--open-sheets-may-cross-each-other-if-both-have-a-mark-for-it).

- **Now** two faces may cross, touch or lie flat on each other if both have the mark `face_flags::MayCross` and neither bounds a solid.
- **No command sets the mark yet.** That is stage 3. C++ code can set it with `Editor::set_may_cross`.
- **For meshes without marks nothing changes:** the same edits are refused, with the same texts, and content hashes stay the same.
- **Marks:** [run] was measured or tested, [read] is from the code.

## What was built

| Part | Where |
|---|---|
| The mark, bit `0x08` of `.f.flags` | `topo/types.h` |
| The rule: `bounds_nothing(k, f)`, `may_cross(k, f)` | `topo/may_cross.h` |
| Both validators ask `may_cross` before they compare any triangles | `topo/validate_grid.cc`, `topo/validate_geom.cc` |
| `CrossingRule::Never`, a parameter that turns the permission off | `topo/validate.h` |
| `Editor::set_may_cross(faces, on)`, journaled as `OpKind::SetMayCross` | `topo/edit/editor_impl_may_cross.h` |
| The check in `rebuild_regions` for marked faces that have come to bound a solid | The same file, `validate_now_solid` |
| The sides of an extrusion take the mark of the face they stand on | `ops/extrude.cc` |
| The text of a refusal by `rebuild_regions`, with the keys of both faces | `dcc/edit_command.h` |

- **The search doesn't matter.** The grid and the tree both collect faces near a triangle, and the faces that may be crossed are taken out of that list at one place, before the exact test.
- **What an issue says besides the two faces** is in `ValidationIssue::crossing`: whether both bound nothing, which of them has the mark, and whether `rebuild_regions` found it. Stage 3 can build its messages from that, also when a face is gone after the rollback.
- **The new text** is "ubertopo.complex.addFace: Invalid (FaceIntersection) at faces A and B (The faces now enclose a solid, so they may no longer cross. An earlier move may have caused this.)", with the command that was run. Other refusals keep their texts.

## What set_may_cross does in odd cases

| Case | What happens |
|---|---|
| No faces are given | `BadArgument` |
| One of the faces is dead | `DeadElement`. No face is changed |
| A face is listed twice | It counts once |
| All faces already are as asked | `Ok`, without an entry in the journal |
| The mark is set on a face that bounds a solid | It is allowed and does nothing until the solid is opened. Refusing it is the business of stage 3's command |
| The mark is taken away while the face crosses another | `Invalid`, with both faces, and nothing is changed |
| The mark is set or taken away while the regions are out of date | It works. It doesn't change what the regions are |

## Out-of-date regions

- **The rule reads the regions of the last build.** After an edit that changes the topology they are out of date until `rebuild_regions`, which every command calls at its end.
- **A face that bounded a solid** counts as part of one until then, even if the solid is open by now. So the check is too strict for a moment, never too lax.
- **A face that bounded nothing** counts as a sheet until then, even if it encloses something by now. `rebuild_regions` checks these faces, and new ones, when it knows better.
- **A drag** in one open transaction, with moves taken back and tried again, gives the same answers as single moves [run].

## Who calls validate

| Caller | Rule |
|---|---|
| `csg/tree.cc`: operands of a Boolean | Nothing may cross |
| `csg/output.cc`: the result of a Boolean | Nothing may cross |
| `shape/body/body.cc`: which faces touch, when the regions of a body can't be built | Nothing may cross |
| `shape/body/body_curves.cc`, `check_body` | Nothing may cross |
| `shape/body/body_finish.cc`: the full check of `body.finish` | Nothing may cross |
| `shape/join/join_parts.cc`: why a part can't be joined | Nothing may cross |
| `shape/join/realize.cc`: the parts of `body.realize` | Nothing may cross |
| `dcc/complex_validate.h`: the command `validate` | Marked sheets may cross |
| `topo/edit/editor_impl_txn.h`: the check of a commit | Marked sheets may cross |
| `topo/io_detail.h`, `topo/edit/editor_impl_face.h` | They never look at crossings |

- **The plan names** the two calls in `csg` and the checks after a join. The three in `shape/body` were found by looking for every call.
- **Faces that a Boolean makes have no mark,** also if the operand's faces had it, since `csg/output.cc` copies only two other flags.

## The other readers of .f.flags

All were read. None breaks on the new bit.

- **Splits, imprints and copies** take over the whole byte, so each piece has the mark.
- **Joining** two faces compares the flags, so it is refused if only one has the mark, as for the other flags.
- **The view for scripts** hands out the whole byte, so a script can already see the mark.
- **The cached triangles** depend on the version of the whole column. Setting a mark makes them all out of date, so the next check triangulates the mesh again.

## Tests

- **`test_may_cross.cc`:** every pair of the plan's table, crossing, touching and lying flat, with both validators and both ways to search. Random marks on rooms with sheets and solids, and on clusters with holes, curved edges, projected faces and wires. What crosses comes from the slow
  check in `support/crossing_reference.h`, and what bounds a solid from how the rooms are made.
- **`test_may_cross_edit.cc`:** `set_may_cross`; a box and a tube that are closed while they are crossed, also by the new face itself; the box with a band; moves that make something enclosed; what splits, imprints, joins and turning round do with the mark; undo, redo, files; drags; a sheet round a
  solid; occupancy; curved and bent sheets.
- **`test_may_cross_ops.cc`:** bands, triangles, holes, extrusions, new faces, moving all corners, Booleans and bodies.
- **`test_may_cross_random.cc`:** random edits of marked sheets that cross. After each one the mesh is valid by the rule, or everything is as before. `rebuild_regions` is refused exactly if a mesh with regions built from nothing has a crossing that isn't allowed, with the same pairs.
- **`dcc/test_dcc_may_cross.cc`:** the commands `addFace`, `extrude` and `validate` on marked meshes, with the exact texts.

The first two run in `double`, `float` and `Lattice`, and so do the bands of the third. The rest use one type each.

| Random test [run] | Meshes | Crossing pairs | Of them allowed |
|---|---|---|---|
| Rooms, `double` / `float` / `Lattice` | 12 each | 341 each | 117 each |
| Clusters, `double` / `float` / `Lattice` | 12 each | 913 / 914 / 401 | 463 / 465 / 206 |
| Rooms turned by an angle, `double` | 8 | 167 | 60 |

- **Random edits** [run]: 1,200, of which 204 were refused. Of 275 rebuilds, 75 were refused because a crossed solid had been closed, and 2 because the regions can't be built. A longer run by hand with 2,700 edits found nothing either.

**Deliberate mistakes** [run]. Each was put in, tested and taken out again:

| Mistake | Caught |
|---|---|
| One face with the mark is enough | yes |
| A marked face may cross even if it bounds a solid | yes |
| A new face doesn't count as a sheet | yes |
| `rebuild_regions` checks nothing, or forgets new faces | yes, both |
| Only the grid, only the tree, or only the full validator allows the crossing | yes, each |
| Single triangles of large faces aren't taken out | yes |
| The pair is left out only after the exact test | yes, by the count of tests |
| `CrossingRule::Never` is ignored by one of the validators | yes, both |
| The issue says that both bound nothing if one does, or mixes up the marks | yes, both |
| Taking the mark away isn't checked | yes |
| Redo always sets the mark; an edit that changes nothing is journaled | yes, both |
| A split or an imprint loses the mark | yes, both |
| The sides of an extrusion don't get the mark | yes |
| Operands, or a body in `check_body`, may have marked crossings | yes, both |
| The refusal of `rebuild_regions` isn't marked as such, or has no keys | yes, both |
| Other refusals of `rebuild_regions` get a key too, so their texts change | not at first. A test was added |
| The result of a Boolean may have marked crossings | **no**, and it can't be: its faces have no mark |

The other four strict calls in `shape` have no test of their own. The procedural graph never sets the mark, so nothing can reach them with one.

## Times

Master against this branch, in turns, with meshes without marks, medians of 8 runs each [run]:

| | Master | Branch |
|---|---|---|
| Edit check, 19,992 triangles of boxes, 1/4 of the faces, by the grid | 226 ms | 219 ms |
| The same, all faces, by the tree | 187 ms | 184 ms |
| Edit check, 29,928 triangles of a ball, 1/4 of the faces, by the grid | 175 ms | 167 ms |
| The same, all faces, by the tree | 273 ms | 275 ms |
| Full check of the boxes | 440 ms | 437 ms |
| Full check of the ball | 830 ms | 833 ms |

- **It isn't slower.** For all sizes and both ways to search, the branch took between 4% less and 6% more time than master (medians of the runs in pairs), without a pattern. That is the noise of this machine.
- **A first version was about 4% slower on the grid,** in 26 of 28 pairs of runs with the boxes. It asked about the rule for each entry of the grid. Now the list is filtered once, and only for a face that may cross.

## Limits

- **A sheet flat on a wall.** If the box is then closed, the regions can't be built at all. The command is refused, as it should be, but only with "RegionsFailed", which it says of every such fault. `rebuild_regions` stops before the new check, so it can't name the faces.
- **The box with a band that is joined to it by edges** is accepted and encloses nothing, as the plan says. Stage 3 reports it.
- **The cap on faults:** a report has at most 256 issues. The new check could miss a crossing only if 256 other faults of the same faces came before it. The commit before would have refused those.
- **Dense meshes:** a permitted neighbour costs no exact test, but it still had to be found. Since [stage 4](stage-4-speed.md) only small edits still do that.

## What differs from the plan

- **`IndexIds` and `Savepoint` moved** from `topo/edit/editor.h` to `editor_index.h` and `journal.h`, to make room. The header is a little smaller than before.
- **The note on an issue also says** whether `rebuild_regions` found it, so that a command knows when to name both faces.
- **In that case the keys are looked up before the command's earlier steps are taken back,** since one of the two faces can be the one that the command made. Its key is then of a face that no longer exists.
