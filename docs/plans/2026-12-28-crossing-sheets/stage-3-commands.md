# Stage 3: the commands for sheets that cross, built

Part of [Sheets that cross each other on purpose](../2026-12-28-crossing-sheets.md). Built on 2026-12-29, on the rule of [stage 2](stage-2-rule.md).

- **A script can now allow crossing:** with `ubertopo.complex.setCrossing` for faces that exist, and with the option `crossing` of `make` and `addFace` for new ones.
- **A refused crossing says what to do,** in every command, and in `validate`.
- **`validate` says** how many faces have the mark and which pairs cross with permission.
- **For meshes without marks** the same things are refused and nothing takes longer. Only the texts about crossings are longer.

## What was built

| Part | Where |
|---|---|
| `ubertopo.complex.setCrossing` | `dcc/complex_crossing.h` |
| The option of `make` | `dcc/complex_make_crossing.h` |
| The option of `addFace` | `dcc/complex_ops.h` |
| The texts about crossings, from `ValidationIssue::crossing` | `dcc/crossing_text.h` |
| The Status of a refused edit, with keys and advice | `dcc/edit_status.h`, taken out of `dcc/edit_command.h` |
| The outputs of `validate` | `dcc/complex_validate.h` |
| The list of permitted pairs, `AllowedCrossings` | `topo/validate.h`, filled in `topo/validate_geom.cc` |
| Which faces are joined by edges, `joined_faces` | `topo/query/joined_faces.h` |

## setCrossing

- **Inputs:** `block`; `keys` or `ids` of faces; `allowed`, by default true; `expectVersion`. None is remembered for the next call.
- **Outputs:** `changed`, how many faces got or lost the mark, and `version`.
- **One undo step,** also if it had to build the regions first.

| Case | What happens |
|---|---|
| Neither `keys` nor `ids`, `allowed` true | Every face that bounds no solid |
| Neither, `allowed` false | Every face that has the mark, also one that bounds a solid |
| A named face bounds a solid, `allowed` true | Refused, with its key and how many more there are |
| A named face bounds a solid, `allowed` false | The mark goes. The solid may have been closed after it was set |
| No face to mark: every face bounds a solid, or there are no faces | Refused |
| No face has the mark, `allowed` false | Succeeds, `changed` is 0 |
| Every face already is as asked | Succeeds, `changed` is 0, no undo step, and what could be redone still can be |
| The same, but the regions are out of date | Building them is a step, as with `setOccupancy` |
| An empty list | Refused, so that a script that found no faces doesn't mark the whole mesh |
| Both `keys` and `ids`, an unknown key, a face twice | Refused, as in the other commands that take faces |
| A marked face crosses one that has no mark, in a mesh from `make` | Accepted: the crossing was there before. `validate` lists it as a fault |
| A drag is open on the complex | Refused, as every command is |

- **Whatever can be refused is refused before the first commit.** If the regions are out of date, the command looks at a copy. Else building them would already have thrown away what could be redone.

## make and addFace

- **`make` with `crossing`** marks the faces that bound no solid. It is refused if there are none.
  - Then it checks the whole mesh, and refuses it for any fault that this finds, such as a card stuck in a solid trunk.
  - The mesh was never made, so nobody can look its keys up. The message counts the faces from 0 in the order given.
  - The check takes as long as `validate`. Without the option `make` only [warns](make-warning.md) (added later).
- **`addFace` with `crossing`** gives the new face the mark in the same transaction. The other face needs it too.
  - If the new face closes a solid, that is accepted and the mark does nothing. `crossingUnused` counts it. If the solid's faces cross something, the command is refused.

## The texts

- **Two sheets, neither has the mark:** "Two faces cross or touch where they share no edge or vertex. If these sheets are meant to cross, such as leaves or cloth, allow it for both with ubertopo.complex.setCrossing (for a new face: the option crossing). Else leave a gap or make them share edges."
- **One has it:** "… allow it for face K too with ubertopo.complex.setCrossing. The other one has it. Else …"
- **One has it, and the other is gone after the rollback:** "… allow it for the new face too, with the option crossing of ubertopo.complex.addFace. A face that another command makes takes it from the face it is made from. Else …"
- **With a solid:** "Two faces cross or touch where they share no edge or vertex. Crossing can't be allowed for a face that bounds a solid. A sheet can cross a solid if it is an object of its own."
- **The faces came to enclose a solid:** as in stage 2.
- **Where the faces are named,** before that text:
  - "Invalid (FaceIntersection) at faces A and B"
  - "… at face A and a new face, which is gone again"
  - "… at two new faces, which are gone again"
- **Taking the mark away:** "ubertopo.complex.setCrossing: Invalid (FaceIntersection) at faces A and B (These faces cross or touch, so the permission to cross can't be taken away. Move them apart first)"
- **setCrossing on solids:**
  - "face K (and 2 more) bounds a solid, so crossing can't be allowed for it. A sheet can cross a solid if it is an object of its own"
  - "every face bounds a solid, so crossing can't be allowed for any. A sheet can cross a solid if it is an object of its own"
- **setCrossing without faces:** "no faces given: leave out keys and ids for every face that bounds no solid", and "the complex has no faces".
- **make:**
  - "crossing: every face bounds a solid, so …", as above
  - "Invalid (FaceIntersection) at faces 5 and 7, counted from 0 in the order given (…)", with one of the texts above

The texts reach every command that is refused by a commit, by the end of a drag or a step of it, or when the regions are built.

## validate

| Output | |
|---|---|
| `crossingFaces` | How many faces have the mark |
| `crossingUnused` | How many of them bound a solid. 0 also if the regions can't be built |
| `crossings` | The pairs that cross with permission, as `key` and `face`, each once, up to 256 |
| `crossingsMore` | True if there are more. The search stopped there |
| `crossingsJoined` | Those of `crossings` whose faces are joined by edges |
| `crossingsJoinedNote` | What that can mean. Empty if there are none |

- **Joined by edges** means that a path leads from one face to the other, from face to face over shared edges, through any faces. A shared corner doesn't join.
- **The note:** "Faces cross that edges join to each other, directly or through other faces. That is fine for a curled leaf or a fold of cloth. But if this mesh is meant to enclose something, it may look closed and still enclose nothing: a sheet that is joined to a wall and also passes through it connects the inside with the outside."
- **`valid` stays true** for permitted crossings. If something else is wrong, the lists are empty, as for open edges.
- **If the regions can't be built,** an issue about a crossing has only its first sentence, because nobody knows which faces bound a solid.

## What differs from the plan

- **`validate` searches once, not twice.** The search already finds the pairs of marked faces that are near each other and leaves them out. It now runs the exact test on them, until the list is full. The plan's second search would find the same pairs again. (Since [stage 4](stage-4-speed.md) permitted pairs aren't found any more, so the list has a search of its own.)
- **Taking the mark away without keys** takes it from every face that has it. The plan says every face that bounds no solid, which would leave marks behind on solids.
- **`crossingsJoinedNote`** is a new output. The plan wants the warning said, but names no place for it.
- **`make` refuses any fault with `crossing`,** not only crossings. The check stops at the first level that finds a fault, so a mesh with another fault was never checked for crossings.

## Tests

- **`test_dcc_crossing`:** the cases in the tables above, with whole texts and keys; undo and redo with the same hash; what a refusal leaves behind; a file written and read again; 256 and 272 pairs; the box with a band through its wall; a drag through a sheet with and without the mark.
- **Changed:** `test_dcc_validate` and `test_dcc_triangulate`, which compare texts about crossings. `test_dcc_may_cross` shares its helpers with the new test.

### Deliberate mistakes

Put in one at a time, and taken out again. Thirteen were caught at once. The other two led to better tests, which catch them.

| Mistake | Caught by |
|---|---|
| `setCrossing` accepts a face that bounds a solid | `test_dcc_crossing` |
| It doesn't say that nothing changed | `test_dcc_crossing` |
| It passes on faces that already are as asked | `test_dcc_crossing` |
| With the regions out of date, it doesn't try on a copy first | **Missed at first:** coredcc's history still offered the redo, though the complex had lost it. The test now looks at the complex's journal too |
| `addFace` ignores the option | `test_dcc_crossing` |
| `make` doesn't check after marking | `test_dcc_crossing` |
| `make` marks every face | `test_dcc_crossing` |
| A message names a face that the command made and took back | `test_dcc_crossing` |
| The advice names the face that has the mark already | `test_dcc_crossing` |
| Every permitted pair counts as joined | `test_dcc_crossing` |
| A pair is listed though its faces only come near each other | `test_dcc_crossing` |
| The list takes 257 pairs | `test_dcc_crossing` |
| `crossingUnused` counts the marks that work | `test_dcc_crossing` |
| A refused drag names no faces | **Missed at first:** a drag by path gets its text elsewhere. The test now has an interactive command in C++ too |
| `validate` advises to allow crossing though the regions can't be built | `test_dcc_validate` |

## Times

`validate` on 101,306 triangles of leaves, in turns with the code before this stage, in ms. Each number is the median of a program's two runs.

| Mesh | Before | Now |
|---|---|---|
| Without marks, leaves far apart | 2867, 3032, 3071, 2808 | 3086, 2998, 2896, 2933 |
| All marked, leaves far apart, no crossings | 2576, 2588 | 2965, 3036 |
| All marked, dense, about 590,000 crossings | 3939, 4173 | 3794, 4175 |

- **Without marks** the difference is within the noise.
- **With marks and at most 256 crossings** it takes about 0.4 s longer, because the list never fills and so every pair that is near gets its exact test. That is as long as for a mesh without marks.
- **With many crossings** the list is full early and the rest is skipped as before.

## Limits

- **A new face of a solid can get the advice for two sheets.** A face that is new counts as bounding nothing until the regions are built. If a new wall of a solid crosses a sheet, the message offers `setCrossing`, which then refuses the solid's faces and says why.
- **A face is looked up by its row after a rollback.** A row that was freed and used again in the same transaction would give the wrong face in a message. No command does that. A C++ plugin could.
- **`crossings` can't tell** which crossings were meant. A list that is longer than expected is the only hint.
- **The check of `make` with `crossing`** was slow for very dense meshes. [Stage 4](stage-4-speed.md) made it as fast as for a mesh without crossings.

## For stage 4

Built since: [stage 4](stage-4-speed.md).

- `AllowedCrossings` is filled where permitted pairs are skipped. If marked faces are no longer found at all, the list needs a search of its own among them, which can stop at 256 pairs. `allowed` is null for every caller but `validate` and only set for meshes with marks.
- The pairs are listed in ascending order of rows. The tests don't rely on which 256 of more are listed.

## For stage 5

- Scripts can call `setCrossing` without keys right after `makeComplex`, or pass `crossing` through to `make` and `addFace`.
- The guides should list the outputs of `validate`, and say that sheets that lie flat on each other flicker.
- Tests in forgedcc that compare the text of a `FaceIntersection` have to change.
