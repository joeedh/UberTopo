# Barriers, curbs and pipes that follow a bend

Status: **draft 1**, 2026-12-30, not approved. The owner asked for this plan in [PD-049](../procedural-decisions.md#pd-049-shapes-twist-and-bend-in-graphs-2026-12-29).

**The problem:** `sweep` moves a section along a path, but refuses a path with bends or with a height profile. A road's line has both, so nothing can follow a road today unless somebody lists the points of the arc by hand.

**The recommendation:** one new op, `curve.chords`. It turns a path with bends and a profile into one of short straight runs that never leaves the old one by more than 2 cm. `sweep`, `curve.stations` and other ops take the result as it is. One stage, one pull request.

Claims are marked **read** (found in the code), **run** (a throwaway prototype of the op showed it) or **calculated**.

## What the user writes

A crash barrier on the right side of a road, 4.6 m from its middle, from 60 m to 340 m along it, with posts every 2 m:

| Step | Node | Values |
|---|---|---|
| 1 | `curve.chords` | `curve`: the road's own line, the one that `corridor.fit` gets. `from` = 60, `to` = 340 |
| 2 | `section.make` | The beam. x is the distance to the left of the line, so its corners are at x = -4.60 to -4.68. y is the height above the line, 0.44 to 0.75 |
| 3 | `sweep` | `section` from 2, `curve` from 1 |
| 4 | `body.finish`, `proto.make.body`, `place.set` | As for a [noise wall](../design/procedural-barriers.md#a-noise-wall) |
| 5 | `curve.stations` | `curve` from 1, **not the road's line**. `spread` = `exact`, `spacing` = 2 |
| 6 | `place.turn`, `place.at` | A frame at (0, -4.68, height), and the post |

- **The offset to the side is in the section,** so no op that shifts a path is needed.
- **`exact` and not `even`:** `even` puts a station at every corner, and now each piece has one (read).

### Posts stay at the rail

- **Between two corners the rail is a straight line.** A post on the road's true line stands off it by up to the sagitta, which is the distance from the middle of a chord to the arc. For a chord of the length s and a radius R that is about s² / 8R.
- **Posts from the result of `curve.chords` stand on the same straight lines as the rail.** Only at a corner is there a difference, because the rail's corner is a mitre. It is offset · (1 / cos(half the turn) - 1).

Measured with the prototype for a bend of 60 degrees and an offset of 4.6 m (run):

| Radius | Rule | Pieces | Length | Posts on the true line are off by | Posts on the pieces are off by |
|---|---|---|---|---|---|
| 12 m | default (2 cm, 5°) | 12 | 1.05 m | 11 mm | 1.1 mm |
| 30 m | default | 15 | 2.1 m | 18 mm | 0.7 mm |
| 120 m | default | 29 | 4.3 m | 19 mm | 0.2 mm |
| 500 m | default | 59 | 8.9 m | 20 mm | 0.05 mm |
| 30 m | 5° alone | 12 | 2.6 m | 29 mm | 1.1 mm |
| 120 m | 5° alone | 12 | 10.5 m | 114 mm | 1.1 mm |
| 500 m | 5° alone | 12 | 43.6 m | **476 mm** | 1.1 mm |

The last two rows are why an angle alone, the idea in the [bending plan](2026-12-29-graph-bending.md#questions-for-the-owner), isn't enough.

## The op

`curve.chords`, tier `Exact`, in `shape/path/`. Output: `curve`.

| Input | Default | Meaning | Allowed |
|---|---|---|---|
| `curve` | – | Any path | |
| `deviation` | 0.02 | The largest distance between the path and the result, in metres | At least 0.001 |
| `angle` | 5 | The largest turn between two pieces, in degrees, in plan | 0.1 to 30 |
| `from` | 0 | Where the result begins, in metres along the path | Inside the path, at least 1 cm before `to` |
| `to` | 0 | Where it ends. 0 is the end of the path | |

- **Both limits hold,** and the stricter one decides. With the defaults `angle` decides below a radius of 21 m, and `deviation` above it (calculated). To use the angle alone, give a large `deviation`.
- **`deviation` is measured on the path.** On the outer side of a bend the rail is off by more, in the ratio of the radii: 1.4 times for a rail 4.6 m outside a radius of 12 m.
- **Why `from` and `to`:** a road's line begins and ends outside its tile, and barriers cover a part of a road. Posts can be filtered by distance, a sweep can't. Inputs can't be added later (PD-028), so they have to come now.
- **`length` and `active`** are reserved socket names in coredcc. The op uses neither.

### How the points are computed

- **Number of pieces** in a run of the length L: the smallest whole number n with L/n · k ≤ angle and (L/n)² · √(k² + h²) / 8 ≤ deviation. k is the curvature of the arc, 1/R. h is the largest second derivative of the profile over the run, which lies at the end of one of its cubic parts.
  - This is the usual bound for a chord of a curve, so the limit holds without measuring. In 160 random lines the worst case was 0.9993 of the limit (run).
  - Transitions get pieces as short as the arc's. That is a little finer than needed, and keeps the rule and the names simple.
- **Places** come from `Measured::on_run`, the function that `curve.stations` uses, at equal distances along the run. So every corner lies on the true line.
- **Same bits everywhere:** the bends take sine and cosine from `detmath` only (read: `bends.cc`). The rest is + - * /, square root and rounding up, in double precision. The op uses no function of the C library beyond that. Rounding up allows a tiny excess, so that noise in the last bit can't add a piece. CI compares hashes from its compilers, as for the other path ops.

### Names

- **Points of the path keep their keys and ids:** `a`, `b/in`, `b/out`.
- **New corners in the bend `b`** are `b~1`, `b~2` and so on, counted from its start. On a straight run that starts at `a` and has a profile they are `a~1`, `a~2`. `ground.drape` names its points that way already (read). The ids come from the id of the run's first point and the number.
- **Cut ends** are `~from` and `~to`.
- **Faces of the sweep** get their ids from these, as always. In the column `corner` they have the key of the corner where the piece begins, and in `class` and `side` what the section says. So a rule by class, side or bend goes on working whatever the number of pieces is.

What happens after a change, for a rail with 322 faces in a bend with a radius of 120 m (run):

| Change | What happens to the faces |
|---|---|
| Another `angle` that doesn't decide, another radius with the same number of pieces, other heights | All 322 ids stay |
| `deviation` 0.02 to 0.01 | 450 faces. The 322 old ids are all there, **but each stands closer to the start of the bend:** piece 5 of 38 is now piece 5 of 54 |
| `from` 0 to 10 | The 8 faces of the first piece and its cap get new ids |
| `from` moves within a bend | The pieces of this bend are counted from the cut, other bends keep theirs |

- **So a material that was set on one piece by a click moves with a change of the fineness.** `shape.bend` with an automatic number has the same weakness, which the owner accepted (PD-049). Materials by class don't move.

## Why not change `sweep`

| | `curve.chords` | `sweep` takes bends | A second sweep op |
|---|---|---|---|
| The user chooses the fineness | Yes | No: `sweep` can't get inputs | Yes |
| Posts stand at the rail | Yes, both ops get the same path | No: `curve.stations` follows the true arc | No, the same |
| Other ops that refuse bends | Can use it too | No | No |
| New code (guess) | 200 lines | 100 lines | 250 lines |

- **May `sweep` accept later what it refuses today?** The rules don't settle it.
  - [The promise](../design/procedural-ir-text.md#old-texts) covers results: faces, ids, tables. An error isn't in its list. No kept text has a sweep that fails, so no test there would notice (read). So it isn't clearly forbidden.
  - Its next sentence says that an op in a kept text can't change "its results, its version, its inputs or its parameters". `sweep` is in two kept texts, `barriers-1` and `small-site-1` (read). A new input is therefore clearly forbidden.
  - A saved graph that shows an error today would show geometry after such a change.
  - This plan doesn't need an answer, because it adds an op and changes none.

## Paths with a profile: in

- **Every road that follows the ground has a profile,** as `ground.follow` always makes one (read). Without this, the op would be useless for the case it is made for.
- **It costs little:** one more term in the number of pieces, and the heights come from `Measured` anyway.
- **The result has no profile.** Its corners have the heights of the profile, and between them it is straight. So `sweep` takes it.
- **The rail's top follows the road to within 2 cm of height.** A curb should therefore reach at least 3 cm below the surface, or a gap can show.
- **The beam stays upright** and doesn't lean with the crossfall, as `sweep` always does it.
- **Wide sections are cut into triangles where a bend climbs.** `sweep` does that when a side isn't flat to 0.12 mm (read). For the beam above none of the sides were, up to 10% of grade. For a wall 0.5 m wide at 6% nearly all tops and bottoms were (run). The two halves have other ids than the whole side, so a small change of the grade can change ids. That is so today for corners made by hand.

## Special places

- **Tight bends:** `sweep` refuses the path if the section reaches to about 10 to 20 cm from the center of the arc, or beyond it: `the run from "b~1" to "b~2" is too short for the turns at its ends: 9.9 m to its left …` (run for radii of 10, 12 and 20 m). Up to there it works. The smallest radius of a bend is 10 m, so this concerns only barriers on the inside that are nearly 10 m from the line. The guide explains the message.
- **Short straight runs beside a bend:** without care, a straight run of 2 to 12 cm between two bends to the same side made `sweep` refuse, and so did a cut less than 9 cm before a bend (run).
  - **The rule:** a straight run that is shorter than half a piece of the bend next to it is counted as part of this bend. It loses its own corner, and the pieces of the bend are spread over both.
  - With it none of 18 such paths and none of 401 cuts were refused (run). The limits still hold, because the bound doesn't need a constant curvature.
  - The key of the corner between them, such as `c/in`, is then missing in the result.
- **Points closer than 1 cm** to the one before are left out, since a path can't have them. The last point always stays.
- **Where a straight run meets the arc,** the turn is half of that between two pieces, or less with a transition. So there is no visible kink.
- **Closed paths** have neither bends nor a profile, and come out unchanged. `from` and `to` are refused for them.
- **A path that crosses itself** is refused by `sweep`, as today.
- **Too many pieces:** the op refuses more rows than a table can have, like `curve.stations`.

## Which ops take the result

| Op | |
|---|---|
| `sweep`, `curve.stations` | Yes (run) |
| `ground.drape` | Yes, it refuses only bends (read). So a fence can follow a bend on uneven ground |
| `curve.profile`, `ground.follow`, `query.distance`, `terrain.level_along`, `switch.curve` | Yes (read). They take bends already, so they don't need it |
| `road.mouth` | It wants a drive without bends, so a curved drive may become possible (read, not tried) |
| `corridor.fit` | **No:** `the line has a corner in plan` (run). The road keeps its own line, and `curve.chords` stands beside it |

## Cost

For the beam with 8 sides, bends with a radius of 100 m, the default fineness (run, one machine, Release):

| Line | Runs | Faces | `curve.chords` | `sweep` | `body.finish` |
|---|---|---|---|---|---|
| 0.6 km, 4 bends | 105 | 842 | 0.3 ms | 2.3 ms | 7 ms |
| 2.4 km, 20 bends | 521 | 4,170 | 1.4 ms | 11 ms | 31 ms |
| 2.4 km, climbing | 557 | 4,458 | 1.4 ms | 10 ms | 32 ms |

## What it looks like

A rail with pieces of 5 degrees on a radius of 30 m, made from a list of points in today's forgedcc and drawn (run):

- **No outlines between pieces,** also without averaged normals. forgedcc fades them below 20 degrees and draws none below 10.
- **Flat shading shows the pieces up close:** a small step in brightness, and with `inspect` a faint line from the cavity.
- **`forgedcc.shadeSmooth` makes them disappear,** and the edges of the beam stay sharp, because they turn by more than its 25 degrees. A section with edges below 25 degrees needs a smaller limit, such as 10.
- **The outline of the rail still has corners** of up to 5 degrees.

## Stage

One pull request, about 200 lines and 300 of tests.

- **The op,** its line in `all_ops.txt`, and its description.
- **Tests:**
  - Distance and angle against the true line for random lines with transitions, profiles and cuts.
  - Posts against the rail's faces, on the inside and the outside.
  - Keys and ids, and what stays after each change in the table above.
  - Short straight runs and cuts at and near every corner, from both sides.
  - The full check of the body for a climbing bend.
  - Every message. A path without bends and profile comes out with the same bytes. Hashes for the compilers.
- **A new kept text,** `road-barrier-1`, with the worked example. After that the op can't change.
- **Guides:** a part "A crash barrier" in [procedural-barriers.md](../design/procedural-barriers.md), and the limit "No crash barrier can follow a bend" goes from [procedural-terrain.md](../design/procedural-terrain.md#limits).
- **forgedcc** needs only the new pin. A picture there is a good check but no stage of its own.

## Left out

- **Smooth curved faces along an arc.** `sweep` makes flat faces, and a `shape` has only straight edges.
- **An op that shifts a path to its side.** The section does it. A post with a fixed distance on an outer rail would need it: 2 m along the line are 2.3 m on a rail 4.6 m outside a radius of 30 m.
- **Beams of a fixed length** with overlaps, as real barriers have. They would be placed parts.
- **Sloping or rounded ends,** and a banked section.

## Questions for the owner

1. **Build `curve.chords` as described, and leave `sweep` alone?**
   - **Recommended: yes.**
2. **Are 2 cm and 5 degrees the right defaults?** They can't change after the kept text.
   - **Recommended: yes.** 1 cm would give 1.4 times as many faces, 5 cm fewer than two thirds. Each graph can choose its own.
