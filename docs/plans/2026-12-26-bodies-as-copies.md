# Repeated bodies of generated objects, drawn as copies

Status: **draft 1** (2026-12-26). Not pressure-tested, not approved, nothing built.

This is the second half of stage 5 of [the plan for generated output](2026-12-24-generated-output.md). The first half was
[wires as copies](2026-12-26-wires-as-copies.md).

Marks: [run] measured or seen with a throwaway prototype, [read] seen in the code, [inferred] follows from those, **not checked**.

## Summary

- `ubertopo.Generated` writes all its bodies into one mesh. A line of 1,050 poles has 5,245 bodies of 3 different kinds, so the same
  few shapes are written thousands of times.
- **Recommendation: build it, for bodies without rooms.** For a power line, the picture after a moved pole takes 594 ms instead of
  850, and the first horizontal cut 161 ms instead of 1,002. For a street of buildings there is little to gain.
- A body becomes a copy if it is placed at least 8 times and that saves at least 1,000 triangles. The rule looks only at the output.
- A body with a space that is stated empty stays in the mesh. As a copy, its rooms would be filled in the cut view [run].
- A click on a pole still gives the same reference to a face. The numbers in the pick are different.
- The cut view goes on reporting no overlaps inside one generated object, as today.
- forgedcc has to change four things first or together with its new pin. The most important: it cuts at most 4,096 copies and leaves
  the others out of the picture.

## For the owner

1. **Should the cut view report where parts of one generated object overlap?** Today it doesn't, and copies would make it possible.
   Every arm sticks into its pole, so every power line would be reported. I recommend no, which keeps today's behaviour.
2. **With outlines on, may a line appear where two repeated parts touch flush?** Two equal crates side by side look like one block
   today, and like two afterwards. I recommend yes: they are two parts.
3. **May repeated buildings with rooms stay in the one mesh for now?** Copies would need rooms of their own in forgedcc. The gain for
   40 equal buildings was about 60 ms in the first cut and 60 ms for bounced light. I recommend yes, until a real scene is slow.

## 1. What we gain

How it was measured [run]:
- An environment variable switched the prototype between the two ways, in one binary (RelWithDebInfo).
- Pictures of 1,024 × 1,024 on the hardware adapter, without other settings. Edits are medians of 4, single events were timed once.
- "After an edit" is the whole call for the line and the fence. For the line without wires it is the sum of its steps, without about 5 ms of other work.
- Other sessions were using the machine. Differences of less than about 10 ms mean nothing.

| | Power line | Line without wires | Fence |
|---|---|---|---|
| Bodies, different ones | 5,245, 3 | 5,245, 3 | 5,000, 1 |
| Triangles in the mesh, now | 658,772 | 658,772 | 140,000 |
| Memory of the block | 109.5 → 66.8 MB | 44.2 MB → not measured | 9.3 → 1.3 MB |
| Uploaded for the first picture | 46.6 → 11.3 MB | 35.6 → 0.3 MB | 7.1 → 0.2 MB |
| Memory of the process after it | 559 → 430 MB | 431 → 300 MB | 323 → 262 MB |
| The same picture again | 50 → 32 ms | 33 → 12 ms | 13 → 16 ms, noise |
| After an edit: graph, mesh and picture | **850 → 594 ms** | **319 → 90 ms** | 86 → 50 ms |
| – uploaded again | 35.8 → 0.5 MB | not noted | 7.1 → 0.2 MB |
| First horizontal cut, only the cutting | **931 → 97 ms** | 905 → 95 ms | 210 → 125 ms |
| – the whole picture | **1,002 → 161 ms** | | 263 → 202 ms |
| A cut after an edit, whole picture | 1,785 → 658 ms | | 313 → 214 ms |
| First bounced light, only gathering | 576 → 152 ms | | 151 → 82 ms |
| Bounced light after an edit, whole picture | 1,384 → 745 ms | | 239 → 148 ms |

- The edit moves one pole. For the fence it changes the radius of all posts.
- **The graph is most of what remains.** Of the 594 ms, about 500 are the graph, and nearly all of that is for the wires: without wires it
  takes 58 ms. This plan doesn't make the graph faster.
- **Poles made as one body each** (1,049 poles, 858,082 triangles with their details) gain about the same: 787 → 500 ms after an edit, 1,125 → 241 ms for
  the first cut, 1,415 → 633 ms with bounced light, 119.2 → 65.8 MB.
- **A street of 40 equal buildings** with 5 storeys has only 46,720 triangles.
  - The block shrinks from 2.9 to 0.35 MB, the first cut from 59 to 3 ms, gathering light from 180 to 118 ms. An ordinary picture stays the same.
  - But the rooms are lost ([section 5](#5-rooms)).
- **A street of 40 different buildings gains nothing.** No body is there twice. The same holds for terrain and roads [inferred].
- **The pictures stay the same** apart from single pixels at edges. With a fixed camera at most 0.25% of the drawn pixels differed by
  more than 8 of 255, for a line, a fence, the street and a courtyard at three places, one of them mirrored [run].

## 2. Which bodies become copies

**The rule:** bodies with equal content and the same material from their placement are one *kind*. A kind is listed as copies if all of these
hold. Otherwise its bodies stay in the mesh.
- It is placed at least **8 times**.
- `(times - 1) × triangles` is at least **1,000**.
- No region of the body is stated empty.

**Why 8.** The prototype split each kind into groups of equal size, to see what many different kinds cost [run]. Times are for graph,
mesh and picture after an edit:

| Copies of each kind | Line without wires (126 triangles a body) | Fence (28 triangles a body) |
|---|---|---|
| in the mesh, as now | 319 ms | 85 ms |
| all | 90 | 36 |
| 100 | 113 | 46 |
| 20 | 146 | 58 |
| 8 | 234 | 86 |
| 4 | 385 | 141 |
| 2 | 603 | 236 |

- In the prototype, making the mesh of a kind takes about 0.17 ms, one after the other, and all are made again in every run. Stage 1 keeps
  those that didn't change, so 8 should be on the safe side [inferred].
- The limit of 1,000 triangles keeps small things simple: 8 crates of 12 triangles aren't worth a list.

**It doesn't flip in a way that matters.**
- The rule depends only on the output, never on what was shown before. With a memory, one document could give two pictures.
- So a fence that grows from 7 to 8 posts moves its posts from the mesh to the list. That costs one ordinary update. References to faces, the numbers
  in `faces[N]`, materials and the picture stay. Only pick numbers and the lines from question 2 can change.

**Equal content, not equal pointers.** Today `build_placed_mesh` recognizes a repeated body by its pointer [read]. Whether two equal bodies share a
pointer can depend on the evaluator's cache. The rule has to count by content, or the same document could be shown in two ways.

## 3. Faces

What a pick gives, following coredcc's rule for copies (its `docs/render-instances.md`) [read]:

| | Face in the mesh | Face of a copied body | Wire |
|---|---|---|---|
| `instance` | -1 | place in the list | place in the list |
| `instanceKey` | 0 | the body's key | the wire's key |
| `element` | number in the picture | the body's own face number | 0 |

- **Wires come first in the list,** then bodies. A new function says what a copy is: `generated_copy(block, place)` gives `Wire`, or `Body` with its placement.
  Hosts must not guess from `instance >= 0` any more. The hosts' guide says that this rule may change, and that it would say so first [read].
- **References stay as they are.** `PlacedMesh` keeps every placement and gives every face a number, also for listed bodies. The number in the picture is
  `placement.first_face + element`. So `generated_hit_ref` still gives `faces["PLACEMENT/FACE"]`, and forgedcc's `pickKey` needs no change [read].
- **The search needs no new data.** It works on the placements and one search tree for each different body, not on the mesh [read]. The prototype drew
  copies without touching it, except for one early return when the mesh has no vertices.
- **An old hit must be refused.** `generated_hit_ref` compares the mesh's `version`. That number has to change whenever a placement changes,
  also if the mesh itself doesn't. Otherwise a place in an old list could name another pole.
- **A rectangle that asks for faces** gives only faces of the mesh, as coredcc wants it. Copies come with the domain `Instance`. A rectangle that selects objects
  works as before.
- **`faceAt` in forgedcc** (the face at a pixel of a rendered picture):
  - It looks up pairs of object and face number. For a copy it needs the copy's place too, because all poles share their numbers [read].
  - The pixel has all three. Numbers of copied meshes count down from 16,777,215, so the body's own number is the difference [read].
  - So it can be done, with a new function here, `generated_copy_face_ref(lib, data, version, place, element)`. It must run before
    forgedcc replaces the places by numbers of keys. Today `faceAt` names the face of a pole. With copies and no other change it would give an empty text, so this belongs in the same pull request as the pin.

## 4. Overlaps in the cut view

**Today** [run]:
- The bodies of one generated object are one mesh. The cut fills what is inside any of them, and reports no overlap among them.
- Three crates that overlap, with posts standing in them: no overlap reported, area 8 m², which is right.
- Overlaps between two different objects are reported. That doesn't change with any option below.

**With copies:** forgedcc marks the whole list as attached (`RenderPlacements::attached`) if the block is a generated one. Then nothing between
two copies of the object, or a copy and its mesh, counts as an overlap [read].

| Option | What the cut reports inside one object | What it takes |
|---|---|---|
| **A. Mark the whole list, as now** | Nothing. As quiet as today | Nothing. The comments that say "all are wires" change |
| B. Mark only the wires, by group (`RenderPlacements::Group`) | Two poles that cross, but also every arm in its pole | `generated_copy` for each prototype, the mark moved from the list to the group |
| C. As B, without parts that the graph fastened to each other | Two poles that cross | The block would have to keep who is fastened to whom. It doesn't today [inferred] |

- **Recommended: A.** It is neither noisier nor quieter than now. The review of forgedcc #130 was concerned that overlapping poles would no longer be reported.
  They aren't reported today either, since they are in one mesh.
- B is too noisy: with no mark, a cut along the line without wires reports 0.044 m² where the arm goes through the pole [run].
- With A, B stays possible later. It needs no other data than `generated_copy`.
- **The area has to be counted once.** For the crates, the copies give 12.27 m² instead of 8, because each copy counts the shared part [run]. In
  forgedcc, a part that two attached pieces share should count for the first only, as it is drawn already. For the line the difference was
  0.0016 of 45.45 m².

**A claim about wires that nobody has tested yet:** forgedcc's rule says that two wires of one object are never an overlap, wherever they meet. It wasn't in the plan that was
pressure-tested. The next test should try to break it:
- two lines in one graph whose wires cross in the middle of a span;
- the same wire listed twice, from two outputs;
- a wire that goes through another pole's arm, where a person would want to know.
Between two *objects* such a crossing is reported.

## 5. Rooms

- The mesh tells forgedcc which spaces are empty (`generated_spaces`), so the cut leaves rooms open. A list of copies has no field for that [read].
- **With the 40 equal buildings as copies, all rooms were filled:** 1,994 m² of cut face instead of 0 [run]. This is the most important thing that the prototype got wrong.
- **So a body with a region that is stated empty stays in the mesh,** however often it is there.
- A body that states only solid regions, or nothing, is cut the same in both ways [run for the poles, the posts and the courtyard].
- Later, if a street needs it: `generated_prototype_spaces(block, prototype)`, which forgedcc stores with the copied mesh. The spaces must then be part of the
  mesh's key, because blocks share meshes by key.

## 6. Other questions

- **Mirrored placements:** nothing to do. The matrix has a negative determinant, and forgedcc puts such copies into a group of their own. The mirrored courtyard looks the same [run].
- **Materials:**
  - A face has its own material, or else that of its placement. A copy's own material in coredcc's list would replace all of them, which is wrong here [read].
  - So each pair of body and placement material is a prototype with its own list of names. Two that differ only in names have the same key and share the mesh.
- **Keys of meshes:** a hash of positions, normals, indices, face numbers and material numbers. Names aren't in it. The word "body" is, so that no tube can have the same key.
- **Keys of copies:** made from the placement's id. The same placement can appear in two outputs, so the second one gets a number too. The key stays when a pole moves, and when a document is loaded [inferred].
- **Accuracy:**
  - The list has one origin in doubles, and floats relative to it. The wires' origin is used for both, so that wires and insulators are rounded alike.
  - At 20 km from it, a copy is placed to about 1 mm. The mesh has the same step today, but for each corner, so thin parts are bent a little. Copies only shift.
  - **Copies are cut more exactly.** At z = 0.5 the plane goes through 1,805 of the 5,000 posts. The copies' area is that of 1,805 posts, the mesh's that of 1,802 [run]. The
    lost ones end within 1 mm of the plane, and the tolerance grows with the size of the mesh.
- **At most 4,096 copies are cut.** This is the largest risk.
  - A cut through all 5,000 posts showed none of them, with a warning. Today it shows them all [run].
  - With the limit raised to 16,384, it took 346 ms and gave the same area as today. The mesh takes 3,294 ms [run].
  - forgedcc should raise the limit before it moves the pin. Above 16,384 posts in one plane they would still disappear, with the warning.
- **At most 1,048,576 copies in a scene:** forgedcc doesn't draw an object above it [read]. If a block's list would become longer than that, the kinds that don't fit stay in the
  mesh, in the order of the output. Then the limits of the mesh decide, as today.

## 7. What users and scripts notice

- Nothing changes in saved files. They hold the graph and the name of an output, and references as `faces["PLACEMENT/FACE"]`. Texts and kept documents stay valid (PD-017) [read].
- `faces[N]`, `materials` and `wires` keep their meaning. `wires` still counts only wires, so it is no longer the length of the list.
- Different:
  - `instanceAt` and a pick give a key for a pole. Today they give none.
  - Script code that reads the block's mesh finds fewer triangles, or none.
  - Outlines between flush copies (question 2) [run]. Light doesn't scatter from one copy into the next [read].
  - `frameAll` can place the camera slightly differently, since a box around copies is looser. It was 2 cm for a fence of 1,000 m [run].
  - The warning "The cut leaves nothing to draw" didn't come for a scene that has only copies [run]. forgedcc should fix that.

## 8. Stages

**Stage 1, UberTopo: the list.** No behaviour changes for hosts until they move the pin.
- `shape/`: the rule, the kinds, their meshes and transforms, without coredcc. The meshes of unchanged kinds are kept from the last run.
- `dcc/proc/`: the block lists bodies after wires, `generated_copy`, `generated_copy_face_ref`, picks with the new numbers.
- Tests:
  - The triangles of mesh and list together are those of the mesh with the rule off. For the kept documents, random placements, mirrored ones, and materials by face and by placement.
  - The rule: 7 and 8 times, just below and above 1,000 triangles, equal bodies with different pointers, a body with an empty region.
  - Random clicks give the same references with the rule on and off. An old hit is refused.
  - Keys: unique, the same after a move, after loading, and in another order of outputs.
  - All kept texts and documents, unchanged.
- Permanent tests: under 1 minute in total [inferred].

**Stage 2, forgedcc: what doesn't depend on the pin.** Can be done before stage 1.
- Raise `kMaxCutCopies` to 16,384. Test: 5,000 posts cut, against an object for each.
- Count a shared area once. Test: the crates have 8 m².
- The warning about an empty cut, for a scene of copies.

**Stage 3, forgedcc: the pin.**
- `faceAt` for copies, with `generated_copy_face_ref`. Test: for each pixel the same reference as with the rule off.
- The comments and documents that say "all copies are wires". `attached` stays for the whole list (option A).
- Tests: a line's picture and cut against the same bodies in one mesh; no overlap reported for a line; the times of section 1 again.

**Not planned:** rooms in copies, wires that are cheaper to compute, faraway copies with fewer triangles.

## Claims for the pressure test

1. The rule gives the same answer for the same document, whatever was run or cached before.
2. Bodies of equal content can be found cheaply. The prototype used pointers, so this **isn't checked**.
3. No body without an empty region is cut differently as a copy. Try open sheets, a body with two regions, a solid body with a hollow inside, and a kind that is half in the mesh of an object with rooms.
4. A placement's id and a number are enough for unique keys that stay.
5. 8 times and 1,000 triangles never make an update clearly slower. Try 1,000 kinds with 8 copies each.
6. No host reads `instance >= 0` as "a wire" after stage 3.
7. Raising the limit to 16,384 doesn't make a cut through that many copies take longer than a few seconds, or too much memory. Only 5,000 were tried.
8. Two wires of one object are never an overlap that a person wants to see ([section 4](#4-overlaps-in-the-cut-view)).
9. A script or test that reads the block's mesh directly doesn't exist in forgedcc, or copes with fewer triangles.
