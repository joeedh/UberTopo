# Debugging Guide

Running log of debugging techniques, known pitfalls and their fixes. Add an entry
whenever a non-obvious problem is diagnosed.

Entries live in topic files under [debugging/](debugging/). Add a new entry to the
file that fits it and list its title here.

Entry format:

```
## <short symptom>
- **Symptom:** what was observed
- **Cause:** root cause
- **Fix / technique:** how it was found and fixed
```

UV generation's entries (uv/, uvlab, the UV tests and benchmarks, Blender as an oracle,
the .blend meshes, the UV solver stages) are in [debugging-uv.md](debugging-uv.md),
moved there verbatim in W20 (2026-12-08). Add new UV entries there.

## [Shell, scripts, git and the workstation](debugging/shell-and-git.md)

- Line endings silently changed by edit scripts
- Building the configuration matrix on the Windows workstation
- TSan: "FATAL: ThreadSanitizer: unexpected memory mapping" under WSL
- Bash heredocs with apostrophes fail in this environment
- Windows PowerShell's `Set-Content -Encoding utf8` writes a BOM
- Code with `\n` written through a shell heredoc arrives broken
- Staging a whole directory picks up other people's files
- WSL builds crawl when the sources live on /mnt/c
- Builds from the WSL mirror link stale objects
- PowerShell 5.1 edits garble UTF-8 files and add a BOM
- A failed scripted edit empties the file it was editing
- A restored source file isn't rebuilt (copy keeps the old timestamp)
- `node configureEnv.mjs cmd /c ...` hangs under Git Bash
- A scratch program segfaults before its first printf
- A Python edit run through the Bash tool writes a newline into a C string
- A rebased branch quietly reverts the litestl gitlink
- A per-function CPU profile from the command line, without admin rights
- Single-threaded timings vary by 1.5× between runs
- LeakSanitizer reports "failed to parse suppressions" under WSL
- cmd reports an unknown command for `ctest -R "a|b"` through devshell.cmd
- A graph or values text that a program printed is refused on Windows

## [Build and toolchain](debugging/build.md)

- Determinism digest differs between gcc and clang
- Undefined `litestl::platform::cpu_core_count()` when linking UberTopo tests
- "Redefinition of `UniquePtr`" when a header includes `util/memory.h` twice
- `function_ref` from a const lambda does not compile
- A random test gives other numbers under MSVC than under clang
- MSVC C4661 on an explicit class instantiation
- Only one compiler reports an undefined reference to a template's member function
- A test exits with 0xC0000409 and prints nothing
- `compile_dcc_*` tests fail under gcc with a correct error
- A quoted include in a support header fails under gcc
- clang-cl fuses a*b+c despite /fp:precise
- clang-cl dies with "LLVM ERROR: out of memory" building coredcc
- An existing build keeps the old coredcc after the tag moves
- clang-cl fails with "The paging file is too small"
- A host with exceptions off can't build uv/api.cc
- A test on the shared test library hangs instead of failing (Debug)
- A header-only test doesn't import the shared test library
- ctest's compile_* tests rerun CMake
- A POST_BUILD command with | in an argument fails with "'C:' is not recognized"
- UT_TESTS_SHARED fails to generate under Ninja Multi-Config
- fatal error C1128 in a dcc test under MSVC ASan
- check_shared_symbols fails after a library joins the shared test library
- std::find over ids fails to compile with "static assertion failed: unexpected size"
- A hand-made clang-cl ASan program prints nothing and exits with 0xC0000139

## [Tests and mutation checks](debugging/testing.md)

- litestl leak report lists objects at `test_end()`
- Sanitizer configurations fail only when mutation checks run at the same time
- A mutation "survives" because the test binary was never rebuilt
- A mutant that removes a bounds check survives on another refusal's code
- A test takes minutes under MSVC's ASan but seconds in Release
- A mutant killed on Linux survives on Windows: `long double` oracles
- A test of the editor index across a barrier passes whatever the code does
- Every mutant is killed, all at once
- Test edits that the editor refuses without saying so
- test_edit_bvh fails "rounds > 0" on a loaded machine
- A test that needs another thread to have run fails only under load
- A query bench reports no hits in a few nanoseconds
- A mutant survives because the check and the code share a rule
- Death tests and compile-fail tests on Windows (clang-cl)
- test_daylit_road times out in Debug
- A test fails right after a mutation run, with no change to its source
- A randomized test's coverage check fails after an unrelated operation is added
- An op takes 1 ms, but its run takes 100
- A changed input is measured as if almost nothing had to run
- A pinned hash of random cases differs only with Clang on Linux
- A pinned hash differs between Linux and Windows, with every compiler
- A test can't find a file that it wrote itself, and only on some machines
- A table with its entries in another order gives other rows
- Everything is filtered out, and nothing says why
- Repeated bodies are in the mesh although copies are on
- A kept text or an example doesn't notice a fault in an op
- test_dcc_proc_shapes fails after an op is added
- A variable shared by threads doesn't fail any test
- A fast path never runs, and every test passes
- Random corners differ between Windows and Linux with the same seed
- A check for rounding faults reports short edges that really lean
- A test of ties passes although rounding decides them
- A test program that crashed looks as if it had passed
- A test prints failures but its program exits with 0
- A test reports "a solid was lost" after the test itself has curved an edge
- Every deliberate mistake is found, but the test programs never started
- A lattice check rejects a right chamfer on a small body
- Two bodies pass every check, but flicker where they end together

## [Memory, lifetimes and sanitizers](debugging/memory.md)

- Leak tracker reports `insphereexact scratch` blocks
- ASan stack-buffer-overflow inside `fast_expansion_sum_zeroelim`
- gcc ASan fails on pre-existing litestl tests
- `alloc::NewArray` constructed only its first element (fixed)
- TSan heap-use-after-free in `AttrGroup::remove` (litestl `Vector::remove_at`)
- LeakSanitizer reports `getMemList` leaks in UberTopo tests
- A `function_ref` bound to a lambda temporary
- Use-after-free on a dynamic column after undoing `rebuild_regions`
- An evaluator returns garbage made of tiny doubles (`alloc::New` copies its arguments)
- `content_hash` crashes under ASan on refs into another store
- UBSan: "downcast of address ... which does not point to an object of type 'Array'"
- UBSan: "load of value 37, which is not a valid value for type 'bool'"
- A box tree crashes once it has more than a few hundred nodes
- Two equal points compare unequal
- Unrelated pointers compared with `<` in `crossings`
- A missed precomputation that only shows as a race
- A litestl Vector sorted with a bool comparator stays unsorted
- A litestl Vector appended from itself reads freed memory
- A litestl Map with 64-bit keys gets very slow
- A test crashes at exit, in the destructor of its table of ops

## [Numerics, curves and surfaces](debugging/numerics.md)

- Predicate oracle mismatches only on subnormal inputs
- A test passes in Release and aborts in Debug and the sanitizer jobs: a huge coordinate
- Attribute model suite diverges only in Release: NaN payloads
- A curve's pieces bisect forever ("too many pieces")
- A carrier fails `CurveEndpoint` at the end the test didn't build
- Root clusters just inside a segment end make sliver pieces
- A certified bound that is secretly NaN
- A vertex on a break fails `PcurveVertex` although S matches it bit for bit
- A certified approximation misses by the size of a derivative jump
- An edge on a domain's boundary is reported outside it
- A certified bound is far looser than the quantity it bounds
- A root finder reports every simple root as a grazing contact
- A pinned end makes the fit fail however finely it is refined
- An edge never certifies, but only next to a surface break
- A kink a few ulps long makes a face degenerate
- A heightfield face's gap bound is metres, not centimetres
- A pcurve fails at every vertex of one side
- Adaptive predicate tests never reach stages B to D
- A count is one too small on some turned walls
- A steep wire on the grid fails with SkeletonDegenerate
- A straight line on a road over a joint: refused, or a jump accepted
- Reading a damaged path takes 20 seconds
- A road over rough ground takes minutes to be refused
- cutBands refuses a side that looks upright
- Two nearly parallel faces seem to cross at the edge that they share
- Equal chamfers on a pyramid are refused, but only on the lattice
- A small chamfer doesn't fit, but a slightly larger one does
- Two faces cross after a chamfer where opposite faces lie in one plane
- Two triangles of a corner patch lie on each other, and the solver says they only touch
- A chamfer leaves its plane beside a divided face
- An unfolded face loses length beside a very short edge
- A dividing edge ends in the wrong place after its neighbor was moved
- A divided face makes the corner solver refuse an edge
- A straight rim gives another chamfer on the lattice than with double
- A body far from the origin can't be built, or an edit ends in RegionsFailed

## [Topology, attributes and editing](debugging/topology.md)

- Builder rejects a hand-written hole as `HoleOrientation`
- Crash in `build_regions()` after freeing elements
- Dynamic Temp columns vanish after an `AttrGroup` round trip
- Editor journal empties itself after a failed primitive
- `validate_global` hangs and allocates without bound
- Validator reports `NonPlanarFace` for a face that is planar
- `WireCrossesFace` for a wire that is meant to lie in a face
- A "structure hash" that excludes columns still changes when columns are added
- Fins on a curved edge intersect although they looked disjoint when straight
- Carriers interned before `Builder::build` are "not live"
- A split meant to swap two faces' radial order is refused with `VertexLink`
- One large face makes editing and validation slow
- A hole edit fails on one face and works on another that looks the same
- `split_face(a, b)` is refused and `split_face(b, a)` works
- `TouchingShell` for a solid that is flush with a ring around it
- `classify_face` accepts a planar face whose loops cross
- Repair repeats the same polygons in every round
- Container checks of outdoor sensors take 1.6 ms each, with the grid built
- `TouchingShell` for a sheet that touches a fin
- `TouchingShell` although the shells don't touch
- A sheet is put in the wrong region, depending on its loop's first vertex
- A vertex far above a face is accepted as embedded in it
- An undo that succeeds over a write made outside the editor
- Adding a column to a complex clears its undo history
- Moving a vertex onto its neighbour reports NonPlanarFace or NotProjectable
- A corner's attribute after a Boolean isn't what its rounded position says
- A Boolean's result has a face between two touching solids
- An editor primitive's commit pushes nothing to the journal
- Journal pool roots keyed on schema versions break after a barrier
- A pool ref reads a different value after a collect, with no error
- `write` returns false after an intern hit following `canonicalize`
- Two regions of a Boolean's result have the same hint
- A binary search for an id in a body misses some faces
- A body with a road takes seconds to load, although its complex is built fast
- Building or drawing rough ground takes three times as long as smooth ground
- The full check refuses a steep face on a heightfield, or finds no skeleton for it
- A check that asks `face_proj_axis` treats a flat face as a bent one
- Splitting a face with many holes ends the process
- Cutting a turned mesh takes far longer than the same mesh before the turn
- A chamfer has its two distances swapped in a box inside an open box

## [Spatial queries and derived caches](debugging/spatial.md)

- An index consistency check passes with stale cached keys
- An unrelated edit is refused for a fault far along a wire
- Edits become slow after a box was cut into many small faces
- A ray from a point offset off a face misses that face
- A maximum of column versions says "unchanged" after undoing a barrier
- Near-first `first_blocking` misses a block that `ordered_hits` shows
- A treelet's block area differs from the sum the checker takes
- Treelet traversal reports too few nodes
- A box tree depth bound that is only an assert
- A derived structure rebuilt on every transaction after an outside write
- Every lookup by key takes milliseconds on a complex that was just made
- A lookup misses an element after a write inside an open transaction
- printf arguments with side effects print in the wrong order
- A cached span points at the wrong points on a cold cache
- A Skeleton is slow to build on a terrain with roads
- A planar test face is skipped by the flip pass
- Flattening a road's edges in parallel is barely faster than serially
- A cache refreshed without row marks keeps a stale corner-to-coedge map
- A Boolean fails with BadOperand in Debug but passes in Release
- A drag got slower when Spatial moved onto the editor's TessCache
- A kept per-row key must be forgotten by every other writer of that row
- Spatial's first fill flattened every edge twice
- A full TessCache update after an attribute-only write
- A nearest query with an infinite radius tests every face
- clearance() reports Contact for boxes that look flush
- thickness() takes many more samples than target_samples
- thickness_at gives a bracket from 0 to the box on a flat face

## [coredcc integration (dcc/)](debugging/dcc.md)

- A coredcc edit clears its complex's undo history for no visible reason
- A random undo test's oracle reports failures the adapter is right about
- A Debug run aborts with "on a store locked by 'ubertopo::dcc::ComplexBlock'"
- A complex taken out of a held one aborts on its first column write
- A Spatial query on a block returns a null interface
- An undo or redo returns ok but nothing changed
- Undo says it worked, but the command's change is still there
- A damaged complex stream crashes in build_caches when read without validation
- loadLibrary fails with "the library already has records" in a dcc test
- A tiny complex needs about 1 MB of load limits after the read budget
- A vec3 input of NaN never reaches a command
- A random test fails on clang only, with RadialOrder after a split
- One small edit takes seconds on a large complex
- A command with an optional pointer input or output is refused before it runs
- A script's command gets an input from the call before
- The dcc rig reports "commands hold 0 ids, the journal N"
- Ids read back from a command's Bytes name nothing
- Complex's Spatial bounds are offset by the tile origin
- A kept Spatial face is stale after only an edge's range changes
- Scene does not follow a complex after a live update or a refused undo or redo
- A Spatial refill costs about 1.5 s after a curve is made
- No node type of the procedural graphs is registered after an op is added
- A test with many small documents ends without a word on Windows
- rerunHead says that there is no command to run again, or loses inputs of the last run

## [Implicit surfaces](debugging/implicit.md)

- The interval of an outline is wrong only in a small box
- The distance to a flat ellipsoid loses half its digits
- Rounding spoils a whole flat face of a contoured mesh
- A model that is minus infinity inside gets vertices far from its surface
- Two meshers split a few quads along different diagonals
- A thin sheet of a contoured mesh can't be repaired
- A fold within one fan of triangles is hidden from random tests
- The repair of a contoured mesh takes minutes
- Two equal faults differ in `memcmp`
- A surface moves by half a cell when the values are large
- A test reads garbage on Linux, but not on Windows
- The names of two flush parts are speckled
- A function of a program returns the value of another function
- Sharp edges at an angle to the grid are jagged
- A mesh depends on the number of threads only at equally long diagonals
