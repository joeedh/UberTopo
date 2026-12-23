# Debugging guide: UV generation

UV generation's entries from [the debugging guide](debugging.md): uv/, uvlab, the UV tests
and benchmarks, Blender as an oracle, the .blend meshes, and the UV solver stages. Entries
live in topic files under [debugging/](debugging/); the entry format is the guide's. Add a
new UV entry to the file that fits it and list its title here.

## [UV tests, uvlab and Blender](debugging/uv-tools.md)

- A UvTestMesh test finds polygon p's chart at the wrong face row
- A UV metric changes under an axis permutation of the mesh
- A debug-render test finds no pixel of a line's colour
- A .blend mesh fails to build with InternalError, keyed by an edge
- A UV debug golden changes after adding an overlay
- Blender's unwrap warnings don't reach the Python script
- A Blender pin doesn't keep its UV bit for bit
- Other Blender API surprises (W7)
- blender-* runs are refused as "stale Blender data"
- Blender's unwrap of an n-gon measures far from exact on a face that should be
- A translation probe isn't bit-identical although the translation is exact
- A UV test or uvlab exits with code 127 and "allocation error"
- A composed `UvTestMesh` won't build (`build_complex` returns false)
- A pin in a test mesh has no effect
- A benchmark runs 2–2.5 times slower than the same code did days before (W19)
- uvlab's `timing.json` gave 0 ns for the `unwrap` and `auto` runs (W19)
- A probe that permutes a test mesh changes its IDs too (W18)
- The UV family tests take minutes, and ASan jobs time out
- A leak report under LSan in the long overlay and UV case tests (open)

## [UV solvers](debugging/uv-solvers.md)

- A solver reports "converged" on a stalled line search, or never converges on an exact chart
- Preconditioned CG is far slower than a direct solve on LSCM
- GMRES on Tutte's mean-value system stalls short of its tolerance
- ABF++ drives an angle toward 0 and stops short of its constraints
- A flip-guarded ARAP line search flips a good triangle
- ARAP's pin similarity, fitted to a reflected layout, gives the wrong scale
- Tutte+SD takes half an hour on a chart of 10⁶ triangles
- A benchmark linked against sculptcore's SuiteSparse fails to start, or OpenMP aborts
- ARAP's global step costs as much to factor as LSCM
- `Ldlt` reports `Singular` on a healthy SD Hessian under another ordering
- A nonlinear solve from an almost exact start stalls at its minimum
- `drop_zeros` makes the sphere's LSCM factor bigger
- A very large chart among many small ones factors on one thread
- ARAP stays near 6 s after the scalar mode

## [UV charts and packing](debugging/uv-charts.md)

- A grid texture bends on a flat wall
- The UV overlap test runs out of memory on stacked charts
- A chart's centred positions change when the mesh is translated
- A UV stage hangs on a case with thousands of charts
- A chart flips between accepted and rejected when the solve changes by rounding
- The UV stages see a random vertex numbering, whatever the mesh's order
- One chart's truncated overlap test rejects every chart of a stage
- A fallback-chain test reports fewer attempts than steps it stubbed
- Cutting a closed chart along one edge leaves it closed
- The seam pipeline's long sweep spends 50 s on one case
- Automatic charting gives different chart counts in double, float and Lattice
- Packed charts take one texel more than their size
- The packing scan spends seconds on a few large charts
- A loop-head rotation changes the cut on a closed chart (W18)
- A 180-degree rotation changes T(f) on planar rectangles (W18, not fixed)
- Feedback splits still follow the loop heads after W18b (accepted as a tie effect)
- Packing at a high density uses gigabytes (2026-12-20)
- An Auto-mode unwrap's layout rebuilds to different charts (W17)
- A merge pass joins a cube's flat sides into a cross
- A pin on a flat chart has no effect in Auto mode
