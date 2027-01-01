# Point-set relaxation: dart throwing, then a kernel relaxation pass

Status: this page is a **high-level survey** and does not contain a design. Nobody has scheduled
any of it for implementation. The page records the idea, the prior art found so far, and the open
questions, so the work can start from these notes later. Written 2026-12-05 from a conversation
with the owner.

Related docs:

- [design/procedural-core.md](../design/procedural-core.md) §4.2, the shared sampling system.
  This report is input to its "Poisson disk or blue noise" distribution.
- [environment-generation/vegetation-and-biomes.md](environment-generation/vegetation-and-biomes.md)
  §3.1, point processes and multi-class disk distributions.
- [procedural-systems/determinism-and-identity.md](procedural-systems/determinism-and-identity.md),
  stable IDs for placed points.

## 1. Summary

- **Idea:** generate an initial point set by dart throwing (maximal, so coverage is
  guaranteed), then relax it with a kernel-based particle method.
  - The kernel is the control surface: its shape picks blue or green noise.
  - A metric tensor field in the kernel gives anisotropy.
  - A kernel per class pair gives multi-class control.
  - Domain is general surfaces, not only heightfields.
- **Verdict:** sound, and close to published work, so the risk is in the engineering
  details and not in the idea.
  - The SPH-based method (Jiang et al. 2015) already does adaptive, surface and multi-class
    sampling.
  - Spectrum-targeted optimization (Zhou et al. 2012) already covers arbitrary spectra.
  - Anisotropy (Li et al. 2010) is covered separately.
  - No source found combines all of them with per-class-pair kernels. That combination
    may be new, or may only be unpublished.
- **Hardest part for UberTopo:** deterministic, partition-stable results, which none of the
  papers address. See §5.

## 2. Why relax after dart throwing

- Dart throwing, even in its maximal variants, leaves irregularity: gaps and near-minimum
  pairs next to loose regions.
- Relaxation evens the local density without giving up the early structure.
- Dart throwing gives a cheap, well-understood starting set with a hard minimum distance
  and no holes. Relaxation then improves it, provided it keeps those properties (§5).

## 3. What industry does (as far as found)

- **Unreal PCG:** a jittered-grid surface sampler, then Self Pruning for overlap removal. This
  is variable-radius dart throwing, with no relaxation. It was described from memory in
  the conversation and not checked against engine source. See also
  [procedural-systems/survey-dcc-and-engine-systems.md](procedural-systems/survey-dcc-and-engine-systems.md) §4.
- **Multi-class blue noise (Wei 2010):** no documented use in a shipped game was found.
  Practice is priority-ordered greedy placement per class.
  *(unverified: based on memory of GDC talks, not searched.)*
- **Houdini Scatter's "relax iterations"** probably push neighbouring points apart rather than
  run Lloyd relaxation. *(unverified)*
- **Rendering use of blue noise** (dither masks, TAA jitter, stochastic sampling) is
  widespread but is a different problem from object placement.

## 4. Prior art by technique

Citations below were confirmed to exist by search (title, authors, venue); content beyond
abstracts was not read unless noted.

### 4.1 Voronoi-based relaxation

- **Lloyd relaxation (centroidal Voronoi).** Easy in 2D, converges toward a hex-like lattice
  with spectral spikes. Mitigated by few iterations. On surfaces it needs a restricted
  or geodesic Voronoi diagram.
- **Capacity-constrained Voronoi, Balzer et al. 2009**, "Capacity-constrained point
  distributions: A variant of Lloyd's method" (SIGGRAPH 2009, ACM TOG 28(3)). Equal-mass cells
  fix the regularity problem, but each iteration is considerably more expensive.
- **Blue noise through optimal transport, de Goes et al. 2012** (SIGGRAPH Asia 2012, ACM TOG
  31(6)). Recasts capacity-constrained Voronoi as optimal transport.

### 4.2 Particle-based relaxation (the family proposed here)

- **SPH-based blue noise, Jiang, Zhou, Wang, Southern and Zhang 2015** (SIGGRAPH Asia 2015,
  ACM TOG 34(6), article 211). Reduces pressure variation among particles. One parameter
  moves the result between Lloyd-like and capacity-constrained behaviour. Reported
  to support adaptive, surface, volume and multi-class sampling, at about 10,000 points per
  second. Open-access PDF at Bournemouth; C++ implementations of the multi-class and surface
  variants are linked from the first author's co-author Richard Southern's page. **Closest
  prior art to the proposal. Read first.**
- **Farthest-point optimization, Schlömer, Heck and Deussen 2011** (HPG 2011,
  pp. 135–142). Moves each point to the farthest location from the rest of the set. Strong
  blue noise and a high minimum distance. Cheap and simple.
- **Electrostatic halftoning (Schmaltz et al. 2010)** and force-based meshing (DistMesh,
  Persson and Strang). Pairwise repulsion. *(unverified: cited from memory, not searched.)*

### 4.3 Spectrum and anisotropy control

- **Zhou, Huang, Wei and Wang 2012**, "Point sampling with general noise spectrum"
  (ACM TOG 31(4), article 76). Gradient descent on an energy derived from the autocorrelation
  function, to match a user-specified spectrum. This is the way to get green noise or any
  other target from a kernel or pair-correlation function without hand tuning.
  Only the abstract was read.
- **Heck, Schlömer and Deussen 2013**, "Blue-noise sampling with controlled aliasing"
  (ACM TOG). Spectrum control in the same area. *(not read.)*
- **Li, Wei, Sander and Fu 2010**, "Anisotropic blue noise sampling" (SIGGRAPH Asia 2010,
  ACM TOG 29(6), article 167). Extends both dart throwing and relaxation to anisotropic
  sampling. Applications named include stippling, remeshing and object placement.
- **Wei 2010**, "Multi-class blue noise sampling" (SIGGRAPH 2010, ACM TOG 29(4)). Two
  flavors: a hard-disk extension of dart throwing and a soft-disk (relaxation-like) one. Later
  papers say it can get stuck in local minima with poor uniformity.
- **Ecormier-Nocca et al. 2019**, "Accurate synthesis of multi-class disk distributions"
  (CGF). Already cited in the vegetation research. Matches measured per-class pair
  correlations.
- **Green noise.** Ulichney's green-noise halftoning is the origin of the term. *(no source
  found in this pass; needs a dedicated search.)*

## 5. Design considerations for UberTopo

### 5.1 Kernel as the control surface

- Blue noise: purely repulsive kernel with compact support.
- Green noise: needs a sign change (short-range repulsion, mid-range attraction), since
  green noise is clumping at a characteristic scale. Derive the kernel from the target
  pair-correlation function g(r) and not by hand (Zhou 2012 is the template).
- Multi-class: one kernel K_ab per class pair, giving cross-class control that a
  priority-ordered greedy pass cannot.
- Anisotropy: a metric tensor field M, with d² = (x−y)ᵀ M (x−y). The per-pair metric must
  be symmetric in i and j (for example the average of M_i and M_j), or forces are not
  equal and opposite and the set drifts.
- Variable density: scale the kernel radius by the local r(x), averaged per pair.

### 5.2 Risks

- **Loss of dart-throwing guarantees.** Relaxation moves points, so the hard minimum
  distance and maximal coverage no longer strictly hold. Options: a per-iteration projection
  that clamps pairs to r_min, and an optional final fill pass for holes.
- **Crystallization.** Long runs converge to a lattice. Cap iterations, anneal the step, or
  keep the kernel soft.
- **Determinism and partitioning** (the main UberTopo-specific risk).
  - Use Jacobi updates (read old positions, write new ones), not Gauss-Seidel.
  - Fixed iteration count and fixed-order reductions.
  - A tile halo of at least iterations × maximum step, so tile edges agree.
  - Candidate IDs must stay stable per the keyed-stream rules in
    [design/procedural-core.md](../design/procedural-core.md) §4.2. Relaxation may move
    points, but every point must keep its ID.
- **Surfaces.** Points must be projected back onto the surface each iteration. Heightfields
  are trivial. General B-rep faces need a closest-point query on `T(f)`, which the face BVH
  could supply (see [design/spatial-queries.md](../design/spatial-queries.md)). Tangent-plane
  forces across face boundaries and edges need a decision.
- **Cost.** About O(N·k) per iteration with a hash grid, typically 10 to 30 iterations. It
  parallelizes well.

### 5.3 Validation

- Radially averaged power spectrum and g(r), per class pair for multi-class, against the
  target. A Python reference implementation (not linked into the core) would serve as the
  oracle.
- Minimum-distance and coverage statistics before and after relaxation, to measure what
  relaxation costs in guarantees.

## 6. Open questions

- **OI-PS-1:** Is a hard minimum distance a requirement, or only a soft target?
  This decides whether a projection step is needed.
- **OI-PS-2:** How do forces and projection behave across face boundaries, edges and
  non-manifold seams of a B-rep? Per-face relaxation with a halo of neighbouring faces, or
  a surface-wide pass?
- **OI-PS-3:** What halo and iteration limits keep partitioned results identical to
  unpartitioned ones? Is exact equality (strict determinism tier) required here, or only
  statistical equivalence (fast tier)? See DEC-025.
- **OI-PS-4:** Which class-pair statistics matter for the drone-defense use? If none do
  beyond minimum spacing, priority-ordered greedy placement is enough and the kernel
  machinery is not justified.
- **OI-PS-5:** Where does the code live? A general point-set optimizer is plausibly
  general-purpose and so a litestl candidate; the surface projection is UberTopo's.

## 7. Next steps (when this is picked up)

- Read Jiang et al. 2015 in full, then Zhou et al. 2012 and Li et al. 2010.
- Run the open-source SPH implementation as a reference for spectra and timings.
- Answer OI-PS-1 and OI-PS-4 with the owner before designing anything.
- Decide where it sits relative to the shared sampling layer in
  [design/procedural-core.md](../design/procedural-core.md) §4.2.

## Sources

- Zhou, Huang, Wei, Wang 2012, Point sampling with general noise spectrum: https://history.siggraph.org/?p=110555 (DOI 10.1145/2185520.2185572)
- Jiang, Zhou, Wang, Southern, Zhang 2015, Blue noise sampling using an SPH-based method: https://eprints.bournemouth.ac.uk/22610/ and https://rsouthern.github.io/publication/sphsampling
- Schlömer, Heck, Deussen 2011, Farthest-point optimized point sets with maximized minimum distance: https://graphics.uni-konstanz.de/publikationen/Schloemer2011FarthestpointOptimized/index.html (DOI 10.1145/2018323.2018345)
- Li, Wei, Sander, Fu 2010, Anisotropic blue noise sampling: https://history.siggraph.org/?p=197294
- Wei 2010, Multi-class blue noise sampling: https://history.siggraph.org/?p=105459
- Balzer et al. 2009, Capacity-constrained point distributions: https://api.crossref.org/works/10.1145%2F1778765.1778816
- de Goes et al. 2012, Blue noise through optimal transport: https://geometry.caltech.edu/BlueNoise
- Heck, Schlömer, Deussen 2013, Blue-noise sampling with controlled aliasing: https://history.siggraph.org/?p=109174
