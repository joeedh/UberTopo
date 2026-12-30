# Plan: buildings with other outlines, and moving outlines inwards

- **Status:** draft 1, before its pressure test. Nothing is built.
- **Where it comes from:** row 10 of the [task list](procedural-tasklist.md). The straight skeleton comes right after the minimum set (PD-006). [Plan 9](2026-12-28-small-site.md#for-the-owner) put off moving outlines, and buildings with other outlines from a table.
- **Marks:** [read] means that it is in the code, [run] that a throwaway program showed it, [not run] that it is only reasoned.

## Summary

- **Pitched roofs on any outline.** Today `roof.pitched` refuses everything but a rectangle along the axes [read]. It gets hip and gable roofs for L, T and U shapes, slanted sides and courtyards.
- **A new op `profile.inset`** moves all sides of an outline inwards or outwards by a distance. Uses are a terrace set back from the facade, a kerb around a lawn, or a strip kept free along a fence.
- **Buildings in a table can have their own outlines.** Today each row has only a width and a depth. Two small ops, `row.text` and `profile.pick`, find the outline that belongs to a row.
- **One calculation is behind the first two.** All sides move inwards at the same speed until nothing is left. The lines that the corners draw on the way are the ridges, hips and valleys of the roof (the *straight skeleton*).
- **Dividing land into parcels isn't part of this plan.** It needs streets first, and those come after water.

## For the owner

1. **What happens if an outline falls apart when it is moved inwards?** A house shaped like a dumbbell gives two outlines, but a `profile` holds only one.
   - **a. An error that names the largest distance that still works. Recommended.** Nothing disappears unnoticed. In random outlines, 5% of the moves fell apart [run].
   - b. Keep the largest part. The graph goes on working, but a part of the outline is missing and nobody is told.
   - c. A new type for several outlines. Then every op that takes an outline would need a second form.
2. **Which walls become gables?**
   - **a. The end of each wing, chosen by the op. Recommended.** An L-shaped house gets two gables and a T-shaped one three. The op needs no new input, so old graphs aren't affected.
   - b. The user chooses each wall. That needs a new input, which ops in saved graphs can't get before [migrations](../procedural-decisions.md#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30) are built. It can be added later.
3. **May the example `small_site` change?** One of its buildings would become L-shaped with a pitched roof.
   - **a. Yes. Recommended.** The frozen copy `kept/small-site-1` stays as it is.
   - b. No, make a small example of its own.

## The calculation

A new folder `shape/skeleton/` has it, without ops. `roof.pitched` and `profile.inset` call it.

- **How it works:** it finds the next time at which a side vanishes or a corner meets a side, moves everything there, joins what has met, and goes on. Everything that happens at the same time and place is handled at once. Outlines with right angles need that, because many things happen together there.
- **"The same place" means within 0.3 mm.** If the result has a fault, it tries seven other values. A result counts only if its faces close, don't cross, lie in their planes and together cover the outline.
- **What a prototype showed** [run]:
  - Random outlines with right angles, slanted sides, stars and courtyards, up to 400 sides, some of them shaken by 0.1 µm to 1 cm or rounded to the grid: about 110,000, and no failure. A few percent needed a second or third value.
  - Times: 0.3 ms for 40 sides, 23 ms for 200 and 127 ms for 400.
- **At most 512 corners.** More is an error. A profile can have 4,096 [read], but time grows faster than the square of the number.
- **Same bits everywhere:** only `+ - * /` and `sqrt`. The prototype compares directions with `atan2`, which has to be replaced [not run].

## `roof.pitched` on any outline

```text
op roof.pitched 1 exact in shape:shape in kind:roof_kind=gable in pitch:float=0.75 out shape:shape
```

- **The op's definition stays the same.** Only shapes that were an error are accepted now. PD-052 allows that.
- **Rectangles along the axes keep today's code,** so their results stay the same to the bit. The kept text `house-1` has one [read].
- **`hip`:** one slope for each side. Its lower edge is the top of the wall.
- **`gable`:** as `hip`, but a slope becomes an upright wall if it is a triangle between two outward corners. The ridge then runs on to the wall. The shortest sides come first, and two neighbouring sides never both become gables.
- **`shed` on other outlines stays an error.** A single slope over an L shape has no clear low side.
- **Rounding needs two extra steps.** All points lie on a grid of 0.12 mm.
  - *Without them,* about 1 in 10 roofs failed the full check of `body.finish` if an outline with right angles was turned by an odd angle [run]. Sides that should be parallel were slightly crooked, which left slivers.
  - *Step 1:* sides that are parallel, square to each other or on one line but for the rounding (2.5 steps, 3 for the distance) are treated as exactly so.
  - *Step 2:* ridge points closer than 1 mm become one, and the rounded slopes are checked again in plan.
  - *With them,* 4 of 14,826 roofs failed, all of them at pitches of 3 and more on irregular outlines. At a pitch of 1, none of 4,942 failed [run].
- **The remaining failures are caught by `body.finish`,** and not by this op. Its message then names two roof faces.
- **Slopes aren't always exactly flat.** On outlines along the axes with a pitch of 1 they are. Otherwise about a third are off by at most 1.9 mm [run]. `body.finish` takes them and counts them in `bent`.
- **Ids and names:** as today. A slope's id comes from the corner where its side starts, and that of a ridge point from the sides that meet there. Classes are `roof` and `gable`, and the space is `attic`.

| Refused | Why |
|---|---|
| `shed` on anything but a rectangle along the axes | See above |
| More than 512 corners | Time |
| No faultless result after all eight tries | Not seen yet. The message asks for a slightly different outline |
| The highest point is less than 1 cm above the eaves, or more than 8,192 m high | As today |

## `profile.inset`

```text
op profile.inset 1 exact in profile:profile in distance:float out profile:profile
```

- **A positive distance makes the area smaller,** so courtyards grow. A negative one makes it larger. 0 gives the same outline.
- **Sides that vanish are left out.** The older design document wanted an error there. But then a small step in a facade would limit the distance for the whole building.
- **A courtyard can meet the outside.** If one outline is left, that is fine. A courtyard that shrinks to nothing when the outline grows is left out.
- **Corners stay sharp.** At a corner of 10 degrees, the new corner is 11 times the distance away.
- **Keys:** a corner keeps its key as long as the side that starts there is left. If a side is cut in two, the second part gets the key with `:2` behind it. Ids follow from the side's id.
- **A side shorter than 1 cm** is what `profile.make` refuses, and it happens just before a side vanishes (15 of 5,648 moves [run]). The op leaves such a side out and lets its neighbours meet, so that dragging the distance doesn't show an error in between [not run].

| Refused | Why |
|---|---|
| The outline falls apart | [Question 1](#for-the-owner). The message names the largest distance that works |
| Nothing is left | The same, with the largest distance |
| More than 512 corners | Time |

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
- Its width and depth in the table stay, as the size of the rectangle around it. The level ground and the plants use that [read].
- The group `d2` gets the list of corners as an input, and `d1` gets the roof behind a switch, so that the other buildings keep flat roofs.

## Stages

1. **The calculation** in `shape/skeleton/`, and `profile.inset`. Tests compare areas and distances with a second, slow way to calculate them, and check courtyards, equal events, keys, all errors, saving and loading.
2. **`roof.pitched` on any outline.** Tests put random roofs through the full check, compare rectangles with today's results to the bit, and check volumes.
3. **`row.text`, `profile.pick`, the example and the guides** (`procedural-buildings.md`, `procedural-sites.md`).
4. **forgedcc:** the new UberTopo version, a test, and pictures.

The permanent tests are written and compiled, and only throwaway programs run here, as the owner asked on 2026-12-28.

## Known limits

- **No eaves that stick out,** no dormers, no flat top and no slopes with two pitches. `profile.inset` is the first step towards some of them.
- **All slopes have one pitch.** Where wings have different widths, their ridges have different heights.
- **A square that isn't along the axes gets a hip roof,** also with `gable`, because all four slopes meet in one point. `frame.fit` turns it first.
- **Openings in gables** need an upright rectangle, and a gable is a triangle. So they are refused as today [read].
- **An outline that no row uses** isn't reported.

## Claims to test

1. The op table and saved graphs allow `roof.pitched` to accept more without a new version.
2. Rectangles along the axes give the same bits as today.
3. `body.finish`, drawing, UVs and `face.openings` work with slopes that are bent by up to 2 mm.
4. The largest distance in the message of `profile.inset` really works, and a slightly larger one doesn't.
5. The two rounding steps never move a wall or open a gap between the wall and the roof.
6. Group inputs can be lists, and a changed corner of one outline doesn't make the other buildings again.
7. The level ground, plants, overlaps and other parts of `small_site` need only the width and depth of a building.
8. 512 corners stay under about half a second.
