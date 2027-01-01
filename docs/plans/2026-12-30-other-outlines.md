# Plan: buildings with other outlines, and moving outlines inwards

- **Status:** draft 2, after the [pressure test](#what-the-pressure-test-changed). **Approved** ([PD-055](../procedural-decisions/from-pd-050.md#pd-055-buildings-with-other-outlines-2026-12-30)). UberTopo's part, stages 1 to 3, is built ([1](2026-12-30-other-outlines/stage-1-insets.md), [2](2026-12-30-other-outlines/stage-2-roofs.md), [3](2026-12-30-other-outlines/stage-3-table.md)). Stage 4 is built in forgedcc ([forgedcc#175](https://github.com/joeedh/forgedcc/pull/175)).
- **Where it comes from:** row 10 of the [task list](procedural-tasklist.md). The straight skeleton comes right after the minimum set (PD-006). [Plan 9](2026-12-28-small-site.md#for-the-owner) put off moving outlines, and buildings with other outlines from a table.
- **Marks:** [read] means that it is in the code, [run] that a throwaway program showed it, [not run] that it is only reasoned.

## Summary

- **Pitched roofs on any outline.** Today `roof.pitched` refuses everything but a rectangle along the axes [read]. It gets hip and gable roofs for L, T and U shapes, slanted sides and courtyards.
- **A new op `profile.inset`** moves all sides of an outline inwards or outwards by a distance. Uses are a terrace set back from the facade, a kerb around a lawn, or a strip kept free along a fence.
- **Buildings in a table can have their own outlines.** Today each row has only a width and a depth. Two small ops, `row.text` and `profile.pick`, find the outline that belongs to a row.
- **One calculation is behind the first two.** All sides move inwards at the same speed until nothing is left. The lines that the corners draw on the way are the ridges, hips and valleys of the roof (the *straight skeleton*).
- **Dividing land into parcels isn't part of this plan.** It needs streets first, and those come after water.

## For the owner

1. **What happens if an outline falls apart when it is moved inwards?** Take two rooms joined by a corridor 1 m wide. Moved inwards by more than 0.5 m, they are two outlines, but a `profile` holds only one.
   - **a. An error that names the distance at which it falls apart. Recommended.** It also stays an error for larger distances, where only the bigger room is left. In random outlines, 5% of the moves fell apart [run].
   - b. Keep the largest part. The graph goes on working, but nobody is told that a part is missing.
   - c. A new type for several outlines. Then every op that takes an outline would need a second form.
   - **In all three,** a narrow wing at the edge of a building vanishes without an error once the distance is more than half its width. The rest is still one outline.
2. **Which walls become gables?**
   - **a. The ends of wings, chosen by the op. Recommended.** An end is a wall whose two neighbours run back from it nearly parallel (within 20 degrees). An L-shaped house gets two gables, a T-shaped one three, and a cut-off corner none [run].
     - If a corner is cut off, the end beside it gets a sloped roof instead of a gable.
   - b. The user chooses each wall. That needs a new input, which ops in saved graphs can't get before [migrations](../procedural-decisions/from-pd-050.md#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30) are built. It can be added later.
3. **May very finely divided round outlines be refused?** Circles of up to 80 sides worked at pitches of 0.5 and 1. From 96 sides on, about a third failed, and half at a pitch of 3 [run].
   - **a. Yes, with an error that asks for fewer sides. Recommended.** A round tower looks smooth with 32 to 48.
   - b. No. Round roofs then need a calculation of their own, which would be a plan of its own.
4. **May the example `small_site` change?** One of its buildings would become L-shaped with a pitched roof.
   - **a. Yes. Recommended.** The frozen copy `kept/small-site-1` stays as it is.
   - b. No, make a small example of its own.

## The calculation

A new folder `shape/skeleton/` has it, without ops. `roof.pitched` and `profile.inset` call it.

- **How it works:** it finds the next time at which a side vanishes or a corner meets a side, moves everything there, joins what has met, and goes on. Everything that happens at the same time and place is handled at once. Outlines with right angles need that, because many things happen together there.
- **"The same place" means within 0.3 mm.** If the result has a fault, it tries six other values. A result counts only if its faces close, don't cross, lie in their planes and together cover the outline.
- **What a prototype showed** [run]: about 110,000 random outlines without a failure. They had right angles, slanted sides, stars and courtyards, up to 400 sides. Some were shaken by 0.1 µm to 1 cm or rounded to the grid. A few percent needed a second or third value.
- **At most 256 corners.** More is an error. Building, roof and full check together took at most 0.2 s for 256 corners [run], but one outline with 512 took 3.9 s for the calculation alone [run].
- **Same bits everywhere:** only `+ - * /` and `sqrt`. The prototype compares directions with `atan2`, which has to be replaced [not run].

## `roof.pitched` on any outline

```text
op roof.pitched 1 exact in shape:shape in kind:roof_kind=gable in pitch:float=0.75 out shape:shape
```

- **The op's definition stays the same.** Only shapes that were an error are accepted now. PD-052 allows that.
- **Rectangles along the axes keep today's code,** so their results stay the same to the bit. The kept text `house-1` has one [read].
- **`hip`:** one slope for each side. Its lower edge is the top of the wall.
- **`gable`:** as `hip`, but the end of a wing becomes an upright wall, and the ridge runs on to it. The conditions:
  - The slope is a triangle between two outward corners, and only three slopes meet at its tip.
  - Its two neighbours are nearly parallel, and each is at least half as long as the end itself. 1 cm less is allowed, as rounding decided otherwise where it is exactly half.
  - The shortest ends come first, and two neighbouring walls never both become gables.
- **`shed` on other outlines stays an error.** A single slope over an L shape has no clear low side.
- **Rounding needs three extra steps.** All points lie on a grid of 0.12 mm.
  - *Without them,* about 1 in 10 roofs failed the full check of `body.finish` if an outline with right angles was turned by an odd angle [run]. Sides that should be parallel were slightly crooked, which left slivers.
  - *Step 1:* sides that are parallel, square to each other or on one line but for the rounding are treated as exactly so.
  - *Step 2:* ridge points closer than 1 mm become one. If that gives a fault, it tries 0, 3, 10 and 30 mm, and then all of them without step 1.
  - *Step 3:* the rounded slopes are checked in plan, divided into the same triangles that `body.finish` makes. No point may be more than 5 mm off its slope.
- **How many roofs the op refuses with these steps** [run], out of random outlines with straight sides, and of rectangles with one to four rounded corners. All others passed the full check:

  | Pitch | Straight sides | Rounded corners |
  |---|---|---|
  | 0.5 | 0 of 1,511 | 0 of 576 |
  | 1 | 0 of 1,501 | 0 of 576 |
  | 3 | 0 of 1,490 | 3 of 576 |

- **Two steep slopes can't lie on each other any more.** The prototype didn't notice that at pitches of 3 and more, and failed in up to 13 of 576 cases. The check of step 3 finds it, and then the next width is tried ([stage 2](2026-12-30-other-outlines/stage-2-roofs.md)).
- **Slopes aren't always exactly flat.** On outlines along the axes they were, at pitches of 0.5, 1 and 3. Otherwise about two thirds of the slopes were off, by at most 1.8 mm on straight outlines and 5 mm on round ones [run]. `body.finish` takes them and counts them in `bent`.
- **Ids and names:** as today. A slope's id comes from the corner where its side starts, and that of a ridge point from the sides that meet there. Classes are `roof` and `gable`, and the space is `attic`.

| Refused | Why |
|---|---|
| `shed` on anything but a rectangle along the axes | See above |
| More than 256 corners | Time |
| No faultless result after all tries | [Question 3](#for-the-owner). The message asks for fewer sides |
| The highest point is less than 1 cm above the eaves, or a point of the roof, also the tip of a gable, is more than 8,192 m high | As today |

## `profile.inset`

```text
op profile.inset 1 exact in profile:profile in distance:float out profile:profile
```

- **A positive distance makes the area smaller,** so courtyards grow. A negative one makes it larger. 0 gives the same outline.
- **Sides that vanish are left out.** The older design document wanted an error there. But then a small step in a facade would limit the distance for the whole building.
- **Courtyards:** one that meets the outside becomes part of it, if one outline is left. One that shrinks to nothing when the outline grows is left out. A C shape that grows until its mouth closes gets a new one, which comes after the others.
- **Corners stay sharp.** At a corner of 10 degrees, the new corner is 11 times the distance away.
- **Keys:** a corner keeps its key as long as the side that starts there is left. If a side is cut into pieces, the first keeps the key, and the others get it with `:2`, `:3` and so on behind it. Numbers that another corner already has are skipped. Ids follow from the side's id and the piece's number.
- **A side shorter than 1 cm** is what `profile.make` refuses, and it happens just before a side vanishes (15 of 5,648 moves [run]). The op leaves such a side out and lets its neighbours meet, if that moves the corner by 5 cm at most [not run].
- **Some distances in between still give an error.** Just before a courtyard meets the outside, less than 1 cm is left between them, and `profile.make`'s checks refuse that. With a courtyard 3 m from a wall, 1.49 m and 1.501 m work, but 1.496 m doesn't [run]. *Changed after building:* this error is left only just before the outline falls apart or vanishes ([how](2026-12-30-other-outlines/stage-1-insets.md#fixed-later)).

| Refused | Why |
|---|---|
| The outline falls apart, or did so at a smaller distance | [Question 1](#for-the-owner). The message names the distance at which it first falls apart |
| Nothing is left | The message names the distance at which the last part vanishes |
| Two sides or corners closer than 1 cm | A profile can't have that. The message says which |
| More than 256 corners | Time |

## Outlines from a table

```text
type outline_corner list key:string (key) outline:string corner:string x:float y:float ring:int
op outline_corner.add 1 exact optional before:outline_corner in key:string in outline:string in corner:string in x:float in y:float in ring:int out items:outline_corner
op profile.pick 1 exact optional before:outline_corner in name:string optional otherwise:profile param corners:outline_corner out profile:profile
op row.text 1 exact in row:row structural name:string out value:string
```

- **One list has the corners of all outlines.** `outline` says which one a corner belongs to, and `corner` becomes its key in the profile. The entry's own `key` has to be different in the whole list, as in every list [read].
- **`profile.pick`** makes the outline called `name`, with the checks and messages of `profile.make`.
- **`otherwise`** is used if no corner has that name. So a table can mix rectangles from width and depth with drawn outlines. Without it, an unknown name is an error that lists the names there are.
- **`row.text`** reads a text from a column of the row, for example `key`. `row.number` does the same for numbers.
- **Only the changed building is made again.** The list goes to the group of every row, but `profile.pick` gives the others the same profile as before, and everything after it comes from the cache [not run].

## The example

- The office in `small_site` gets an L-shaped outline and a gable roof.
- **Size:** its width and depth in the table stay, as the size of the rectangle around it. The level ground uses only them [read]. Nothing checks that the outline fits into them.
- **The group `d2`** (one building) gets `row.text` and `profile.pick`. The corners are written in `profile.pick` itself, because a list on a link would need an `outline_corner.add` for each corner.
- **The group `d1`** (walls and roof) takes a list of corners today and has to take a `profile` instead.
- **The roof** is chosen by a `switch`. The pitched one needs a parapet of 0, because `roof.pitched` refuses parapets, and the others have 0.9 m [read].
- **The door** stands at the corner `a`, so the L needs a corner with that key [read].

## Stages

1. **The calculation** in `shape/skeleton/`, and `profile.inset`. Tests compare areas and distances with a second, slow way to calculate them, and check courtyards, equal events, keys, all errors, saving and loading.
2. **`roof.pitched` on any outline.** Tests put random and round outlines through the full check, compare rectangles with today's results to the bit, and check volumes, gables and windows below the eaves. `test_shape_roof.cc` expects errors for L shapes, courtyards and turned rectangles, and that changes.
3. **`row.text`, `profile.pick`, the example and the guides** (`procedural-buildings.md`, `procedural-sites.md`). A new kept text has the new ops.
4. **forgedcc:** the new UberTopo version, a test, and pictures.

The permanent tests are written and compiled, and only throwaway programs run here, as the owner asked on 2026-12-28.

## Known limits

- **No eaves that stick out,** no dormers, no flat top and no slopes with two pitches. `profile.inset` is the first step towards some of them.
- **All slopes have one pitch.** Where wings have different widths, their ridges have different heights.
- **A square that isn't along the axes gets a hip roof,** also with `gable`, because all four slopes meet in one point. If one side is 2 mm longer, it gets two gables. `frame.fit` turns it first, and then it always gets them.
- **An end with an extra corner in the middle of its wall** doesn't get a gable.
- **A misspelled name** in the table silently gives the outline in `otherwise`, if there is one.
- **Openings in gables** need an upright rectangle, and a gable is a triangle. So they are refused as today [read].
- **An outline that no row uses** isn't reported.

## What the pressure test changed

A fresh agent got the plan and the code and tried to prove it wrong, partly with programs of its own.

**Broke in draft 1:**
- **Round outlines failed,** for example a circle of 24 sides, although draft 1 said that no such failure had been seen. The rounding steps now try several widths, and [question 3](#for-the-owner) is new.
- **Small cut-off corners became gables,** and the real end beside them didn't. The rule now asks for nearly parallel neighbours.
- **There is no single "largest distance that works".** Two rooms with a corridor fall apart at 0.5 m, but at 1.5 m the smaller room is gone and one outline is left. Every distance after the first break is now an error.
- **Errors in between remain** when a courtyard comes close to a wall. The plan now says so.
- **The key with `:2` could occur twice** after two moves in a row. Pieces are numbered now, and used numbers are skipped.
- **512 corners were too slow.** The limit is 256.
- **`body.finish` with `quick` doesn't catch every bad steep roof.** Draft 2 had that as a limit. Since stage 2, the op finds them itself.
- **The example needed more changes than listed:** another input for `d1`, no parapet, and a corner `a` for the door.
- **The height limit forgot the tips of gables,** which can be higher than the ridge.

**Held:**
- `roof.pitched` may accept more without a new version (PD-052) [read].
- Rectangles along the axes keep their bits, because today's code handles them first [read].
- Lists can be inputs of groups, and the cache compares contents, so other buildings aren't made again [read].
- 2,360 roofs with cuts and steps of 1 to 30 cm passed the full check, with the rules of draft 1 [run].
- The ids of ridge points didn't collide in 3,000 outlines [run].

**Still to check while building:**
- Drawing and texture coordinates of slopes that aren't quite flat. *Checked in [stage 2](2026-12-30-other-outlines/stage-2-roofs.md#drawing-and-overlaps).*
- The replacement for `atan2`.
- Overlaps and plants around an L-shaped building. *Checked in [stage 3](2026-12-30-other-outlines/stage-3-table.md#what-was-measured).*
- Saving and loading. *Checked in stage 3.*
- The rules for keys and short sides in `profile.inset`.
