# Test of "bodies in the list" (stages 3 and 4)

An attempt to prove stages 3 and 4 of [the plan](../2026-12-26-bodies-as-copies.md) wrong before they are built (2026-12-27, UberTopo d6696c1, forgedcc 3b5f8c2).

Marks: [run] seen with a prototype in UberTopo, [read] seen in the code, [inferred] follows from those, **not checked**.

## Verdict

**The design holds, but not as written.** Clicks can work completely, and the numbers of faces stay. Five things have to change first:
- `generated_hit_ref` does need a change. Without it, every click on a listed body finds no face.
- The table that leads from a copy to its placement must not live in the list that is kept between runs.
- The setting has to be stored with what the block shows. Hashing it into `shown` isn't enough.
- forgedcc should turn a copy's face numbers back into those of the picture. That solves `faceAt`, sheets and most of `compareRenders` at once.
- **Pictures do change for some materials:** noise and box-projected images start again on every copy. The plan doesn't mention it, and the owner should decide.

## How it was tested

- The author's prototype with the plan's rule (8 times, 100 triangles, equal as drawn, no empty region), extended with picks, rectangles and references for listed bodies.
- Each document was open twice, with the list off and on. Both got the same edits and the same clicks, and each click's reference was compared.
- The documents: rows of posts from different nodes, with other class names, with materials from the placement, and mirrored; the same with nothing left in the mesh; a power line of 1 km; a building with posts.
- forgedcc was only read. Another agent was working there.

## What broke

| | Severity | Finding | Change proposed |
|---|---|---|---|
| 1 | **High** | **`generated_hit_ref` refuses every hit with an instance** [read]. With it unchanged, all 1,070 clicks on copies gave no reference [run]. Section 3 says that it and `pickKey` "need no change" | It maps place → placement → the placement's first number + `element`. Then `pickKey` really needs no change. `picture_face` and `picked_face` take only the mesh, so they need the block, or a comment that they don't know copies |
| 2 | **High** | **References to the wrong body after an edit elsewhere.** A block keeps its old list if the new one has the same content, as wires do today. One more *unlisted* post, earlier in the output, shifts all placements but not the list. Then 915 of 1,000 clicks named a face of another post [run]. With a new table for each run: 0 wrong | Keep place → placement in the output of the run, not in the list object. The test has to edit one document. Fresh documents never show it |
| 3 | **High** | **A changed setting does nothing.** An update compares only the graph, its values and the output's name. After switching the list off, the block still showed 45 copies, also with a second `Generators` [run]. A second host that ran after an edit gave the first host its own form, and the first didn't notice [run]. A hash in `shown` comes too late, as `shown` is made after that comparison [read] | Store the setting in `GeneratedOutput`, compare it where the texts are compared and in the early return, **and** hash it into `shown`, because blocks share meshes by that hash. Two hosts with different settings on one document would then make everything again in turn [inferred]. So: one setting for each document |
| 4 | **High, for the owner** | **Patterns change.** In forgedcc an unlinked Noise, a box-projected image and Object Position use the copy's own space [read]. So every copy gets the same pattern, turned with it. In the mesh, the pattern runs through the whole object. It also jumps when a kind crosses 8 [inferred] | Either accept and document it, or let forgedcc use the block's space for lists that are `attached`. The second also needs the box projection's normals changed. Section 1 ("the picture is the same") has to say it |
| 5 | **High** | **`faceAt`, sheets and `compareRenders` find a face by object and face number only** [read]. All copies of a mesh have the same numbers, so one path would stand for all of them. `generated_copy_face_ref` alone doesn't help | UberTopo gives `generated_copy_face(block, version, place, element)`: the number in the picture. forgedcc writes it into the result's pixels before it names the faces, and undoes its own renumbering (16,777,215 - n) first. The numbers are then those without the list, and the files of face colors follow too |
| 6 | Medium | **`compareRenders`** still counts the copy's key, in two places: the comparison and the test for moved edges [read] | Leave the key out where both pixels have the same path that isn't empty. A face without a path (a placement shown twice) still counts as changed once when its kind crosses 8. Document that |
| 7 | Medium | **`materials` of the block loses names.** The power line lost "porcelain", and with only copies the list was empty [run]. It is read from the mesh | Add the names of the kinds. Test it with the setting on and off |
| 8 | Medium | **Nothing can be picked when all bodies are listed,** because the search isn't built for a mesh without vertices [read] | Build it from the placements that aren't listed, and give the list one index of its own with wires and bodies together. Two indexes would need places shifted by the number of wires |
| 9 | Medium | **"Equal as drawn" says nothing about regions.** Two bodies can be drawn equally, with only one stated empty. If a kind's first body decides, the other one's room is filled, or a kind of 4 and 4 is listed [inferred] | Leave out bodies with an empty region *before* counting. Better: list only bodies with exactly one region beside the outside. The insulators have that [run]. It also keeps out open sheets, hollow bodies and solids with several regions, which the plan leaves open |
| 10 | Medium | **Copy keys can't be made as planned yet.** Neither `PlacedBody` nor `Placement` knows its output [read]. A placement shown by two outputs at the same place is drawn once, for the first one. So its key does change with the order of the outputs [inferred] | Carry the output's id along. Limit the promise to placements that one output shows |
| 11 | Low | **An edit of listed bodies uploads the mesh again.** The mesh was equal, but got a new version, because that follows the whole output [run] | Accept it at first. A hash of the mesh of its own could come later, but the version is also what refuses old hits, so the two would have to be separated |
| 12 | Low | **The object's box grows a little:** 1 to 2 cm for turned posts, 0 for the line [run]. A copy's box is a turned box. The automatic camera and the radius of ambient occlusion follow it [read], so such pictures can shift slightly at 8 | Document it. Tests of pictures need a fixed camera and radius |
| 13 | Low | **Area and normal of a curved face** become 0, as the plan says [read]. None of the documents has a curved listed face, so a test needs one | As planned |

## The questions of the brief

- **Which bodies are equal and behave differently?** Those in finding 9. Names of classes, face ids and thickness may differ too, and that is fine as long as every question goes to the placement's own body and never to the kind's first one.
- **What else reads the mesh?**
  - Area and normal of flat faces, spaces for the cut, and the number of faces read the bodies [read].
  - The rectangle for faces no longer finds listed ones, as the plan says. Together with the domain `Instance`, all rectangles found the same bodies as before [run].
  - forgedcc reads the mesh only through coredcc and has no export. An export should ask for the whole mesh with a function of its own, not with the setting [inferred].
- **Is `Generators` the right place?** Yes. forgedcc has one for each document [read].
- **Crossing 8:** the mesh and the list get new versions. Copies of other kinds kept all 45 keys, over four crossings [run]. Their meshes aren't uploaded again, since they go by key [read]. What a user can see: findings 4 and 12, and the outlines, cavity and scattering between parts that touch.

## Cost where nothing is listed

Time to find the kinds [run], on a busy machine:

| | All bodies hashed | Only bodies that can qualify |
|---|---|---|
| Kept building, kept power line | 0.05 to 0.3 ms | under 0.15 ms |
| 40 different buildings | 4 to 11 ms | **under 0.1 ms** |
| 5,000 fence posts | 0.2 to 0.3 ms | 0.2 to 0.3 ms |
| Line of 40 km | 1.6 to 2.4 ms | 1.4 ms |

- The cheap order: at least 100 triangles, no empty region, 8 or more bodies with the same counts of vertices, triangles and faces, and only then the hash.
- Making the list took 3 to 8 ms for 2,000 to 3,147 copies, once 17 ms.
- Terrain and roads were not measured.

## What held

- **Every placement keeps its numbers.** All 12,745 numbers had the same key with the list on and off. All 11,772 faces of copies lay where the mesh has the face with that number [run].
- **Clicks, there and back:** 6,000 clicks, 4,028 of them on copies of bodies, gave the same reference as without the list, and each path led back to its face. (Wires have no reference in either.) That includes mirrored posts, posts of other nodes and a block with only copies. Materials and areas were the same [run].
- **After an edit and an undo** too, with the change of finding 2. An old hit is refused [run].
- **Keys** are unique, and the same after saving and loading [run].
- **coredcc needs no change.** A hit on a copy arrives with the domain Face, the place and the key [run].

## Order of commits

Stage 3, UberTopo:
1. `shape/`: the kinds with the cheap order and the rule of one region, and `PlacedMesh` that knows which placements are listed. Off by default. Tests of the rule.
2. The setting, stored, compared and hashed. Tests: switched without an edit, two blocks, two `Generators`.
3. The list with keys, boxes and `materials`.
4. One index for picks, `generated_copy`, `generated_copy_face`, `generated_hit_ref`. Tests with random edits.
5. Curved faces, the count of kinds that rooms keep out, the guides.

Stage 4, forgedcc: the numbers in the result first, then `compareRenders`, then the setting on, then guides and times.

**Can be left out without a wrong result:** keeping meshes of unchanged kinds (making them is part of the 3 to 8 ms above), `generated_copy_face_ref` (number and `generated_face_ref` do it), a version for the mesh alone.

**Can't be left out:** 1, 2, 3, 5 and 7. Commits 1 to 4 are useful only together, and nothing changes for a host until it asks.

## Faults that the planned tests would let through

- The table of finding 2, if clicks are only compared on fresh documents.
- A setting that is changed while the graph stays the same.
- Missing names in `materials`.
- Face ids taken from the kind's first body, unless the clicks include posts from different nodes.
- A kind that mixes solid bodies and bodies with a room.
- One path for all copies in `faceAt`, if a test only asks whether there is a path. It has to compare with the picture without the list.
- Patterns, if the pictures use plain colors.

## Not checked

- Everything in forgedcc is read only: findings 4, 5, 6 and 12 there, and how cut copies get their numbers back.
- Open sheets, hollow bodies and several solid regions in a cut. The rule of one region avoids them.
- Snapping: coredcc's search for the nearest element doesn't know copies [read]. The block answers no such question today.
- Objects with a scale, and curved listed bodies.
- Lists near the limits of 1,048,576 copies and 16,777,216 faces. Listed faces still count towards the second [read].

The experiments are kept as a patch outside the repository. It isn't meant to be merged.
