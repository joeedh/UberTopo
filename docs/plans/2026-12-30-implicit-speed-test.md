# Speed test: can empty space be skipped in programs that language models write?

Status: **counted** (2026-12-30), see [Results](#results-2026-12-30). The owner approved the limits below, this plan, its review, and the counting part. The timing part is
[done too](2026-12-30-implicit-evaluator.md#results-2026-12-30): at most 0.57 s where 10 s were allowed. Design: [implicit-surfaces.md](../design/implicit-surfaces.md).

## Question

A model is a program that returns the distance to a surface. Sampling the whole space takes 4 to 11 million samples for each model of the second pilot.
Can bounds that are worked out from the program itself prove most of that space empty?

## Test models

- **The 12 programs of the second pilot decide,** conditions C and D in
  [results-pilot-2.json](2026-12-29-implicit-experiment-data/results-pilot-2.json).
- **They are six pairs and not 12 independent programs,** since C and D solved the same tasks. Only four are mostly free formulas: both stumps (q1) and both
  fountains (q2). These four are listed separately with their own count.
- **The 12 of the first pilot are run too,** but don't count, since they are short.
- **One change:** the stump of condition D calculates its own volume on a grid of points to choose the flare of the trunk. That part (lines 84 to
  124) is cut out and the resulting number is written in: `FLARE = 13.207100591715976`.
- **Cells:** the experiment's size h = min(detail / 3, (volume of the space / 200,000)^(1/3)), and h/2.
- **The grid starts at `lo - 1.5037 h`,** like the mesher's, so no sample lies exactly on a flat face. 0 counts as outside. Cubes that lie wholly outside the grid
  are dropped and not counted.

## Method

1. **Trace.** The program runs once with p as an unknown and leaves a graph of nodes. Library shapes, `smooth_union`, `smooth_cut` and `fade` are single nodes.
2. **Check the trace.** At 100,000 random points the graph gives the same values as the experiment's interpreter, within 1e-9 of the model's size.
3. **Bounds.** For a cube with center c, each node gets:
   - its value at c,
   - an interval of its values, by interval arithmetic,
   - an interval for each partial derivative, and one bound L on the length of the gradient,
   - and the tighter of the interval and the one that follows from the value at c and the derivatives.
   - A library shape has L = 1 in its own coordinates. Bent or turned coordinates multiply this by the largest stretch of the bend.
   - Everything is widened by a small allowance for rounding.
4. **Rules that are easy to get wrong:**
   - **Library shapes:** the interval is the value at the middle of the coordinates' box ± half that box's diagonal. The variant "interval only" uses this too.
   - **Stretch** is a bound on the spectral norm of the coordinates' derivatives, so moving, turning and mirroring give exactly 1.
   - **`smooth_union(a, b, k)`:** the value rises with a and b and falls with k, so its interval follows from the ends. L = max(La, Lb) + Lk / 4. A `fade`
     has L = 1, so a fading blend can reach 1.25. `smooth_cut` follows by negation.
   - **Undecided `abs`, `min`, `max`, `clip`:** the derivative is anything between those of the two branches.
   - **Jumps** (`where` with an undecided condition, `mod`, `floor`): the derivative is unlimited. `arctan2(y, x)` jumps only where x < 0 and y can be negative.
   - **`x*x`** is a square and never negative. The square root of a sum of squares is treated as a length.
5. **Divide.** Start with cubes of 32 cells. A cube whose interval doesn't contain 0 is skipped. Others are divided into 8, down to single cells.
6. **Three variants:** interval only, derivatives only, both (the two intervals are intersected at every node).

## What is counted

| Count | Meaning |
|---|---|
| Cubes | Cubes whose bounds were calculated, on all levels |
| Remaining cells | Single cells that couldn't be skipped |
| Samples | Different corners of the remaining cells |
| Surface cells | Remaining cells whose corners have different signs |
| **Work** | Samples + 5 × cubes. One bound is taken to cost as much as 5 samples |

**Also reported,** because growth alone can't show a useless bound (finding 1):

- **Work / full grid** at h and h/2. A model near or above 1 isn't a success, whatever its growth.
- **Remaining cells / surface cells,** and remaining cells / cells whose value at the center is small enough that even a perfect bound would keep them.
- **Work with 10 and 20** samples for one bound, and with division stopped at blocks of 2 and 4 cells.
- **The share of the program that is still undecided** in a cube, for each cube size. Cones of a sweep and edges of an outline count one by one.

## Limits, fixed before the first measurement

1. **No cell with surface is skipped, in any model.** Checked on a grid twice as fine as h: no skipped cube has a sample with the
   opposite sign or a value outside its interval. **And at every node:** in random cubes of all sizes, with extra ones at the axis, at the back side of
   the angle and at sector borders, sampled values lie in the interval and difference quotients within L.
2. **Work grows at most 5 times from h to h/2,** in at least 10 of the 12 models, with both bounds.
3. **At most 10 s for the slowest model** in C++ on 4 threads. That belongs to the timing part.

## What follows

- **1 fails:** an error in the bounds. It is repaired and everything is repeated.
- **2 holds and work / full grid is well below 1:** the timing part is proposed to the owner. If two of the four formula programs fail, that is said first.
- **2 fails:** the formulas to blame are found, and the ways out in the design are put to the owner.

## Practical

- **The code is throwaway Python** in the session's temporary folder. The results are written here.
- **At most 4 processes at once,** because other sessions build on this machine. Counts don't depend on its load.

## Results (2026-12-30)

**Limit 2 holds in all 12 models:** work grows 3.94 to 4.23 times from h to h/2. All four formula programs are among them.

Work as a share of the full grid, with both bounds:

| Program | Full grid at h | Work at h | Work at h/2 | Growth | Remaining / surface cells at h/2 | Undecided share of the program in a cell |
|---|---|---|---|---|---|---|
| **q1C stump** | 6.4 M | 17 % | 9 % | 3.94 | 1.22 | 9 % |
| **q1D stump** | 6.4 M | 18 % | 9 % | 3.96 | 1.25 | 10 % |
| **q2C fountain** | 7.3 M | 40 % | 21 % | 4.03 | 1.77 | 5 % |
| **q2D fountain** | 7.3 M | 58 % | 30 % | 4.01 | 2.39 | 6 % |
| q3C coral | 8.0 M | 21 % | 11 % | 4.00 | 1.24 | 4 % |
| q3D coral | 8.0 M | 20 % | 11 % | 4.00 | 1.21 | 4 % |
| q4C hydrant | 11.7 M | 23 % | 13 % | 4.23 | 1.52 | 10 % |
| q4D hydrant | 11.7 M | 22 % | 12 % | 4.22 | 1.50 | 11 % |
| q5C crab | 4.5 M | 19 % | 10 % | 4.00 | 1.20 | 13 % |
| q5D crab | 4.5 M | 19 % | 10 % | 4.00 | 1.20 | 15 % |
| q6C weather station | 11.4 M | 5 % | 3 % | 4.11 | 1.40 | 17 % |
| q6D weather station | 11.4 M | 5 % | 3 % | 4.09 | 1.37 | 16 % |

- **The bounds are almost as good as they can be.** Except in one fountain, they keep about as few cells as a perfect bound of steepness 1 would. In q2D they keep 1.9 times as many.
- **Most of the work is the bounds themselves.** Stopping at blocks of 4 cells and sampling those brings the work at h/2 down to 1 to 11 % of the full grid.
- **If a bound costs 20 samples and not 5,** dividing down to single cells is a loss for q2D (111 % at h/2) and nearly one for q2C (78 %). So the size of the
  last blocks matters.
- **Intervals alone do nearly all of it.** At h they need at most 3 % more work than both bounds together. Derivatives alone need up to twice as much. In this
  variant a library shape already uses its steepness of 1.
- **Shortening the program is worth a lot:** in a single cell only 4 to 17 % of the program is still undecided.
- **The short programs of the first pilot** behave alike: growth 3.9 to 4.2.

**Limit 1 holds in all 12 models:** no surface was skipped.

- **Skipped cubes:** all 1,835,973 cubes skipped at cell size h were sampled with step h/2, 1,099 million points. None had the wrong sign or a value
  outside its interval.
- **Every node:** in 2,880 cubes for each program, no value left its interval and no difference quotient exceeded L. The 12 programs passed with all three
  variants, and three programs of the first pilot with both bounds.
- **The check can find errors:** it found all four errors that were planted in the rules.
- **Not checked this way:** the cubes skipped at h/2. They use the same rules. Sampling also can't prove a bound; it only fails to find a fault.

**What this doesn't show:** seconds. The counts take a bound as 5 samples, which is a guess, and say nothing about how fast either is in C++.

## Review by a fresh agent (2026-12-30)

It called the idea sound for these programs, and the plan as first written too easy to pass. All 12 findings were adopted.

| Finding | Change |
|---|---|
| 1. Growth of at most 5 can hardly fail. In its estimate, bounds that were 20 times too loose still grew 3.1 to 4.8 times, while costing up to 4 times the full grid | More numbers are reported; the owner's limit stays |
| 2. "10 of 12" can pass while half of the formula programs fail | The four are listed separately |
| 3. No rule for `smooth_union` with a varying k. "The larger L" is wrong: it measured 1.249 | Rule added |
| 4. A check of the final value alone hides wrong rules: 0 changes of sign, but values outside their bounds | Check at every node |
| 5, 6, 7. Rules for library shapes, stretch, squares, undecided branches and `arctan2` were missing or loose | Rules added |
| 8. A grid that starts at the space's corner hits flat faces exactly | The mesher's offset |
| 9. Dividing down to single cells makes the bounds dominate the work | Blocks of 2 and 4 cells are reported too |
| 10. Shortening the program wasn't counted, though the design depends on it | Share of undecided parts |
| 11, 12. Which lines to cut from the stump, and details of the trace | Taken over |

It measured the library shapes: none changes faster than the distance, inside or outside. It also found no solid at the walls of any space.
