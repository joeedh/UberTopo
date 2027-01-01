# uvlab: the UV runner

`ut_uvlab` runs UV methods over the pathological cases and the local .blend meshes, and
writes a static HTML report for people to read. It is plan 2026-12-02-uv-generation §6.4,
work item W6; the Blender comparison is W7. ctest does not run uvlab. Tests assert on
metrics, and people use uvlab to look at the metrics.

## Building and running

```
node source/litestl/configureEnv.mjs ninja -C build/clang-cl-rel -j8 ut_uvlab
build/clang-cl-rel/source/ubertopo/tests/ut_uvlab.exe --out=OUT [options]
```

Open `OUT/index.html` in a browser.

Common runs:

- Every generated case, both baselines, double coordinates (phase 1's report):
  `ut_uvlab --out=OUT` (400 runs and 32 MB; 55 s on 2026-12-03, where W6 had measured 29 s).
- Some cases in every coordinate type: `ut_uvlab --out=OUT --cases=S1,P,T3 --coords=all`.
- One method, every view: `ut_uvlab --out=OUT --cases=D --methods=planar --views=all`.
- The local .blend meshes:
  `ut_uvlab --out=OUT --cases=blend --blend-dir=C:/dev/uv-blend-meshes`.
- With Blender's unwraps next to the baselines (1000 runs, 75 MB, 98 to 134 s for the generated cases):
  `ut_uvlab --out=OUT --methods=reference,planar,blender-abf,blender-conformal,blender-minstretch`.
- What exists: `ut_uvlab --list`.

## Options

| Option | Meaning | Default |
|---|---|---|
| `--out=DIR` | output directory (created) | required |
| `--cases=LIST` | case ids (`G1`), groups (`G`), `all` (every generated case), `blend` (every mesh in the manifest) or `blend:<id>` | `all` |
| `--methods=LIST` | method names | `reference,planar` |
| `--coords=LIST` | `double`, `float`, `lattice` or `all` | `double` |
| `--sweep=S` | `default`, `heavy` or `all`: which case points run | `default` |
| `--views=LIST` | `default`, `all`, or view names | checker, flags, charts, overlap, angle, area, stretch_l2 |
| `--size=N` | image size in pixels, 32 to 1024 | 256 |
| `--blend-dir=DIR` | the converted .blend meshes | `UBERTOPO_BLEND_DIR` |
| `--blender-data=DIR` | Blender's stored results for the generated cases | the repository's `source/ubertopo/tests/data/uv/blender` |
| `--export-blender=DIR` | write the selected cases for Blender, and exit (see below) | |
| `--blender-max-corners=N` | with `--export-blender`, skip case points above N corners (summed over layouts); 0 for no limit | 16384 |
| `--timing` | also write `timing.json`, and print the wall time by phase (W19) | off |
| `--quiet` | no progress lines | off |
| `--list` | list the cases, methods and views, then exit | |

Options take `--x=v` or `--x v`. A case that doesn't apply to a coordinate type is skipped
for that type. The exit code is 0, 1 if a run had an error (its row couldn't be built, or
its chart set couldn't) or an output file couldn't be written, and 2 for bad
arguments, a case selection that fails, or an output directory it can't create.

## What one run does

For each selected case × point × coordinate type × layout × method:

1. Build the case's `UvTestMesh` into a complex, then its `TessCache`. A .blend mesh drops
   the faces the builder refuses, and the report says how many.
2. Build the `ChartSet` in the method's chart mode: islands for `reference`, seam charts
   for `planar`. For a phase-3 stage (`MethodTraits::param`), `uv::build_method_chart_set`
   builds it, with the stage's exclusions and flip pass.
3. Run the method through `uv::run_method`.
4. Measure the result with `uv::measure`. Overlaps between charts count only for packed
   output (`MethodTraits::packed`).
5. Render the views (`uv/debug/views.h`) as compressed PNGs.
6. Grade a phase-3 method on a generated case against the expectation table: the entries
   of the method's family and the floor (`tests/support/uv_expect_eval.h`).
7. Write `metrics.json` and `report.html`.

## Output

```
OUT/index.html       the contact sheet
OUT/summary.json     every run, for machines ("uvlab-summary-1")
OUT/timing.json      wall times (only with --timing): per run, the method (ns) and the
                     later phases (measure_ns, grade_ns, render_ns, write_ns); the
                     whole lab's phases (load, build, chart sets, index)
OUT/runs/<case>-p<point>[-s<seed>]-<coord>-L<layout>-<method>/
    metrics.json     everything measured ("uvlab-run-1")
    report.html      the run's page
    <view>.png       the rendered views
```

A .blend run's directory is `blend-<id>-<coord>-L<layout>-<method>`.

- **Self-contained.** Inline CSS, no scripts, relative links only. The directory can be
  zipped or published as it is.
- **Deterministic.** Every file except `timing.json` is a function of the options and the
  code, so running again gives the same bytes. The options line in `index.html` leaves out
  the output path for this reason. `test_uvlab_output` checks it.

### The contact sheet (`index.html`)

- A summary table per group and method: runs, ok, refused, no input, failed, errors, runs
  with flips, runs with mirrored charts, runs with overlaps, and runs with every chart
  injective.
- A table per group, with one row per case, point, coordinate type and layout. Per method
  it shows:
  - two thumbnails (checker and flags), which link to the run's report;
  - the status;
  - injective charts / charts;
  - flipped triangles, with the count of mirrored charts below it;
  - overlapping boundary pairs (hover for the kinds; "+" means the count is a lower
    bound, see below);
  - the area-weighted p95 of the angle distortion log2(σ1/|σ2|) and of |log2(σ1σ2)|;
  - Sander's global L2 stretch.
- **Red** marks a refusal, a failure, a flip or an overlap. "No input" is grey: the
  layout has no UVs for `reference` to measure, which is the usual state of a generated
  case.
- **Flipped and mirrored.** A chart whose UV orientation is reversed as a whole is
  *mirrored*, which is usually deliberate and isn't marked red. A triangle is flipped
  only when its orientation disagrees with its chart's. The rule is in
  `uv/metrics/metrics.h`: the chart's signed UV area, summed over its triangles, is
  negative. The Charts and Flags views outline a mirrored chart in teal.
- The **expected** column lists phase 3's targets for the case point, from the expectation table
  (`tests/gen/uv_cases/expect.h`, W8). Each line gives the method families, the claim and its
  evidence (Theory, Blender, Baseline or Judgement); hover for the reason. A phase-3 method's
  run (a stage, `unwrap` or `auto`) is graded against its family's entries and the floor, and
  each entry is marked pass, fail or not measured (`tests/uvlab/run.cc`). For the baselines
  and the `blender-*` imports the entries aren't marked: the runs are their evidence.
  A run's page lists the same entries with their reasons, in bold where they rest on the run's
  kind of evidence (Blender's for `blender-*`, Baseline for `reference` and `planar`).
  `metrics.json` carries them as `expected`. A .blend mesh has none.

### A run's page (`report.html`)

- The case, its coordinate type, the layout, the mesh's counts, the method and its
  status.
- The views, with a legend.
- The triangle counts and every metric's statistics: mean, p50, p95, p99, max, the
  fractions above the three provisional thresholds, and how many triangles have a value.
- Stretch, texel density, pins, seams and overlaps.
- For `planar` against input UVs, the RMS distance after the best similarity
  (`compare_to_reference`).
- A table of the first 200 charts, and the excluded faces.

## Methods (`uv/param/method.h`)

A method gets the complex, the layout name and the `ChartSet`, and fills one UV per UV
vertex and one outcome per chart (Ok, Refused with a reason, or Failed). `run_method`
sizes the output (every UV unset, every chart Ok) and times `Method::run`. Then it
enforces the contract:

- an Ok chart with a non-finite UV becomes Failed ("non-finite output");
- a method that resizes its output fails every chart;
- the run is Failed if any chart failed, else Refused if any was refused or the method
  set `no_input`, else Ok.

`MethodTraits` gives the chart mode, whether the output is packed, and whether the method is
a phase-3 stage (`param`). `--methods` takes the two baselines (`baseline_methods()`), the
phase-3 stages (`uv::find_method`), the pipeline methods `unwrap` and `auto`
(`tests/uvlab/pipeline.cc`) and the three Blender imports (`blender_methods()`,
`tests/uvlab/blender.h`).

### `reference`

- The layout's input UVs, measured per island, copied bit for bit (`gather_uvs`).
- A chart with an unset or faulty input UV is Refused, and keeps what was gathered, so
  the metrics flag exactly those triangles.
- A layout with no set UV at all is Refused with `no_input`.
- The output is the stored layout, so it counts as packed: overlaps between islands
  count.

### `planar`

Each seam chart is projected along its area-weighted normal, in double, and stored as
float.

- **The normal.** The method adds up (p1 − p0) × (p2 − p0) over the chart's judge
  triangles, using the centred positions, and calls the sum n.
- **Refusals.**
  - A chart whose summed |cross| is 0 is refused: "chart has no area".
  - A chart with |n| ≤ 2⁻⁴⁰ of that sum is refused: "area-weighted normal vanishes".
    Closed charts, such as a tube or a torus, end up here.
- **The basis** (`planar_basis`). With N = n/|n|:
  - take the world axis a along which |N| is smallest (ties go to the lower axis);
  - e1 = normalize(a − (a·N)N), and e2 = N × e1.
  - The frame is right-handed, so front-facing triangles get positive UV area. For
    N = +z, e1 = +x and e2 = +y.
- **The UVs.** Each vertex gets u = (p·e1, p·e2), where p is the vertex's offset from the
  chart's centre. Every chart's centre maps to the UV origin.
- **Unpacked.** The method does not pack the charts, so the charts overlap one another at
  the origin. For this method only overlaps within a chart count.
- **Exact or folded.** The projection is exact (an isometry) on a planar chart. A curved
  chart folds where it turns more than 90° from its mean normal. Because one tangent
  direction always keeps its length, angle and area distortion are equal for `planar`.

### `blender-abf`, `blender-conformal`, `blender-minstretch` (W7)

Blender's Angle Based, Conformal and Minimum Stretch unwraps, made offline and stored
(below). They are context, never a target (P4): no expectation is "match Blender".

- **Import.** Before a case is built, each of its layouts L gains a layout
  `L@blender-abf` (and so on) holding Blender's per-corner UVs, with L's pins and seams.
  The method reads that layout like `reference`: per island (`ChartMode::Islands`), bit
  for bit, and as packed output, since Blender packs its islands into the unit square.
- **Comparison.** On the islands where L's input UVs follow Blender's, the report gives
  the RMS distance between them after the best similarity, as for `planar`. On the .blend
  meshes this shows whether the artist used Blender's unwrap.
- **No data.** uvlab marks a run without Blender's UVs as Refused, along with every chart in
  the run. The reason is one of these:
  - "no Blender data": no results directory, case, layout or method;
  - "stale Blender data": the case's mesh hash or counts changed since the results were
    made, so they must be regenerated;
  - "Blender failed on this case": Blender raised an error or changed the topology;
  - "Blender n/a for this case (P4)" and "too large to store" show as no input (grey).
- **Blender's failures (W8b).** A run with Blender's UVs is Failed, not measured as if
  Blender had solved it, in two cases:
  - Blender warned "Unwrap failed to solve N of M island(s)" (closed charts with no
    seam: T1, T2, T7, C3, C4 under every method; P1 kind=2 and P6 targets=4 under Minimum
    Stretch). The islands keep the UVs they were reset to, and the warning doesn't say
    which, so every chart is Failed, with the warning as the reason. The warning is
    also shown in the case note.
  - An island has zero UV area: every one of its judge triangles is collinear in float.
    That chart is Failed as a "zero-area island". This catches a silent collapse:
    Angle Based and Conformal collapse P1 kind=2's island to a point and warn nothing.

  The UVs are still measured and drawn, so the run's page shows what Blender left.

## Blender's stored results (W7)

One command regenerates them (Blender 5.3, about 10 s for the generated cases and 10 s
for the .blend meshes):

```
node tools/uv/blender_compare.mjs [--generated] [--blend] [--blend-dir DIR] [--blender PATH] [--build DIR] [--cases LIST]
```

With neither `--generated` nor `--blend` it does both, the .blend meshes only if
`--blend-dir` or `UBERTOPO_BLEND_DIR` names them. Commit the new
`source/ubertopo/tests/data/uv/blender/` with the change that made it stale.

What it does:

1. `ut_uvlab --export-blender=TMP` writes each case point (default sweep) as
   `export.json` and `<key>.bin`: positions, polygons, and per layout the input UVs,
   pins and seams. Cases Blender can't represent (P4's float32 positions, faces with
   holes, Virtual faces, editor steps) are listed as n/a with the registry's reason.
   Points above 16 384 corners are listed as skipped, to keep the stored data small
   (K1-p1, Z2-p1, G5-p3, Z1-p1, Z1-p5).
2. `blender --background --factory-startup --python tools/uv/blender_compare.py -- --in
   TMP --out OUT` builds each mesh exactly as exported (Blender's loop i is our corner
   i), sets the seams, the input UVs and the pins (`MeshUVLoopLayer.pin_ensure()`, the
   per-corner `.pn.<map>` attribute), selects every face but Virtual and Aperture ones,
   and runs `bpy.ops.uv.unwrap` once per method from the same input. The settings are
   fixed and stored in the manifest: Blender 5.3's defaults (`fill_holes=False`,
   `margin_method='SCALED'`, `margin=0.001`, `no_flip=False`, `iterations=10`, no
   weights, no subdivision, re-packed) except `correct_aspect=False`.
3. The script checks, per case, that the input UVs read back bit for bit
   (`roundtrip`), that the topology is unchanged after each unwrap (an error if not),
   and counts the pinned corners that kept their UV bit for bit (`pins_kept`).
4. It writes `OUT/manifest.json` (Blender's version and build hash, the settings, and
   per case and layout each method's status, warnings and offset) and `OUT/<key>.bin`
   (float32 UVs per corner).

Where the results go:

- generated cases: `source/ubertopo/tests/data/uv/blender/` (2.8 MB, in the repository);
- .blend meshes: `<blend dir>/blender/`, local only (the corpus is private, OI-UV-1).
  The script refuses a directory inside a git work tree and deletes the meshes' export
  afterwards.

The formats are in `tests/uvlab/blender.h`. Two runs give the same bytes.

What Blender's pins do (seen in the stored data):

- Angle Based and Conformal keep every pin to within an ulp. An island with a single pin
  is translated onto it, which can round the pinned UV by an ulp.
- Minimum Stretch moves the pins of an island it fails to solve (P1 kind=2, P6
  targets=4), and is far from exact on planar charts at 10 iterations.

## The .blend meshes (OI-UV-1)

The owner's models are private and UberTopo is public. The converted meshes stay outside
every repository, and nothing from them is committed.

- **Converting.**
  `node tools/uv/blend_convert.mjs --out C:/dev/uv-blend-meshes`
  - It reads `corpus.txt` in that directory: one mesh per line, as id, file (relative
    to the corpus, default `C:/blender/characters`) and mesh name, separated by tabs.
  - For each mesh it runs `blendex export mesh FILE MESH --buffer <id>.bin --compact`.
  - It writes `manifest.json`, with blendex's counts, the layouts with their pin and
    non-finite counts, and the seams.
  - It refuses to write inside a git work tree.
- **Reading.** `tests/support/blend_mesh.h` reads the JSON and its buffer with
  `tests/support/json.h`, into a `UvTestMesh`:
  - positions are mesh-local, widened to double;
  - each UV map becomes a layout, with pins from `.pn.<map>`;
  - `uv_seam` gives every layout's seams.
- **What the reader drops.** These faces are dropped and counted, because the builder
  refuses them:
  - faces with fewer than 3 corners;
  - faces that use a vertex twice;
  - faces with a non-finite position.

  `build_blend_complex` then drops the faces the builder refuses (`DegenerateLoop`,
  `NotProjectable` and the like) and builds again. A face with two consecutive corners
  at one position is one of those: the builder reports it as `DegenerateLoop`.
- **The source.** uvlab reads the meshes as the `blend` source, from `--blend-dir` or
  `UBERTOPO_BLEND_DIR`. When neither is set, the index says so and no blend case runs.
- **The test.** `test_blend_mesh` checks every manifest entry's counts and builds the
  46-face Nami mesh. It is skipped (exit 77) when `UBERTOPO_BLEND_DIR` is unset.
- **Sharing reports.** A report of blend cases shows private models, so keep it apart
  from the generated cases' report, and don't publish it without asking the owner.

## Overlap counts on stacked layouts

Some real layouts map thousands of faces onto one square: Ace's `ArmSymbolMap` maps
about 10 600 quads onto one 0.1 × 0.1 tile. Every pair of their boundary segments
touches, so the hits grow quadratically.

`OverlapOptions::max_hits_per_chunk` (8192) stops a chunk of grid cells at that many
hits. When that happens:

- `truncated_chunks` is set, and the overlap counts are lower bounds;
- containment isn't tested;
- uvlab writes "+" after the overlap count.

The cap is per chunk, so the report still doesn't depend on the thread count.

## Tests

| Test | What it checks |
|---|---|
| `test_uvlab_methods` | The contract on eight cases for both baselines; `run_method`'s repairs; `reference` bit for bit (−0 and a subnormal included), no input, and unset corners; `planar` exact on a tilted plane, folding on ¾ of a cylinder, refusing a closed tube; the basis |
| `test_uvlab_output` | Two runs give the same bytes in every file; the pages are self-contained; every PNG decodes, checked with a small inflater; argument parsing |
| `test_uv_json` | The JSON reader and writer |
| `test_blend_mesh` | The reader against the manifest, and Nami building in double and float (skipped without `UBERTOPO_BLEND_DIR`) |
| `test_uvlab_blender` | The import round trip: input UVs through the export encoding and back are `reference`'s, bit for bit (−0 and a subnormal included); the stored results agree with the default sweep (every point once, hashes, counts, layouts, `roundtrip`), and the pins kept, counted in our corner order, match the script's count in Blender's loop order; no data gives Missing, Stale or NotApplicable and refuses without crashing; uvlab runs with and without the data. Blender isn't needed. |
| `test_uv_overlap` | Includes the hit cap on stacked charts |

## Not built yet

- 3-D views (§6.3 makes these tooling).
- Packing in uvlab: packing is built (W16, `uv/pack/`), but uvlab doesn't run it.
  `planar`'s charts all sit at the origin, and the pipeline methods' charts are only moved
  apart for the renders (`spread` in `tests/uvlab/pipeline.cc`).
