# Pressure test of "Repeated bodies of generated objects, drawn as copies"

A check of [draft 1](../2026-12-26-bodies-as-copies.md) by someone who hadn't seen how it was made (2026-12-26, UberTopo e5c43cb, forgedcc 7a2034b).

Marks: [run] measured or seen with the prototype, [read] seen in the code, [inferred] follows from those, **not checked**.

## Verdict

**The idea holds, but draft 1 shouldn't be approved as it is.**
- Edits and first cuts get much faster, and nothing was drawn wrongly in the documents tried.
- But pictures of many small bodies get slower, and so does every further picture of the same cut. The plan never measured the second.
- Two promises of the plan are wrong as written: the keys, and what `compareRenders` sees at the threshold.
- Most of the work this adds is in forgedcc, not here.

## How it was tested

- The author's prototype, extended with the whole rule: 8 times, 1,000 triangles, material of the placement, no empty region. An environment
  variable switches the rule off and on in one binary (RelWithDebInfo).
- Pictures of 1,024 × 1,024 on the hardware adapter. A time is the whole call, and "cutting" is only that step.
- The machine was busy, and my times for an unchanged picture are several times those of the plan. Compare only the two sides of an arrow.
  Differences under 20% mean nothing.
- "Posts" have 28 triangles, "boxes" 12.

## What broke

| | Severity | Finding | What to change in the plan |
|---|---|---|---|
| 1 | **High** | **A cut that stays is slower to draw.** It costs in each later picture and each sample. See [the times](#new-measurements) [run]. The reason is probably that every cut copy gets a mesh of its own [inferred] | forgedcc has to draw cut copies more cheaply first, for example with the cut pieces of one object in one mesh. Make that a stage before the pin, with a time to reach |
| 2 | **High** | **Copies that overlap in a row take quadratic time to cut:** 0.5 s for 2,000 boxes, 1.9 s for 4,000, 6.9 s for 8,000 and 30 s for 16,000. The mesh with 4,000 takes 0.15 s. Boxes that only touch are fast [run] | Claim 7 is false for them. Fix it in `splitOverlaps`, or limit the size of a group. Test with overlapping copies, not only with posts that stand apart |
| 3 | **High** | **Many small bodies are slower to draw as copies, without any cut:** 16,000 posts 120–140 → 350–460 ms, 4,000 boxes 75–85 → 110–185 ms, the plan's own fence 85–95 → 115–200 ms [run]. The plan's 13 → 16 ms for the fence was called noise | The rule needs a lower limit for the triangles of one body, or a better way to draw small copies. `(times - 1) × triangles` lets any small body in if there are enough of it |
| 4 | **High** | **Above the limit, everything in the plane disappears.** With 17,000 posts and a limit of 16,384, all 17,000 were left out, with a warning. Today all are shown [run]. The limit is for the whole scene, wires and all objects together [read], which the plan doesn't say | A fallback: kinds that would pass the limit stay in the mesh, or forgedcc cuts as many as fit. A warning isn't enough for something that works today |
| 5 | **High** | **Stage 1 isn't without effect until forgedcc is ready.** The pin moves for other reasons too. The first session that moves it gets poles without `faceAt`, and cuts without poles above 4,096 [read]. With the prototype and no change to `faceAt`, all pixels of copies lost their face [run] | The block lists bodies only if the host asks for it. forgedcc asks in stage 3 |
| 6 | Medium | **`compareRenders` sees a change where nothing moved.** An eighth post was added outside the picture. Rule off: 0 changed pixels. Rule on: 1,620 changed pixels and 279 faces, on the seven posts that stayed [run]. The copy's key is part of what is compared [read] | Section 2 says that only pick numbers and lines change. Either compare by face reference, or say so in section 7 |
| 7 | Medium | **An overlap with another object counts twice** where two copies lie in it. A row of overlapping boxes through a block: 3.4 m² is right and is today's answer, copies give 4.55 m² [run]. The plan only mentions the object's own area | Stage 2: each cell counts once for each object, and once for each pair of objects. Test both |
| 8 | Medium | **Keys aren't the same in another order of outputs.** The street has 40 buildings from 40 outputs, and all 40 have the same placement id [run]. The number that tells them apart is their place in the order, so another order swaps the keys [read] | Claim 4 holds only within one order. Make the key from the id and the output's id, or drop the promise and its test |
| 9 | Medium | **"Equal content" isn't defined.** Two equal posts made by two sets of nodes have different content hashes, because the hash includes persistent ids. By what is drawn they are one kind [run] | Say which. A hash of what is drawn (geometry, face numbers, names) finds more, was 2 to 4 times faster, and is the mesh's key of section 6 anyway |
| 10 | Medium | **The mesh of today is no reference for areas.** In a cut through the 1,050 poles at z = 1.7 the mesh gives 34.00 m², the copies 34.82. An exact slice gives 34.83 [run]. No pole ends within 1.1 mm of the plane [run], so the plan's explanation doesn't fit | Stage 3 tests against exact slices or an object for each body. The mesh's error of 2.4% deserves a bug report in forgedcc. I didn't look for its cause |
| 11 | Low | **Bodies stay in the mesh by default.** `body.finish` states `empty` if the graph doesn't say what is inside [read]. A box made that way isn't listed, however often it is there [run] | Say so in the guide for authors, or the gain is missing without a hint |
| 12 | Low | **A rectangle that asks for faces no longer finds those of poles.** Section 3 says it, section 7 doesn't, and it changes between 7 and 8 posts [read] | List it in section 7 |
| 13 | Low | **`faces[N].area` and `normal` of a curved face** come from the triangles in the mesh [read]. For a listed body there are none, so they become 0 [inferred]. Bodies with straight facets are fine: 8,532 faces compared, all equal [run] | Stage 1 has to measure on the kind's own mesh |
| 14 | Low | **The search does need something:** its origin comes from the box of the mesh [read]. With no mesh it is 0, and picks far from there are less exact [inferred] | Take the box of all bodies |

## What held

- **Claim 1** holds if kinds are counted by content: the rule then reads nothing but the output [read]. With pointers it wouldn't.
- **Claim 5, many kinds with 8 copies, for edits.** 250 kinds of 156 triangles are just over the line. After an edit: 700–860 ms now, 800–840 ms as copies. 250 is
  near the most that one graph can have with one kind for each output, since an interface has at most 256 sockets [run].
- **Claim 2, finding equal bodies, is cheap.** For 5,000 placements of 250 bodies: 0.9 ms by pointer, 5 ms by what is drawn, 22 ms by content hash. For 40 different buildings
  0.06, 6 and 13 ms. For the power line the prototype also hashed the bodies of the wires, 65 ms for 2,087 of them. Skip wires [run].
- **Equal groups with equal inputs share one body.** 200 groups gave one pointer [run].
- **Claim 3, cuts, for what I tried.** Posts through a building with rooms, cut from above and from the front, gave the same areas within 0.00001 m². The same holds for boxes stated `unknown`,
  boxes that touch, and boxes that go through another object without overlapping each other [run].
- **Scaled, mirrored and far objects.** An object with a scale of (-2, 2, 2), and one 2,000 km from the origin, gave the same depths and areas [run]. Placements themselves
  can't be scaled yet. PD-019 gives them a size later.
- **Pixels with outlines, scattering and 16 samples** show the same objects at the same depths, for 8 posts that stand apart [run].
- **Bounced light** after an edit is up to twice as fast: 3.6 → 1.65 s for 250 kinds × 20. One series was slower, 0.89 → 1.15 s for 250 kinds × 8. I ran it once, so it may be noise [run].
- **An old hit is refused.** The block's version follows the content of the output, so it changes when a pole moves [read].
- **`faceAt` can be done.** Numbers of copied meshes do count down from 16,777,215 [read].
- **Claim 9.** forgedcc reads the mesh only through coredcc's geometry buffers, and an empty mesh is drawn [run].
- **Counting an area once is well defined with three or more pieces:** the plane is split into cells, and a cell has a list of owners [read]. Two things need a rule:
  which copy gets the shared cell in the result by copy, and what happens when the cells can't be made (`overlapsUnknown`), since then only the sum is known.

## Claim 6: who reads `instance >= 0` as a wire

- No source of forgedcc does [read].
- `tests/node/procedural.test.ts` does, at the wires and at the pole. It has to change in stage 3, and fails if its line gets enough poles [read].
- These say it in words: `docs/rendering/views.md`, `docs/rendering/surfaces.md`, `docs/renderer/copies.md` and `docs/scripting-geometry.md`. `instances` in
  `document.summary` will count poles too [read].

## Claim 8: is a crossing never worth a report?

- **As a rule about bodies, option A is right for now.** It is what the mesh does today.
- **As a rule about wires, "never" is too strong.** A wire of one line that goes through a wire or an arm of another line in the same graph is a mistake that a person wants to see, and between two objects
  it is reported. forgedcc skips every pair of one object in which either is attached [read]. I didn't draw such a case.
- The same wire from two outputs is no mistake worth a report, but its area counts twice, like finding 7 [inferred].
- Suggestion: write "not reported yet" instead of "never an overlap", and keep option B or C open.

## New measurements

Whole pictures, rule off → on [run]:

| | 16,000 posts | 4,000 boxes | 250 kinds × 8 | 250 kinds × 20 | 2,000 bodies of 1,020 triangles |
|---|---|---|---|---|---|
| Unchanged picture | 120–140 → 350–460 ms | 75–85 → 110–185 ms | the same | the same | 450 → 530 ms |
| After an edit | 480 → 530 ms | | the same | 1.7 → 1.5 s | **1.2 → 0.5 s** |
| First cut | 1.6 → **3.1 s** | 0.25 → **0.65 s** | **3.2 → 0.6 s** | **12.8 → 2.7 s** | **22.1 → 1.6 s** |
| The same cut again | 0.28 → **1.5–1.9 s** | 0.1 → **0.55 s** | 0.32–0.42 → **0.48–0.56 s** | 1.2 → **2.4 s** | 1.0 → 1.4 s |
| The same cut, 16 samples | 1.8 → **15.5 s** | | 2.0 → **4.9 s** | | 8.5 → 9.4 s |

- For the plan's fence, cut at z = 0.5, the first picture took 340–375 → 405–465 ms and the same cut again 105 → 285 ms.
- 16,000 posts in the plane: cutting alone takes 1.1–2.0 s, and the process has 580–770 MB instead of 600–880. So memory is no problem.

## Is there a simpler design?

- **A stricter rule gives most of the gain with less risk** [inferred]: list only bodies of about 100 triangles or more. The line's bodies have 126 on average, so whether all three kinds pass has to be measured.
  Fences and boxes stay in the mesh, where they are faster to draw. That settles finding 3 and most of the cases behind 2 and 4.
- **It doesn't settle finding 1.** Bodies of 156 triangles are also slower in a cut that stays.
- **Suggested order:** first forgedcc's cut (findings 1, 2, 4 and 7), then the list here behind a switch (5, 8, 9), then the pin with `faceAt` and `compareRenders` (6).

## Not checked

- Picks of listed bodies: the prototype has no `generated_copy`. Random clicks, references after an edit or after loading, and a placement shown by two outputs are therefore only read.
- Open sheets, a solid with a hollow inside, and a body with two solid regions, as copies. A copy has no list of its spaces, so forgedcc decides by the way the walls face [read]. A core whose
  walls face inwards could then be left open where the mesh fills it [inferred].
- Materials changed after the first picture, and materials by face on copies.
- Outlines on many copies: 250 kinds × 8 took 0.29 → 0.61 s in one series, 250 × 20 took 0.82 → 0.75 s. That needs another look.
- Soft shadows of area lights, scattering between copies that touch, and outlines on them.
- A list above 1,048,576 copies.
- Keeping the meshes of unchanged kinds between runs, which the prototype doesn't do.
- Thousands of kinds in one scene, from several objects.
