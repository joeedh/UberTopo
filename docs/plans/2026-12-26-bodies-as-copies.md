# Repeated bodies of generated objects, drawn as copies

Status: **draft 4** (2026-12-27). Draft 2 came after a [pressure test](2026-12-26-bodies-as-copies/pressure-test.md) of draft 1. Draft 3 changes stages 3 and 4 after [a test of their own](2026-12-26-bodies-as-copies/list-test.md), and draft 4 changes stage 4 after [a test with a prototype](2026-12-26-bodies-as-copies/forgedcc-test.md). **Approved** on 2026-12-26 with all three recommendations
([PD-040](../procedural-decisions.md#pd-040-repeated-bodies-as-copies-2026-12-26)). Stage 2 is merged, UberTopo#31 ([outcome](2026-12-26-bodies-as-copies/wires-kept-outcome.md)). Stage 1 has a plan of its own in forgedcc,
`docs/plans/2026-12-26-faster-cut.md`: it is merged (forgedcc#137 and #138). Stage 3 is merged, off by default (UberTopo#33, [outcome](2026-12-26-bodies-as-copies/list-outcome.md)).

This is the second half of stage 5 of [the plan for generated output](2026-12-24-generated-output.md). The first half was
[wires as copies](2026-12-26-wires-as-copies.md).

Marks: [run] measured or seen with a throwaway prototype, [read] seen in the code, [inferred] follows from those, **not checked**.

## Summary

- `ubertopo.Generated` writes all its bodies into one mesh. A line of 1,050 poles has 5,245 bodies of a few kinds, so the same
  shapes are written thousands of times.
- **Three changes make this faster, and only the last one is about copies:**
  1. forgedcc's cut view has two slow steps that can be fixed for every scene, with or without copies.
  2. The graph makes all wires of a line again when one pole moves. Keeping them takes away two thirds of its time.
  3. Bodies that are repeated and detailed become copies.
- **Recommendation: build them in this order.** The first two are small. The third is more work. It pays for detailed repeated bodies, and does
  nothing for simple ones such as fence posts.
- **The rule is stricter than in draft 1:** a body becomes a copy if it is placed at least 8 times, has at least 100 triangles, and has no
  space that is stated empty. In a power line, that is only the insulators.
- With the software renderer, which is forgedcc's default, pictures of many copies can be slower. For the power line, 16 samples took about 17% longer.

## For the owner

1. **Should we build this now, and in which order?** I recommend the cut view first, then the graph's wires, then the copies. After the second
   step a moved pole takes 0.50 s instead of 0.85. With copies it is 0.26 s. If no scenes with detailed repeated objects are planned soon (lamps, masts with
   many parts, machines), stopping after the second step is a reasonable choice.
2. **May pictures from the software renderer get somewhat slower, if edits and cuts get much faster?** For the power line, a picture with 16 samples went from
   4.1 to 4.8 s, and the first cut from 1.4 to 1.1 s. On a graphics card nothing we measured got slower. I recommend yes.
3. **With outlines on, may a line appear where two repeated parts touch flush?** Two equal crates side by side look like one block today, and
   like two as copies. With the new rule this only concerns detailed parts. I recommend yes: they are two parts.

Draft 1 also asked about overlaps inside one object and about buildings with rooms. This draft keeps today's behaviour for both
([section 4](#4-overlaps-and-areas-in-the-cut-view), [section 5](#5-rooms)).

## What draft 2 changed

| Finding of the pressure test | Change |
|---|---|
| 1. A cut that stays is slower | The limit of 100 triangles solves it on a graphics card. With the software renderer it remains for bodies of 100 to 200 triangles. Drawing the cut pieces together helps there, but costs time and memory for large bodies, so it is now an optional stage 1b |
| 2. Overlapping copies take quadratic time | The cause is found, and a small change fixes most of it: 31.5 → 2.9 s for 16,000 (stage 1) |
| 3. Many small bodies are slower to draw | They stay in the mesh. The limit of 1,000 triangles saved is gone |
| 4. Above the limit, everything in the plane disappears | A higher limit. Above it, as many copies are cut as fit, and only the rest is left out (stage 1) |
| 5. Moving the pin already changes hosts | The host has to ask for bodies in the list (stage 3) |
| 6. `compareRenders` sees a change at 8 | The keys of bodies aren't compared (stage 4, changed in draft 4) |
| 7. An overlap with another object counts twice | Each cell counts once for an object, and once for a pair of objects (stage 1) |
| 8. Keys depend on the order of outputs | The key is made from the placement's id and the output's id |
| 9. "Equal content" isn't defined | Equal means equal as drawn. The hash is also the mesh's key |
| 10. The mesh is no reference for areas | Tests compare with an object for each body. The likely cause is in [section 4](#4-overlaps-and-areas-in-the-cut-view) |
| 11 to 14 | In stages 3 and 4 |
| Claim 8, wires that cross | "Never an overlap" is now "not reported yet" |

**The pressure test's times are from the software renderer (WARP),** although it says "hardware adapter". Its runs never set `FORGEDCC_ADAPTER` [read], and its times match
mine on WARP: 85 to 95 ms for the fence, where I get 96 on WARP and 22 on the graphics card. Draft 1 measured on the graphics card. So its findings 1 and 3 are true,
but mostly for WARP. That matters, because WARP is what scripts and agents get unless they ask for something else.

## 1. What each step brings

How it was measured [run]:
- One binary (RelWithDebInfo), switched by environment variables. Pictures of 1,024 × 1,024. Medians of 3 or 4 rounds, with the two sides in turn.
- The machine was busy. Most series spread by 5 to 10%, single ones by more. Take differences under 10% as noise, on WARP under 20%.
- "Steps 1 and 2" is the prototype of stages 1 and 2, with all bodies in the mesh. "All steps" adds the copies.
- An edit moves one pole of the line. In the other scenes it changes a number that all bodies depend on.

**Graphics card:**

| | Today | Steps 1 and 2 | All steps |
|---|---|---|---|
| **Power line,** 1,050 poles | | | |
| – after an edit | 845 ms | 501 ms | **263 ms** |
| – first cut, through the poles (z = 3) | 960 | 591 | **172** |
| – first cut, through the insulators (z = 9) | 1,538 | 1,129 | **605** |
| – the same cut again, z = 3 / z = 9 | 75 / 103 | 82 / 96 | 53 / 94 |
| – bounced light after an edit | 1,199 | 977 | **337** |
| – the same picture again | 51 | 54 | 30 |
| – memory of the process, first picture | 567 MB | the same | 446 MB |
| **2,000 bodies of 1,020 triangles** | | | |
| – after an edit | 602 ms | the same | **42 ms** |
| – first cut | 20.9 s | 6.8 s | **0.36 s** |
| – the same cut again, and with 16 samples | 245, 353 ms | the same | 147, 157 ms |
| – bounced light after an edit | 1,652 | the same | **134** |
| – the same picture again | 82 | the same | 17 |
| – memory of the process, first picture | 639 MB | the same | 305 MB |
| **Fence,** 5,000 posts of 28 triangles | | | |
| – after an edit | 87 ms | the same | the same, no copies |
| – first cut | 263 | 206 | the same, no copies |

**Software renderer (WARP).** Both columns have the changed cut view:

| | Bodies in the mesh | Copies |
|---|---|---|
| Power line, the same picture again | 453 (426–477) ms | 537 (461–570) ms |
| – 16 samples | 4,125 (4,117–4,131) | 4,847 (4,618–5,097) |
| – first cut, z = 3 / z = 9 | 662 / 1,440 | 268 / 1,066 |
| – the same cut again, z = 3 / z = 9 | 144 / 503 | 122 / 455 |
| 2,000 bodies of 124 triangles, 16 samples | 730 | 884 |
| – the same cut again, and with 16 samples | 211, 971 | **346, 1,699** |
| 2,000 bodies of 1,020 triangles, the same cut again | 1,009 | 1,172 |
| – first cut | 7,872 | 1,343 |

**For which scenes the copies pay:**
- **Much:** detailed bodies that are there often, from about 500 triangles. Edits were 14 times as fast, and the first cut 19 times as fast as with steps 1 and 2 alone.
- **Clearly:** power lines. The insulators have most of the line's triangles, 592,000 of 659,000.
- **Little:** many kinds with few copies each. 250 kinds with 8 copies of 156 triangles gain nothing after an edit (556 → 541 ms). Their first cut falls from 3.0 s
  to 0.19 s without step 1. On WARP with step 1 it falls from 1.29 to 0.54 s.
- **Nothing:** fences, bollards, crates, terrain, roads, and buildings, which have rooms or are all different.

**What a user would notice:** moving a pole and cutting a line open react faster, and scenes with thousands of detailed parts need half the memory. The picture is the same, except for
pixels at edges. In close-up views of cuts, up to about 2% of the drawn pixels differed by more than 8 of 255 between mesh and copies [run].

**Compared with steps 1 and 2 alone:**
- They need no new rule, no change to picks or references, and no pin that has to move together with other changes.
- For a power line they bring about 60% of the gain after an edit, and about half of it in the first cut. For 2,000 detailed bodies they bring nothing after an edit.
- We found no drawback. The changed cut view was measured on WARP too, the wires only on the graphics card.

## 2. Which bodies become copies

Bodies that are equal as drawn, with the same material from their placement, are one *kind*. A kind is listed as copies if all of these hold:
- It is placed at least **8 times**.
- One body has at least **100 triangles**.
- It has exactly one region beside the outside, and that one isn't stated empty. So rooms, open sheets and hollow bodies stay in the mesh, also when an equal body without them is listed.

**Equal as drawn** means equal positions, normals, triangles, face numbers and material names. Two posts made by two sets of nodes are one kind.
- The hash of these is also the key of the kind's mesh. The word "body" goes into it, so that no tube can have the same key.
- Bodies of wires are skipped. They have no triangles, and the line has 2,084 different ones.
- Finding the kinds takes 0.2 to 1.9 ms, and 4.9 ms for 40 different buildings [run].

**Why 100 triangles** [run]:

| Kind | Triangles | Limit 50 | 100 | 200 |
|---|---|---|---|---|
| Insulator, 3,147 times | 188 | copies | copies | mesh |
| Pole, 344 and 705 times | 44 | mesh | mesh | mesh |
| Arm, 1,049 times | 20 | mesh | mesh | mesh |
| Fence post, 5,000 times | 28 | mesh | mesh | mesh |
| Pole made as one body, 1,049 times | 818 | copies | copies | copies |
| Body of the test, 2,000 times | 1,020 | copies | copies | copies |

- 200 would lose the insulators, and with them all of the line's gain. 50 and 100 give the same for every scene here.
- Smaller bodies are faster in the mesh with WARP: 16,000 posts took 143 ms in the mesh and 500 as copies.
- On the graphics card small copies would be faster, 30 → 14 ms. But the same document has to give the same list for both, so the rule can't depend on the renderer.

**The rule depends only on the output,** never on what was shown or cached before. A kind that grows from 7 to 8 moves to the list, which costs one ordinary update.
References to faces, `faces[N]` and materials stay.

## 3. Faces

What a pick gives, following coredcc's rule for copies (its `docs/render-instances.md`) [read]:

| | Face in the mesh | Face of a copied body | Wire |
|---|---|---|---|
| `instance` | -1 | place in the list | place in the list |
| `instanceKey` | 0 | the body's key | the wire's key |
| `element` | number in the picture | the body's own face number | 0 |

- **Wires come first in the list,** then bodies. A new function `generated_copy(block, place)` says `Wire`, or `Body` with its placement. Hosts must not guess from
  `instance >= 0` any more.
- **References stay as they are,** `faces["PLACEMENT/FACE"]`. Every placement keeps its numbers in the picture, also when it is listed. All 12,745 numbers of the test documents kept their keys [run].
- **`generated_hit_ref` has to learn copies:** place in the list → placement → the placement's first number + `element`. Today it refuses every hit with an instance. forgedcc's `pickKey` then needs no change [run].
- **The table from a place to its placement is made in every run,** and not kept with an unchanged list. Otherwise an edit elsewhere shifts the placements, and 915 of 1,000 clicks named a wrong body [run].
- **An old hit is refused,** because the block's version follows the content of the output [run].
- **One index for clicks** has the wires and the bodies, and the mesh's search leaves listed placements out. It also works when everything is listed and the mesh is empty.
- **`faceAt`, sheets and `compareRenders` in forgedcc** know a face only by its object and number, so all copies would look alike [read]. UberTopo gives
  `generated_copy_face(block, version, place, element)`, the number in the picture. forgedcc writes it into the result's pixels before it names the faces. The numbers are then the same as without the list.
- **A rectangle that asks for faces** finds only those in the mesh, as coredcc wants it. For a power line it no longer finds faces of insulators. Copies come with the
  domain `Instance`.
- **A copy's key** is made from the ids of the placement and of the output that shows it. It stays when a pole moves or the outputs change their order. If one output lists
  the same placement twice, the second one gets a number too.
  - The output's id has to be carried along to the block. A placement that two outputs show at the same place is drawn once, for the first one, so its key does change with their order.

## 4. Overlaps and areas in the cut view

- **Overlaps inside one generated object aren't reported,** as today. forgedcc marks the whole list as attached (`RenderPlacements::attached`). Otherwise every
  insulator would be reported with its arm.
- **For wires this is "not reported yet",** not "never an overlap". Two lines in one graph whose wires cross are a mistake that a person wants to see, and between two
  objects it is reported. With `generated_copy`, a host could tell them apart later.
- **Each cell of the plane counts once for an object, and once for a pair of objects.** Three crates gave 12.27 m² as copies instead of 8, and an overlap
  with another object 4.55 m² instead of 3.4 [run].
  - In the result for each copy, the shared cell belongs to the first copy, which also draws it.
  - If the cells can't be made (`overlapsUnknown`), the sum stays, with the warning that exists today.
- **The mesh loses area.** At z = 3 the line has 56.00 m² in the mesh and 61.79 as copies of everything [run].
  - The pressure test compared such a case with an exact slice, and the copies were right.
  - The likely cause: a point nearer to the plane than the mesh's tolerance counts as cut off. The tolerance grows with the size of the mesh. For this line
    it is 4.0 cm, for the fence 0.1 cm [run]. So poles that end up to 4 cm above the plane get no cut face [inferred].
  - With the new rule poles stay in the mesh, so the error stays too. It is a bug of its own in forgedcc, for which stage 1 should write a report.

## 5. Rooms

- A list of copies has no field for empty spaces. With 40 equal buildings as copies, all rooms were filled in the cut: 1,994 m² instead of 0 [run].
- **So a body with a region that is stated empty stays in the mesh.**
- **This is also the default.** `body.finish` states `empty` if the graph doesn't say what is inside [read]. A detailed body from a graph that forgets it isn't listed.
  The guide for authors has to say so, and `GeneratedRun` gets a count of kinds that stayed in the mesh only for this reason.
- Rooms in copies can come later, if a street of equal buildings is ever slow.

## 6. Other questions

- **Materials:** a pair of body and placement material is a kind, with its own names. Two that differ only in the placement's material have the same triangles and share the mesh in forgedcc.
  The names of a body's own faces are part of the hash.
  - The block's `materials` lists the names of the kinds too. Without that the power line lost "porcelain" [run].
- **Patterns stay as they are in the mesh.** forgedcc computes a noise, a box-projected image and Object Position in the copy's own space, so every copy would get the same pattern, and it would jump when a kind
  reaches 8. For lists that are marked as attached, forgedcc uses the object's space instead. The vertex shader has that point already [read].
- **The object's box** grows by 1 to 2 cm for turned posts [run], since a copy's box is a turned box. An automatic camera follows it.
- **Mirrored placements** need nothing. forgedcc puts them into a group of their own [read], and the pictures were right [run].
- **Accuracy:** the wires' origin is used for all copies. 20 km from it, a copy is placed to about 1 mm.
- **At most 1,048,576 copies in a scene** [read]. Kinds that would make a block's list longer stay in the mesh, in the order of the output.
- **The search's origin** comes from the box of the mesh, which can be empty now. It takes the box of all bodies instead.
- **`faces[N].area` and `normal`** of curved faces are measured on the triangles in the mesh. For a listed body they are measured on its kind's own mesh.
- **Light doesn't scatter** from one copy into the next [read].

## 7. The graph's time for wires (a change of its own)

- **Where it goes:** when one pole moves, the graph takes about 505 ms (490 to 528) [run]:
  - About 330 ms: `wire.span`. It runs twice, over 4,192 pairs of insulators, and makes all 2,084 different wires again, at 0.16 ms each. Only 2 to 4 of them are new.
  - About 98 ms: bookkeeping of ids for all operations (lists, sorting, hashes). `filter` has 27 of them, `wire.span` 15, `attr.get` 14.
  - About 32 ms: renaming ids at the borders of groups. The other operations need 25 to 35 ms themselves, `place.connectors` 13 of them.
- **Why:** the evaluator's cache keeps whole results. One moved pole changes the input of `wire.span`, so all its rows run again [read].
- **The change** (corrected after its own [pressure test](2026-12-26-bodies-as-copies/wires-kept-test.md)): each finished wire is an ordinary entry of `proc::Cache`, and the next run finds it there.
  - An op reaches the cache through two small functions on `OpCall`. So it works without coredcc too.
  - The key is what the wire is made of: the op's name and version, distance in plan, height difference, sag, radius, material, the ids of the wire and its two ends, and the depth.
  - The cache's limit in bytes and its rule "longest unused goes first" decide what is forgotten. Forgetting what the last run didn't use would have lost the gain after an undo, a drag back or an
    edit elsewhere.
- **The gain:** in the prototype the graph took 161 ms instead of 505, and a whole edit 501 ms instead of 845 [run]. The prototype kept everything in a static map.
  - **Built** ([outcome](2026-12-26-bodies-as-copies/wires-kept-outcome.md)): the graph alone takes 164 ms instead of 462 [run]. The whole edit takes 500 ms in forgedcc instead of 863.
- **It doesn't help** when the sag or the radius changes, since all wires are new then, and it helps little above about 15,000 different wires, where the cache is full: with 20,000 the graph takes 3.8 s instead of 5.5 [run].
- **Tests:** results are the same with an empty cache after random edits of poles, sag, radius and material, and the number of wires that were found again is counted.
- **After that,** the bookkeeping is the largest part. It would need another plan, since it is in every operation.

## 8. Stages

Tests in the `dcc` folder are built with MSVC only in forgedcc's CI, not here. So they use plain named arrays, and no nested braced lists in a range-for, which failed there before.

**Stage 1, forgedcc: the cut view.** A pull request of its own, useful for every scene and for copies that exist today, such as wires.
- **Outlines that don't touch are triangulated each on its own.** Today one triangulation covers the whole face, and takes 16.6 of 20.5 s for 2,000 separate bodies.
  - The prototype has about 170 lines, and gave the same areas and exactly the same pictures in four scenes [run].
- **The overlap step sorts along the longer side.** Today it always sorts along the same axis, so a row across it compares each copy with each other one.
  - 2,000 overlapping copies: 0.59 → 0.20 s. 8,000: 7.3 → 1.1 s. 16,000: 31.5 → 2.9 s (measured once before and three times after). The areas are the same [run].
  - What is left, 2.0 s for 16,000, is building the faces, and still grows with the square of the number. The stage should fix that too.
- Areas and overlaps counted once ([section 4](#4-overlaps-and-areas-in-the-cut-view)).
- The limit for cut copies goes from 4,096 to 16,384. Above it, the first ones in the list are cut and the rest is left out, with their number in the warning. 16,000 posts in the plane took
  1.4 s on the graphics card and 3.1 s on WARP, for the whole first picture [run].
- The warning "The cut leaves nothing to draw" also for scenes that have only copies.
- Tests: random outlines in clusters, nested and touching, against today's triangulation; overlapping rows along both axes and diagonally; three crates and a block through them;
  one copy above the limit. Areas are compared with an object for each body, not with the mesh.

**Stage 1b, forgedcc, optional: cut pieces drawn together.** I don't recommend it now.
- Today each cut copy gets a mesh of its own. The prototype wrote the pieces of a kind into one mesh [run]:

| | The same cut again | 16 samples of it | First cut |
|---|---|---|---|
| Graphics card, 2,000 × 124 triangles | 53 → 47 ms | 77 → 59 ms | 108 → 169 ms |
| Graphics card, 2,000 × 1,020 | 147 → 150 | 157 → 167 | 358 → **712** |
| WARP, 2,000 × 124 | 346 → **205** | 1,699 → **947** | 402 → 354 |
| WARP, 2,000 × 1,020 | 1,172 → 964 | 6,322 → 5,581 | 1,343 → 1,662 |
| WARP, power line at z = 9 | 455 → 402 | not measured | |

- So it is worth it only with WARP, for small pieces. Above some hundred triangles the pieces should stay apart. The limit has to be measured. It would also help scattered trees or stones that have few triangles.
- What it takes [read]:
  - Ids are those of the object and stay.
  - `instanceAt` and generated texture coordinates need the copy's number for each vertex, read in four shader functions.
  - Normals must be turned with each copy, and mirrored copies need a mesh of their own.
  - Cut faces colored by object need a mesh for each first material.
  - Bounced light, UV sets and bounds read the pieces on the CPU, and need the same care.

**Stage 2, UberTopo: wires are kept between runs** ([section 7](#7-the-graphs-time-for-wires-a-change-of-its-own)). It doesn't depend on the other stages. The
[pressure test](2026-12-26-bodies-as-copies/wires-kept-test.md) has the design, the wrong builds that a test has to catch, and the measurements to make.
**Built** on 2026-12-26 ([outcome](2026-12-26-bodies-as-copies/wires-kept-outcome.md)). Merged, and forgedcc uses it (forgedcc#139).

**Stage 3, UberTopo: the list, off unless the host asks.** **Built** on 2026-12-27 ([outcome](2026-12-26-bodies-as-copies/list-outcome.md)). In this order:
1. `shape/`: the kinds and the rule, without coredcc, and a mesh that knows which placements are listed.
   - The cheap checks come first (triangles, regions, 8 or more with the same counts), and the hash last. Buildings then pay under 0.15 ms [run].
2. **The setting** on `dcc::Generators`, one for each document. It is stored with what the block shows, compared where the graph's texts are compared, and part of what `shown` hashes. Hashing alone isn't enough: a changed
   setting did nothing until the next edit [run].
3. The list: keys, boxes, `materials`.
4. Clicks: the index, `generated_copy`, `generated_copy_face`, `generated_hit_ref`.
5. Area and normal of curved listed faces, a count of kinds that only their rooms keep in the mesh, and the guides for hosts and for authors.
- Commits 1 to 4 are useful only together. Without the setting nothing changes, also not when forgedcc moves its pin.
- Not needed now: keeping the meshes of unchanged kinds, a version for the mesh alone.
- Tests:
  - Mesh and list together have the triangles of the mesh alone: kept documents, random placements, mirrored ones, materials by face and by placement.
  - The rule: 7 and 8 times, 99 and 100 triangles, equal bodies from different nodes, an equal body with a room, a body of a wire.
  - Two copies of one document, with the setting on and off, get the same edits, undos and clicks. Every click gives the same reference, also when only copies are left. An edit that shifts the placements but not the list is among them.
  - The setting is switched without an edit, and with two blocks and two `Generators`.
  - Keys are unique, and the same after a move, after loading and with the outputs in another order. 40 buildings from 40 outputs, made without rooms, get 40 keys.
  - Off: every kept text and document is unchanged.
- Permanent tests: under 1 minute in total [inferred].

**Stage 4, forgedcc: the pin, then asking for copies.** **Built** on 2026-12-27 on forgedcc's branch `procedural-bodies-as-copies`, with its outcome in forgedcc's
`docs/plans/2026-12-27-bodies-as-copies-outcome.md`. An ordinary picture of the line is 7.7% slower on WARP, so the setting is on. Changed after [a test with a prototype](2026-12-26-bodies-as-copies/forgedcc-test.md). Commits in this order:
1. **The pin,** with the setting off. Nothing changes.
2. **`updateGenerated` and `document.summary` tell bodies from wires,** with `bodyCopies` and `kindsWithRooms`. `wires` still counts only wires.
3. **Face numbers of listed bodies in the result,** as without the list ([section 3](#3-faces)), so that `faceAt`, sheets and the files with face colors stay the same, also in cuts.
   One call of `generated_copy_face` for each place, plus an addition for each pixel. The result also says which keys belong to bodies.
4. **`compareRenders` never compares the keys of bodies.** A body then counts as it does in the mesh, by its object and face.
   - Draft 3 compared the paths of faces instead. That fails in cuts, since a filled cut face has no path: 9,942 pixels counted as changed where 0 is right [run].
5. **Patterns of bodies in the object's space,** in the shader and in cut pieces. Bounced light needs nothing, as it uses average colors [read].
   - **Only for bodies.** For wires it would change today's pictures, by 1,551 to 4,291 pixels in one view [run].
   - The shader only knows a point relative to the center of its clump. The center goes into the unused fourth column of `normalMatrix`, with a flag. The lists that a cut makes need the flag too.
6. **The limit for cut copies.** A cut through more than 16,384 listed bodies leaves some out and gives no area, while the same bodies in the mesh are cut right [run].
   - Raise the number to 65,536, if a first cut through that many bodies of about 100 triangles takes at most 10 s and 5 GB on both adapters. Otherwise use the highest number that does.
   - **It became 20,480.** With 65,536 turned bodies WARP takes 21 s and 5.9 GB. Bodies that overlap their neighbors take 15 to 23 s even at 20,480.
   - The limit of 8 million triangles stays. Above either limit the warning says what is missing, as it does now.
7. **The setting on,** together with the tests and helpers that take every copy for a wire. The test's report lists them.
8. **Guides and times,** on both adapters.

**When to stop:** if an ordinary picture of the line is more than 25% slower on WARP than with bodies in the mesh, the setting stays off and we look again. The prototype was 9% slower, and 15% in the worst of 12 views and sizes.

**What the guides have to say:**
- When a kind of turned bodies crosses 8, its boxes get larger. An automatically framed camera and the sun's shadows then move slightly. To compare such pictures, use `useCameraOf`.
- Cavity lines no longer run across the gap between two listed bodies.
- Far from the origin, patterns on listed bodies differ a little: at 40 km in about 15% of their pixels.

**Known and left for later:** on WARP, the line takes 19% longer with 16 samples, and a later cut of 2,000 posts 53% longer (205 → 313 ms). The cause isn't known.

**Tests:** picture, areas and picks of a power line against the same document with the setting off. A kind that crosses 8, uncut and cut, and a real change that must be seen. Wires look as before. A scene with ordinary instances looks as before.

**Not planned:** rooms in copies, faraway copies with fewer triangles, faster bookkeeping of ids, and another tolerance for large meshes.

## What stays unsure

- All detailed bodies here are made for the test. Only the insulators come from a graph that we use.
- Between 200 and 1,000 triangles, copies were only drawn, cut and edited in one scene (2,000 bodies of 508 triangles, on the graphics card): after an edit 305 → 32 ms, first cut 8.3 → 0.22 s
  without step 1, the same cut again 151 → 95 ms [run].
- Why WARP is slower with many small copies wasn't looked at. It may be something that forgedcc can improve for all copies.
- The prototype has no `generated_copy`. Clicks on listed bodies, `faceAt` and references after an edit are only read, not tried.
- Steps 1 and 2 were compared with "today" in series made one after the other, not in turn. The differences are much larger than the spread.
- Open sheets, a solid with a hollow inside, and a body with two solid regions, as copies. A copy has no list of its spaces, so forgedcc decides by the way the walls face [read]. Stage 3 has to
  try them, and leave them in the mesh if the cut differs.
- Thousands of kinds from several objects in one scene.
