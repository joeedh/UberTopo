# Procedural plan 6: barriers and power lines (G2)

- **Status:** **built and merged** (2026-12-25, [UberTopo#18](https://github.com/joeedh/UberTopo/pull/18)). All five stages are built, and all proofs hold ([outcome](2026-12-24-barriers-and-power-lines-outcome.md)). This is draft 2, after a [pressure test](2026-12-24-barriers-and-power-lines/pressure-test.md) of draft 1. Approved by the owner on 2026-12-24 with its three recommendations ([PD-027 to PD-030](../procedural-decisions.md#pd-027-to-pd-030-plan-6-barriers-and-power-lines-2026-12-24)).
- **Covers** row 6 of the [tasklist](procedural-tasklist.md): stage 2 in [nodes.md](../design/procedural-generators/nodes.md#stage-2-curves-sweeps-and-instancing-completes-g2), and the generator G2 in
  [procedural-generators.md](../design/procedural-generators.md#g2-barriers-and-power-lines).
- **Details:** [the ops](2026-12-24-barriers-and-power-lines/ops.md), [the proof and the tests](2026-12-24-barriers-and-power-lines/proof.md), [the pressure test](2026-12-24-barriers-and-power-lines/pressure-test.md).
- **How claims are marked:** [read] in the source, [run] in an experiment, or **not checked**.

## 1. Summary

A graph turns a path and a few numbers into a fence, a noise wall or a power line with hanging wires. Poles, posts and wires keep their ids when the path or the spacing changes somewhere else.

- **Stations:** `curve.stations` puts rows along a path, at a regular distance or spread evenly between the corners. The ops of plan 4 place the poles and posts on them.
- **New shapes:** `sweep` for walls and fences, `revolve` for poles and insulators, `shape.mirror` for symmetric parts. All give a `shape`, and `body.finish` makes the body, as in plan 5.
- **Wires:** `wire.span` hangs a wire between two connectors. Each wire is an instance, and equal wires share one body.
- **The result is several tables of instances,** not one body. A host draws them as they are.
- **`body.realize`** makes one solid body of placed parts, where a simulation or a later step needs that. Its main use is to join one pole with its arm and insulators, and then to place the joined pole many times.

**Not built here:**

| What | Who has it |
|---|---|
| Curved paths, such as arcs. A path has straight runs between its corners | Plan 7, with the roads |
| Sweeps with minimal twist (pipes, handrails) and steep paths | The first plan that needs them |
| `array.linear`, `array.radial` | Plan 9. G2 doesn't use them, and they are groups of existing ops |
| Assemblies that are copied as one part | Plan 9 (PD-018) |
| An op that takes a path from a document's object. A path can't be an input of a run, as is true of outlines. Its list of points is a value, so it can change without a change of the graph | The plan that shows generated output in the editor |
| Lattice towers, switched-off or broken wires, wind | Later |
| Drawing the result in a document | forgedcc and coredcc. This plan makes pictures through a script |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | `sweep`, `revolve` and `shape.mirror` give a `shape` | A `body`, as nodes.md has it. The ops that choose faces and set materials work on shapes (PD-024) |
| 2 | A fence is a swept vertical line, so an `extrude` for open outlines isn't needed | A second `extrude`. The existing one can't get new inputs (PD-017) |
| 3 | A new type `section` for the outline that is swept or turned. It is open or closed, and each corner has a key | `profile`: it is always closed, may have holes, and `profile.make` can't change (PD-017) |
| 4 | Wires are bodies of their own and are never joined with solids | One body for all: Booleans refuse operands with wires [read], and the ends of the wires lie inside the insulators |
| 5 | Each wire is an instance, in a frame at its first end. Wires of equal shape share a prototype | One body with all wires of a line. It would be limited to ±8,192 m, and a change of one pole would change the whole body |
| 6 | `body.realize` joins parts whose faces come close with one Boolean, and copies parts that touch nothing | One Boolean for everything: 50 poles take 2.5 to 4.3 s [run], and the time grows faster than their number |
| 7 | Joined parts stay separate regions, with their own materials. The part that comes first keeps its full volume, and a later one can be cut into several regions | Melting them into one region. A steel arm on a wooden pole would lose one of its materials |
| 8 | Several tables go into `body.realize` as one value of the new type `assembly` | A fixed number of inputs, or joining table after table, which repeats the Boolean |
| 9 | Extra numbers for faces, such as the porosity of a fence, are added to the finished body by a new op, `body.set_columns` | A new input for `body.finish`, which is in the kept texts |
| 10 | Every change of an op in the kept texts is a new op with a new name | A reader that knows old versions. No change in this plan needs it, and it would be a larger change of `proc/` |

## 3. What was tried for this plan

C++ programs outside the repository, on one machine, clang-cl with optimization, one thread. A pole here is a 12-sided tapered pole, a cross-arm and three insulators: 268 faces in five parts.

| Tried | Result |
|---|---|
| Joining one pole's parts: overlapping by 1 cm, touching exactly, or 2 cm apart | Valid in all cases, 50 to 62 ms, 294 faces, 6 solid regions, because the pole cuts the arm in two |
| The same, each part first turned by 30° and rounded | Valid, 65 ms |
| 10 poles, 50 poles in one Boolean | 0.57 s, 4.3 s. Without checks of operands and result: 0.24 s, 2.5 s |
| A joined pole copied into one body, without a Boolean | 10 copies 28 ms, 100 copies 0.3 s, 1,000 copies 4.5 s |
| The joined pole turned freely and rounded | 300 of 300 valid when turned about the vertical, 300 of 300 when also tilted by up to 12° |
| A turned insulator with 80 faces, with triangles at the axis or flat ends | Valid. 32 to 48 faces are bent by rounding |
| A fence sheet through five posts, joined | Valid, 8 ms, if the sheet's operand is marked `thin`. Without the mark the sheet is gone |
| A coping swept along 400 random paths, slopes to 30%, turns to 140°, bent faces split into triangles | Depends on the diagonal. Always the same one: 13 to 221 paths of 400 fail the full check, for five sections. From the corner with the smaller x: none for four sections, and 1 of 400 for a coping that is undercut |
| 50 and 100 poles with an arm each and a diagonal wall beside them, in one Boolean | 0.6 s, 1.3 s |
| Wires as catenary edges on the grid, 1 to 3,000 in one body | Valid; saved and loaded with an equal hash |
| Their time | 0.01 ms for the curve, 0.25 ms for finding regions. 300 bodies with one wire each: 121 ms |
| The same through the editor | 300 wires take 13 s. So `build_body` writes the curve's columns itself |

**What this doesn't show:** anything about the ops themselves, such as closed swept paths or `shape.mirror`, and nothing about ids.

## 4. What changes in the code

| Where | Change |
|---|---|
| `shape/section.*`, `sweep.cc`, `revolve.cc`, `mirror.cc` | New |
| `shape/body.*` | `BodyParts` gets wires, the radius of an edge, and extra columns of faces. Renaming, saving and loading go through it, so a column that it lacks is lost |
| `shape/realize.cc`, `shape/wire.cc`, `shape/body_columns.cc` | New |
| `shape/path.*` | New: the type `curve`, `curve.polyline`, `curve.stations`. Not in `proc/`, which can't use the arcs that plan 7 needs from `curves/` |
| `proc/nodes/assembly.*` | The type `assembly` and `assembly.add`, beside `read_assembly` |
| `topo/regions/` | A shortcut for a complex without faces, where everything lies in the outside region |
| `source/ubertopo/CMakeLists.txt` | `ubertopo_shape` also links `ubertopo_csg` and `ubertopo_curves` |
| `tests/support/proc/` | The guessed signatures and the test versions of G2's ops go |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push. From stage 2 on each stage also makes pictures.

1. **Paths and stations:** `curve`, `curve.polyline`, `curve.stations`.
2. **Shapes:** `section`, `sweep`, `revolve`, `shape.mirror`, tested against the full check on random paths and sections, wrong ones included. `body.set_columns`.
3. **Wires:** wires in `body`, `wire.span`, the shortcut for regions.
4. **Joining:** `assembly`, `body.realize`.
5. **The proof:** the graphs of [proof.md](2026-12-24-barriers-and-power-lines/proof.md) as coredcc documents, as text, and run without coredcc; measurements; the guide; the outcome; kept texts with the new ops.

## 6. Risks

| Risk | Way out |
|---|---|
| Wires over uneven ground all differ. A line of 1,000 poles with four wires each then has 4,000 different prototypes, which take 1.6 s at 0.4 ms each | The shortcut in `build_regions` should bring a wire to about 0.15 ms. More than 1,000 different prototypes also slow down unchanged runs ([known](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts)) |
| A path that comes close to itself makes a swept wall cross itself | `sweep` checks the outline in plan, and compares the split faces of each run. The full check of `body.finish` finds the rest |
| A closed fence or a long wall has a large box, so everything beside it would go into one Boolean | Parts are grouped by the boxes of their faces, not of whole parts |
| A Boolean fails after rounding | `body.realize` names the parts. Repair is on, as by default |
| Someone realizes a line of 1,000 poles whose parts all touch | About 60 s if every pole is joined by itself. The guide says to join one pole and place it |
| Parts that touch after a turn that isn't a quarter turn are rounded apart, by a step or less | Join them in the part's own space, where turns are usually quarter turns. The guide says so |

## 7. Stop rule

Stop, write down what was found, and ask, if:
- a stage needs a change of the rule of levels, of the text's grammar, of `proc/` outside `nodes/`, of coredcc or of litestl, or of an owner decision;
- the full check finds a fault in a body that the ops accepted, and the cause is the design;
- after stage 5, a first run of the proof graph with 1,000 poles on flat ground, without `body.realize`, takes more than 300 ms, or joining one pole more than 150 ms.

## 8. Claims this plan depends on

**All 13 were looked at again after stage 5.** Claims 2 and 7 broke in the pressure test, and what replaced them held. The others held. "Stage" and "P" are in the [outcome](2026-12-24-barriers-and-power-lines-outcome.md).

| # | Claim | State before building | After stage 5 |
|---|---|---|---|
| 1 | A Boolean joins poles, arms and insulators that touch, overlap or stand apart | Survived [run] | Held (P6), also in 3,000 random scenes (stage 4) |
| 2 | Each part keeps its own region and its columns for classes and materials after the union | **Broke** for regions: a part can become several. Now "at least one". Materials survived [run]; classes work the same way, **not checked** for several parts | Held as changed: the pole cuts the arm in two. Classes and materials survived, also with several parts (P6) |
| 3 | A fence sheet can be joined with the posts that stand in it | Survived [run], also with posts whose sides are in the sheet's plane, and turned by 17° and 30° | Held (P9), and the sheet gives way to the posts in any order (stage 4) |
| 4 | A body can hold wires with a catenary, without faces, and be frozen, checked, saved and loaded | Not decided. [run] with `Complex<Lattice>`. For the type `body` and its renaming **not checked** | Held, with the renaming and the saved form of `body`. The tolerance for the wires had to be larger than the default (stage 3) |
| 5 | `build_regions` can skip its search if there are no faces, without a change of any result | Plausible [read], **not run**. It still has to write region 0, settle the hints and clear the flag | Held: both ways give the same complex and the same report (stage 3) |
| 6 | Copies of a valid body stay valid after any turn and rounding | Not tested again. [run] before: 600 turned poles, and 5,000 buildings in plan 5 | Held in all random scenes. A plate only one step thick can become invalid if it is turned freely. `body.realize` refuses it (stage 4) |
| 7 | An upright sweep with mitred corners has only flat faces, except for level faces at a corner of a sloping path. Splitting those into two triangles is enough | **Broke** [run]: the diagonal has to be chosen by the section's x, and `sweep` has to compare the split faces | Held as changed. The choice by x isn't enough for every section, so the comparison is needed: it refused 1,209 of 30,000 random sweeps, rightly each time (stage 2) |
| 8 | `sin`, `cos`, `cosh` and `asinh` of litestl's `detmath` have equal bits on all machines, so all ops are `Exact` | Survived for the curve [read] | Held: all ops are `Exact`. The hashes of stages 1 to 4 passed CI. Those of the proof graphs are left to it |
| 9 | `shape.faces` works for the faces that the new ops make: bent ones, triangles, slopes | Likely [read], **not run** | Held (stage 2). `face.openings` also works on upright rectangles of these shapes |
| 10 | `place.connectors`, `attr.join` and `filter` give `wire.span` its input without a change | Survived. The output was wrong: it kept columns that no longer fit | Held (P4). `column.has_ref` finds the poles where a wire starts |
| 11 | No op in the kept texts has to change | Survived [read] | Held: no op of the older kept texts changed, and their results are the same (stage 5) |
| 12 | A type `assembly` that holds several collections can be hashed, renamed and saved like `shape`, which holds two | Not decided. No obstacle found [read] | Held (stage 4) |
| 13 | New in draft 2: grouping by the boxes of faces, with a test for a part that lies inside another, finds all parts that touch | Reasoned, **not tested** | Held after a change: being inside is tested for each connected piece of a part. All random scenes agree with a search through all pairs (stage 4) |

## For the owner

**All three are answered with yes** (2026-12-24): PD-027, PD-028 and PD-029.

1. **May G2 give several tables of instances (poles, arms, insulators, wires, posts, and a body for the fence) instead of one body?** I recommend it. A line of 1,000 poles then stores each kind of part once, and a host can draw it directly. One body is still
   possible with `body.realize`. **Wires are never part of that body:** a program that needs both gets the solids and the wires separately.
2. **Ops in the kept texts can't get new inputs. Is it all right to add new ops with other names where something is missing?** The alternative is a reader that understands several versions of an op. I recommend new names: this plan needs only one such op,
   `body.set_columns`, for the porosity of a fence. The reader can still come later, when an op really has to change.
3. **May a new type `assembly` hold several tables that belong together?** `body.realize` needs it, and plan 9 could use it to copy a whole assembly as one part (PD-018). I recommend it. The price is one more type for people who build graphs.

**Needs no answer unless you disagree:**
- **Joined parts keep their own materials and regions.** Where two overlap, the part that comes first in the assembly keeps its volume.
- **Paths have straight runs only.** Curves come with the roads in plan 7.
- **Arrays move to plan 9,** because G2 doesn't use them.
- **Poles can stand at every corner or at exactly equal distances, but not both.** With equal distances the wires cut the corners.
