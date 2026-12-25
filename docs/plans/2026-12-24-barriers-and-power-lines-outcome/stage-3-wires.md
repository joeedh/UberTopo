# Plan 6, stage 3: hanging wires

Part of [the outcome](../2026-12-24-barriers-and-power-lines-outcome.md).

**Built:**

| Files | What they have |
|---|---|
| `shape/body.*` | `BodyParts::wires`: edges with a catenary that belong to no face, with an id, a radius, a material and a draw key |
| `shape/wire.*` | `wire.span`, and `add_wire_ops`, which adds it to a table. The tables of existing hosts stay as they are |
| `topo/regions.*` | `build_regions` skips four stages if a complex has no faces. `build_regions_all_stages` never skips them, for the comparison in the tests |

- **`shape/` now links `curves/`.**
- **Nothing changed in `proc/` or `dcc/proc/`.** The bridge has the op as a node type with nothing of its own. No code bakes instances into a document yet, so nothing there had to learn about wires.

## What differs from the plan

- **More columns are dropped** than the plan listed. `attached_to`, `attached_connector`, `mate_connector` and `mate_offset` go too. They say how the connector's part was mated, which isn't true of the wire.
- **`next` becomes null** if the next pair has no wire. In other columns of refs, a ref to a row that isn't in `pairs` stays, because it can name a row of another table.
- **A different wire costs about 0.17 ms,** a little more than the 0.15 ms that the plan expected.
- **Two more refusals:** a wire that would hang lower than a body has room (8,192 m below its first end), and one that is almost vertical with a sag about as large as its span.

## Wires in a body

- **How they are built:** the builder makes the edges, then `build_body` writes the columns `.e.curve` and `.e.range` itself. The editor would need 13 s for 300 wires.
- **Columns of the edges:** `wire.radius`, `mat.name` and `proc.draw`. A body without wires doesn't have them, so it has the same bytes and the same hash as before. The pinned hashes and the kept texts didn't change.
- **The curve is saved as one number,** the catenary's parameter. Reading a body calculates the rest again, and refuses the text if anything differs.
- **The tolerance `.g.skeleton_tol` is 8 steps (1 mm)** in a body with wires. The default of 1/64 is meant for metres. On the grid it is 1/64 of a step, which steep wires can't reach ([debugging entry](../../debugging/numerics.md#a-steep-wire-on-the-grid-fails-with-skeletondegenerate)).
- **Wires and faces can be in one body.** No op makes one yet, but a test does.

## `wire.span`

- **What a prototype depends on:** the distance of the ends in plan, their difference in height, and the sag, each rounded to steps of 0.12 mm. The direction of the line and the place of the poles aren't part of it.
- **1,000 poles in random directions,** 40 m apart on flat ground, share one prototype. On uneven ground each pair of poles has its own. The wires of a pair still share it if they rise by the same amount and are equally long. At a corner the outer and the inner wire have different lengths.
- **The far end is off by at most 0.09 mm,** half a step in length and half a step in height. The near end is exactly at `frame`. So two wires that meet at one insulator are less than 0.1 mm apart.
- **Only the origins of the two frames count.** They can be tilted, turned or mirrored.
- **The sag is measured from the middle of the straight line,** also for sloping spans. A sloping wire with little sag has its lowest point beyond one end.
- **With `of_span`** the sag grows with the square of the span, and stays between 1 mm and the span.
- **Draw keys** come from the word `wire` and the draw key of the pair. They don't depend on ids or on the depth of groups.

## Wires in the other ops

| Op | What happens |
|---|---|
| `proto.make.body` | Works |
| `body.set_columns` | Works, and keeps the wires |
| `body.finish` | Makes bodies from shapes, which have no wires |
| `body.realize` (stage 4) | Has to refuse them |

## What was tested

Clang, RelWithDebInfo, on one machine. All 66 programs passed: the 31 `test_proc_*`, the 17 `test_shape_*`, the 16 `test_dcc_proc*` that aren't labelled `long`, `test_topo_regions` and `check_coredcc_includes`. Together they took 50 s.

| Test | What it shows |
|---|---|
| `test_shape_wire` | By hand: ends, sag and shape against a catenary that the test finds itself, sharing, a moved pole, `of_span`, all refusals with their texts, lines with `attr.join` on open and closed paths and with rows filtered out, refs, the saved form, renaming, damaged bytes, wires beside faces, a saved state, groups, sizes for the cache |
| `test_shape_wire_random` | Random spans, slopes, sags and frames, see below |
| `test_topo_regions` | Both ways of `build_regions` give the same complex and the same report, for complexes without faces |
| `test_dcc_proc_shapes` | `wire.span` as a node type, with a change of the sag and undo |

**A larger random run, done once by hand,** with 86,588 accepted wires from 1 cm to 8,000 m:

| Compared | Largest difference |
|---|---|
| Far end and `to_frame` | 0.0863 mm |
| Points of the curve and the test's own catenary | 6.2 · 10⁻⁷ steps |
| Sag | 7.5 · 10⁻⁸ steps |

- **Every accepted wire passed the full check,** also one that is 735,000 times as high as long. 59,032 have their lowest point between the ends.
- **Saved forms:** one wire of each table was saved and loaded with the same hash. Changed bytes were refused or gave another value.
- **172 wires were refused:** 158 for hanging too low, and 14 for being too steep. Those 14 are at least 220,000 times as high as long, with a sag as large as the span.
- **The run found one mistake,** which is corrected. A sag as large as the span could be refused because of rounding.
- **Hashes** of a body, of four tables of wires and of a line are fixed in the test, so that every compiler has to give them.

**Times,** the median of several runs. A "kind" is a different prototype.

| `wire.span` | In the op | The whole run |
|---|---|---|
| 100 pairs, 1 kind | 0.33 ms | 0.40 ms |
| 100 pairs, 100 kinds | 17 ms | 18 ms |
| 3,000 pairs, 1 kind | 3.9 ms | 5.4 ms |
| 3,000 pairs, 1,000 kinds | 167 ms | 172 ms |
| 3,000 pairs, 3,000 kinds | 467 ms | 524 ms |

| `build_regions` on one wire | Time |
|---|---|
| Before this stage | 0.25 ms |
| With the tolerance of 8 steps | 0.027 ms |
| With the shortcut too | 0.006 ms |

- **The plan's limit** is 300 ms for a first run with 1,000 poles on flat ground. Three wires for each pair of poles take about 5 ms of it.
- **On uneven ground** the same line has about 1,000 kinds and takes about 170 ms. If all 3,000 wires differ, they alone take over 450 ms.
- **Where the 0.17 ms go:** about 0.12 ms to `build_body`, 0.03 ms to the hash and 0.014 ms to finding the curve.
- **Memory:** about 33 KB for each different wire, so about 100 MB for 3,000.
**Not tested:**
- Other compilers and the sanitizers, which are left to CI.
- How the wires look. `test_shape_wire --line FILE` writes a line with six poles as JSON.

## For the later stages

- **`body.realize`** can find wires with `BodyParts::wires`, and has to refuse a body that has some.
- **Stage 5:** `wire.span` gives a table of instances with `frame` and `prototype`. The guess in `g2_recipe` expects an output `body`.
- **If uneven ground has to be faster:** copying a finished body and changing only its second point, its curve and its range would take about 0.08 ms for each kind, by estimate. It isn't built.
