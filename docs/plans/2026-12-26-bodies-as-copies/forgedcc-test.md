# Pressure test of stage 4: bodies as copies in forgedcc

A test of [the plan](../2026-12-26-bodies-as-copies.md), draft 3, by a fresh agent with a throwaway prototype. What the plan took from it is in its stage 4.

Tested on 2026-12-27 with forgedcc b5e64da and UberTopo 38160b7, RelWithDebInfo, on WARP and on the graphics card.
**[run]** means that I ran it, **[read]** that I read it in the code, **[inferred]** that it follows from the two.
"Off" and "on" are the setting. "Full" is on, with the prototype of all of stage 4. The times are medians.

## 1. The stop rule

**The setting may go on.** An ordinary picture of the power line on WARP gets 9 % slower, and the limit is 25 % [run].

| Power line, 1024², 6 rounds in turn | WARP off | on | full | Card off | on | full |
|---|---|---|---|---|---|---|
| Ordinary picture | 443 ms | 485 (+9 %) | 482 (+9 %) | 52 | 32 (-38 %) | 31 |
| 16 samples | 3,835 | 4,247 (+11 %) | 4,341 (+13 %) | 67 | 46 | 48 |
| Edit, one pole moved | 864 | 734 (-15 %) | 709 (-18 %) | 471 | 264 (-44 %) | 266 |
| First cut | 1,605 | 1,126 (-30 %) | 1,087 | 1,243 | 700 (-44 %) | 713 |
| Later cut | 458 | 484 (+6 %) | 479 | 108 | 83 | 83 |
| Bounced light | 441 | 486 (+10 %) | 468 | 66 | 45 | 41 |
| Bounced light after an edit | 1,266 | 756 (-40 %) | 704 | 864 | 288 (-67 %) | 276 |

That picture frames 42 km of line and covers only 2 pixels, so I also timed other views and sizes on WARP. These are medians of 7 pictures
for each side, in turn, in one process [run]:

| Power line, WARP | 512² | 1024² | 2048² |
|---|---|---|---|
| Whole line | 395 → 453 (+15 %) | 486 → 551 (+14 %) | 652 → 701 (+7 %) |
| Ten poles | 464 → 384 (-17 %) | 507 → 445 (-12 %) | 689 → 629 (-9 %) |
| Along the line | 444 → 362 (-19 %) | 505 → 426 (-16 %) | 697 → 624 (-10 %) |
| One pole from above | 453 → 368 (-19 %) | 506 → 431 (-15 %) | 708 → 619 (-13 %) |

The worst value is 15 %. Closer views get faster.

### Other scenes
Off → full, 5 rounds in turn, one process for each side and round, 1024² [run].

| | WARP picture | WARP 16 samples | WARP edit | WARP first cut | WARP later cut |
|---|---|---|---|---|---|
| n2000s32: 2,000 posts, 32 sides | 112 → 125 (+12 %) | 701 → 888 (**+27 %**) | 203 → 143 | 1,118 → 405 | 208 → 347 (**+67 %**) |
| k250x8: 250 kinds, 8 of each | 238 → 259 (+9 %) | 1,356 → 1,418 (+5 %) | 410 → 359 | 1,690 → 601 | 340 → 471 (**+39 %**) |
| bollards | 99 → 99 | 551 → 566 | 171 → 167 | 772 → 764 | 161 → 163 |
| street_same | 147 → 149 | 1,069 → 1,075 | 174 → 176 | 172 → 184 | 118 → 117 |

| | Card picture | Card 16 samples | Card edit | Card first cut | Card later cut |
|---|---|---|---|---|---|
| n2000s32 | 21 → 16 | 30 → 21 | 95 → 30 | 953 → 94 | 54 → 52 |
| k250x8 | 27 → 15 | 34 → 25 | 182 → 116 | 1,347 → 191 | 70 → 55 |
| bollards | 22 → 20 | 29 → 29 | 83 → 88 | 661 → 655 | 54 → 49 |
| street_same | 16 → 16 | 24 → 21 | 43 → 42 | 89 → 93 | 35 → 36 |

- **Bounced light after an edit:** n2000s32 440 → 238 on WARP and 337 → 122 on the card, k250x8 841 → 598 and 518 → 226.
- **Bollards and street_same have no listed bodies** (no pixel on a copy). They only show that nothing else gets slower.
- **Scenes that only just qualify come close to the limit on WARP.** In a second series, pictures of n2000s32 were 9 to 20 % slower.
- **Memory** falls: the line's process from 669 to 519 MB, n2000s32 on the card from 606 to 469 MB.

## 2. Findings, by severity

### High
1. **A cut through more than 16,384 listed bodies loses bodies and all its areas** [run].
   - Scene: posts17000 with 32 sides, cut at 1 m. Off gives 530.6 m² after 8.3 s. On leaves 616 posts out of the picture and lists **no area** for
     the object, with a warning.
   - Without the list the cut is right. So switching the setting on breaks a scene that works today. The plan doesn't mention this limit
     (`kMaxCutCopies`, `source/forgedcc/render/cut/copies.h:23`). The limit of 8 million triangles for the pieces has the same effect [read].
2. **`compareRenders` reports every filled cut face as changed when a kind crosses 8** [run].
   - A filled cut face has a copy key but no path, so the plan's rule doesn't cover it.
   - Scene: 8 equal posts, where the 8th becomes another kind outside the view. The right answer is 0 changed pixels, as with the setting off.

     | | Today's rule | The plan's rule |
     |---|---|---|
     | Uncut | 211,198 changed | 1 |
     | Cut | 99,512 | **9,942** |
   - n2000s32, off against on, cut, 256²: 1,152 filled pixels have a key and no path, and 1,154 pixels count as changed.
3. **"Patterns in the object's space" also changes wires, in pictures of today** [run].
   - Wires are attached copies too. With the setting off, the change alone alters the line seen from above by 2,611 pixels for noise, 3,821 for a
     box-projected image, 4,291 for Object Position, 1,755 for a normal map and 1,551 for a bump.
   - The plan's reason is that pictures stay the same. For wires it does the opposite.

### Medium
4. **The vertex shader does not have the point in the object's space.** It has it only relative to the center of its clump [read].
   - The prototype puts the center into the unused fourth column of `normalMatrix`, with a flag. The slot doesn't grow, and the time doesn't change.
   - The flag also has to reach the lists that a cut makes (`shortened` and `singled` in `cut/copies.cc`). Without it, cut pieces are as wrong
     as today: 22,182 pixels instead of 100 [run].
5. **`compareRenders` refuses the pair when both renders frame everything** [run].
   - A turned copy has a larger box, so the camera moves a little when a kind crosses 8. For house_posts the eye moves by 2 cm.
   - The message says to use `useCameraOf`. The plan doesn't mention it.
6. **Shadows of the sun move slightly when a turned kind crosses 8** [run].
   - The sun's map is fitted to the larger boxes. house_posts has 616 pixels that differ by more than 8 of 255, and none without the sun's shadow.
   - With 8 posts, `compareRenders` counts 20,098 pixels as "shaded" for an edit outside the view, and 0 with the setting off.
7. **Later cuts on WARP get slower** in scenes with many cut copies: +67 % and +39 %, and 21 to 30 % in the second series [run]. The stop rule only looks at ordinary
   pictures. I didn't look for the cause.
8. **Cavity lines change between neighboring bodies** [run]. Each copy counts as an object of its own in `lines.slang`, so cavity no longer runs across the gap between two
   posts: 2,642 pixels in n2000s32, against 26 with outlines alone. The owner accepted lines at flush parts, but was not asked about cavity.
9. **Three render tests fail with the setting on, because their helpers treat every copy as a wire** [run].
   - Of the 28 `scene_generated` tests, `wires`, `faces_line` and `cut_poles` fail on both adapters. All 28 pass with it off.
   - `cut_poles` expects 0.3761 m² because it leaves the insulators out. The renderer gives 0.3933, the same as with the setting off [run].
   - The headless test at `tests/node/headless/generated.ts:121-133` expects 32 instances. That document now has 59 [run, counted by script].

### Low
10. **At 40 km from the origin, patterns on listed bodies differ in 13 to 16 % of their pixels,** against 1 % near the origin [run]. Noise differs in 4 %. The likely cause is
    float precision, which is about 4 mm there [inferred].
11. **`updateGenerated` reports only `wires`.** Points 2 and 8 need `body_copies` and `kinds_with_rooms` there too (`source/forgedcc/host/generated.cc:186`) [read].
12. **The cut area of the line at 9.6 m is 0.12 % larger:** 40.745 against 40.697 m² [run]. The other seven cuts agree to 4 digits or more. I don't know which is right.

## 3. What held

- **Pictures** [run]
  - On both adapters, plain, with outlines, cut, with bounced light and with 16 samples, the differences sit on edges, apart from findings 6 and 8. Of 30,318 pixels of the line,
    25 differ by more than 8 of 255 on WARP and 27 on the card. For n2000s32 it is 19 and 20 of 333,180.
  - 1 to 49 pixels show another face, nearly all of them next to an edge.
  - Scenes without listed bodies are identical: bollards and street_same on both adapters, and boxes, joined, yard, twins, ten_flush and ten_over on WARP.
- **Face numbers, the plan's way** [run]
  - One call for each place plus an addition gives the same faces as a call for each pixel.
  - Compared with the setting off, only 32 to 126 pixels at edges differ. That holds for turned and mirrored copies, for three objects that share a block (one of them
    mirrored by its scale, one shrunk), in cuts, after an edit, an undo and a redo.
  - No face loses its path. No other change to the naming is needed.
  - At 4096² it takes 25 ms for 5.3 million pixels on copies (11 calls), and 72 ms with a call for each pixel. At 1024² it takes about 1 ms.
- **Patterns on bodies** [run]
  - In the object's space, n2000s32 differs from the setting off in 19 to 24 pixels, instead of 46,299 for noise in the copy's own space. house_posts has 5 to 614,
    which includes the shadows of finding 6.
  - That covers noise, box images, Object Position, normal maps and bumps, also in cuts and with bounced light.
- **Bounced light needs no work for patterns.** It uses only a network's average colors (`render/gather/material.h`) [read].
- **Ordinary instances keep their own space,** as the flag is set only for attached lists [read].
- **Clicks** [run]: `pickKey` gave the same key and path as with the setting off at all 264 points tried on the line, n2000s32 and the mirrored document. 232 of the hits were on listed bodies.
  `pickKey` needs no change.
- **The plan's rule for `compareRenders` outside cuts** [run]
  - It is needed for edges too. Applied only to the pixel itself, it leaves 34 false changes in n2000s32 instead of 7.
  - A real change was not hidden: posts moved along their row gave the same 427,852 pixels under all rules, and undoing gave 0.
  - A path names one placement, so the rule can't take one body for another [inferred].
- **`tests/node/procedural.test.ts`:** its 6 cases without the GPU pass with the setting on [run].
- **The pin** compiles with forgedcc's code unchanged, for `forgedcc_napi` and `forgedcc_generated_tests` [run].

## 4. Proposed changes to the plan

| Finding | Change |
|---|---|
| 1 | Decide before the setting goes on. Either forgedcc cuts listed bodies without the limit, or UberTopo lists at most 16,384 bodies for a block. At the least, areas should still be given for the bodies that were cut |
| 2 | Mark in the result which keys belong to bodies, and never compare those keys. Then a body counts as it does with the setting off, by object and face, also on cut faces and for a placement shown twice. This is simpler than the rule by path [inferred, not built] |
| 3 | Object space for bodies only. Wires stay as they are, unless the owner wants them changed |
| 4 | Say where the center comes from, and that the cut's lists need the flag |
| 5, 6 | Use tight boxes for listed bodies in the framing and in the sun's fit, if UberTopo can give them. Otherwise the guide says so |
| 7 | Add the later cut on WARP to the times that are watched, and look for the cause as a separate task |
| 8 | Ask the owner about cavity. I would accept it, as a gap between two posts isn't a cavity |
| 9 | Change the helpers and tests in the commit that switches the setting on |
| 10 | One sentence in the guide |
| 11 | Add `bodyCopies` and `kindsWithRooms` to `updateGenerated`, and a hint in `document.summary` |
| 12 | Check the area against the exact section of one insulator |

## 5. Places that take a copy for a wire

**C++**
- `source/forgedcc/render/extract/complex_facts.h:6, 29-30`; `complex_facts.cc:78` (`copiesAreAttached`: right for bodies, but it doesn't tell the kinds apart)
- `source/forgedcc/render/cut/overlap.h:14-15`; `source/forgedcc/render/world.h:240-242`
- `source/forgedcc/host/generated.h:54, 65-69`; `source/forgedcc/host/generated.cc:186`
- `source/forgedcc/host/render/result.h:203-210` (`faceAt` is "" on a copy)

**TypeScript, headless and MCP**
- `source/forgedcc/ts/generated.ts:21-22`; `source/forgedcc/ts/pick.ts:94, 108-109` (comments only)
- `source/forgedcc/ts/headless/summary.ts:85-86, 156` (`instances` counts bodies too, and the list `generated` has only `wires`)
- The MCP guide shows sections of `docs/headless.md` and `docs/scripting-geometry.md`, so it changes with them

**Tests**
- `tests/node/procedural.test.ts:180-205`; `tests/node/headless/generated.ts:62, 121-133`
- `tests/render/generated/test_faces.cc:77, 95-103, 132-139`; `test_wires.cc:59, 98-106`; `test_cut.cc:87, 203-225`; `test_generated.cc:101-105`;
  `document.cc:115-123, 176-179`; `document.h:69-78`
- `tests/render/instances/test_instances.cc:366` (comment)

**Docs**
- `docs/renderer/copies.md:5, 45, 95-99` and its section "Not built yet"; `docs/rendering/surfaces.md:297`; `docs/rendering/views.md:77-78`
- `docs/scripting-geometry.md:127, 142-144, 151`; `docs/headless.md:120, 123`; `docs/materials.md:72`
- `docs/tasklist.md:39`; `docs/tasklist/pins/from-2026-12-24.md:16-18`; `docs/index.md:60`

The plan names five of these files. It misses the headless tests and guide, the render tests, `materials.md` and the C++ comments.

## 6. Proposed order of commits

1. The pin, with the setting off. Nothing changes.
2. `updateGenerated` and `document.summary` tell bodies from wires.
3. Face numbers in the result, and the mark for keys of bodies. Tests switch the setting on for their own document, as neither shows with it off.
4. `compareRenders` leaves out the keys of bodies. Tests: a kind that crosses 8, uncut and cut, and a real change.
5. Patterns of bodies in the object's space, with the cut's lists. Tests against the setting off, and one that wires stay as they are.
6. The limit of the cut (finding 1).
7. The setting on, with the helpers and tests of finding 9.
8. Guides and times.

The plan has the numbers first and the switch after `compareRenders`, which is right. New are steps 2 and 6.

## 7. Not checked

- **The proposed rule for `compareRenders` and object space for bodies only.** The prototype has the plan's rule, and object space for all attached copies.
- **Why WARP is slower** with small copies, and why its later cuts are.
- **A drawn scene with ordinary instances** and the changed shader. I only read that the flag stays off.
- **Rectangles** (domain `Instance`), generated spaces in cuts (point 6), materials of bodies by name (point 7), and a placement that two outputs show.
- **The four GPU cases of `procedural.test.ts`,** which were skipped in my runs, and the headless and MCP suites with the setting on.
- **Overlaps:** none was reported in any scene with either setting, so the runs don't test them.
- **Debug, MSVC and sanitizers.**
- **The machine was not idle,** and most series spread by 5 to 15 %. On the card, differences of a few ms are noise.
- **The bounced light column of my second timing series** is left out: the two documents took turns in one process, and each made the other's light be gathered again.
