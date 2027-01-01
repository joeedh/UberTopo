# Learned multi-pass tile generation: evaluating a proposal

Part of the [environment-generation research set](README.md).

Research status: November 2026. The document evaluates a design and does not survey the
literature. Prior art is cited from memory and was not re-verified by search in this session;
check the references before relying on details.

---

## 1. The proposal

The idea was originally framed for game levels:

- Several procedural modelling systems (terrain, buildings, vegetation, roads, …) each produce
  content that can be cut into tiles.
- A trained model takes a grid of meaningful tags or values and outputs a variable number of
  tiles per cell, each drawn from one of the procedural systems.
- Generation runs in several passes. Different trained models add detail at successively finer
  grid resolutions.

This doc asks whether the idea fits UberTopo, and what has to change for it to work.

## 2. How it relates to existing UberTopo research

Most of the structure is already recommended elsewhere. The new part is the learned model at
each pass.

- **ML proposes, procedural disposes.** [ml-generation.md](ml-generation.md) §1 recommends that
  learned models supply parameters or layouts and never emit final kernel geometry. In this
  proposal the model only chooses among generators, so it complies.
- **Coarse-to-fine levels.** [large-world-and-lod.md](../procedural-systems/large-world-and-lod.md)
  §2.2 already defines four levels (region, district, tile, on demand), with data flowing down
  only. Each pass of the proposal maps onto one of these levels.
- **Ownership by anchor point and locality classes.** The same doc (§2.1–2.2) covers element
  ownership across cells and classifies operations as pointwise, bounded-radius or global. These
  answer most of the "sliceable" question (§4.2 below).
- **Real data as skeleton.** [real-world-data-sources.md](real-world-data-sources.md) §1 and §9
  put surveyed data first and procedural fill-in second. That determines where the training
  signal should come from (§4.1).

## 3. Prior art

| Work | Relevance |
|---|---|
| Merrell, *Example-based model synthesis* (I3D 2007) | Tiles with adjacency constraints, solved over a 3D grid |
| Gumin, *WaveFunctionCollapse* (2016) | Popular version of the same idea; tile "sockets" at edges |
| Summerville et al., *PCG via Machine Learning* (IEEE Trans. Games 2018) | Survey of learned level generation, mostly 2D game levels |
| Talton et al., *Metropolis procedural modeling* (ToG 2011) | Fitting grammar parameters to a target: inverse procedural modelling |
| Ritchie et al., *Neurally-guided procedural models* (NeurIPS 2016) | A network that learns to make procedural sampling fast, i.e. amortised inference |
| Hao et al., *GANcraft* (ICCV 2021) | Semantic voxel grid → scene, but output is rendered images, not geometry |
| Raistrick et al., *Infinigen* (CVPR 2023) | Fully procedural natural scenes; no learned layout stage |
| CityX, CityGenAgent | Learned front end producing procedural programs; see [ml-generation.md](ml-generation.md) §3 |

The proposal sits between WFC (local tile constraints, no learning) and CityX (learned program
synthesis, no grid).

## 4. Assessment

### Strengths

- **Procedural code builds all the geometry.** The model selects and parameterises generators and
  never produces mesh data. So there are no learned mesh artefacts, and the output keeps its
  semantics, editability, LOD ladder and determinism.
- **Passes produce LODs.** The output of each pass is itself a usable level of detail.
- **The learned part is replaceable.** A pass can be swapped for a hand-written rule set, a
  different model, or manual authoring without touching the generators.

### 4.1 The training signal

This is the central question. If the training data is produced by our own procedural systems,
the model learns a distribution we already have. That only helps in one case: when the
procedural process is slow (a global solver, annealing), the model can learn to reproduce its
result quickly.

The useful targets are things the procedures can't produce on their own:

- **Games:** hand-authored levels. The model learns designers' habits.
- **UberTopo:** the real world. The input grid is GIS data (land cover, zoning, OSM/Overture
  tags, DEM, building footprints, canopy height). The target is lidar or photogrammetry of the
  same site.
  - Training pairs come from inverse procedural modelling: fit generator choices and parameters
    to the observed site, offline and slowly.
  - The model then learns to predict those fits from GIS data alone. That is amortised inverse
    procedural modelling.
  - At inference it fills in sites where only GIS data exists, which is the common case for
    vulnerability surveys.

The fitting step is expensive and needs per-generator fitting code. It is the main cost of
this approach.

### 4.2 "Sliceable" means different things per content class

| Class | Examples | Boundary handling |
|---|---|---|
| Field | terrain, ground cover, vegetation density, soil/material maps | Slices naturally. Neighbours must agree on value and first derivative at seams. Pointwise or bounded-radius ops with a halo |
| Object | buildings, towers, vehicles, individual trees | Not sliced. Owned by the cell containing its anchor; geometry may overhang into neighbours, which see it through the halo |
| Network | roads, rail, rivers, power lines, pipelines | Not local. Connectivity and flow direction are global properties |

- Slicing finished geometry after generation cuts objects in half. Instead, each generator
  should take **boundary conditions as input**: an edge "port" describing what crosses each
  cell edge. Such ports generalise the socket idea of WFC to continuous data.
- A port carries, per edge:
  - terrain height and slope profile along the edge,
  - ground-cover class intervals,
  - network crossings: a reference to the curve, its station along the curve, and the
    cross-section at the crossing,
  - halo objects that overhang the edge.

### 4.3 Networks need a global solve

A model that sees a local grid can't guarantee that a river reaches the sea or that a road
network is connected.

- Run hydrology and road/rail layout as explicit global solves at levels 0–1.
- Their output becomes a constraint for later passes, delivered through the ports in §4.2.
- Road and rail centrelines are curves in the B-rep geometry store (P4a curves work).
  Tiles consume these curves; they never invent network geometry.
- A learned model may still propose the network (for example from a road-class density
  field), as long as a deterministic solver turns the proposal into a valid graph.

### 4.4 Variable output per cell

"A variable number of tiles per cell" fits an autoregressive set decoder better than a fixed
number of output slots:

- Per cell, the model emits a sequence of tokens and then a stop token.
- Each token is (generator id, anchor position quantised to a world-anchored lattice, typed
  parameters).
- Generator parameters must be typed and bounded so a decoded token can be checked before
  anything runs. [ml-generation.md](ml-generation.md) §8 already recommends typed, sampleable
  parameters for this reason.

### 4.5 Errors compound across passes

A coarse pass can't see constraints that only appear at fine resolution. Example: a parcel
assigned "warehouse" that is too narrow for any warehouse generator.

- Option A: give each generator a **feasibility query** (can it satisfy this footprint and
  these ports?). Use it during training as a penalty and during inference to reject tokens.
- Option B: bounded backtracking. On failure, the fine pass reports back and the coarse cell
  is re-sampled. This breaks the "data flows down only" rule from
  [large-world-and-lod.md](../procedural-systems/large-world-and-lod.md) §2.2, so it must be
  an explicit, bounded iteration, not a hidden dependency.
- Option A is preferred. Option B is a fallback for rare failures.

### 4.6 Determinism

UberTopo has a determinism contract
([04-identity-versions-journal.md](../../design/core-data-model/04-identity-versions-journal.md)).
Neural inference doesn't fit it well: GPU inference is not bit-reproducible across hardware,
drivers or batch sizes, and a tiny logit difference can flip a sampled token.

- **Treat the model's output as recorded input data, not as a pure function.** Store each
  pass's output (the refined semantic grid or token set) as a design record. Regeneration reads
  the record; it does not rerun the model.
- Sampling, when it happens, uses keyed RNG derived from the cell's world-anchored key, so the
  sample is reproducible given the same logits.
- Rerunning the model is an explicit "re-propose" edit, recorded in the journal like any other
  edit.

## 5. Recommended variant: learned semantic refinement

We suggest changing each pass so that the pass outputs **semantics, not tiles**:

- Pass *k* reads the semantic grid at resolution *k* plus constraints from the global solves.
- It outputs a semantic grid at resolution *k+1*: tags, generator choices and typed parameters
  per cell, plus anchored object tokens (§4.4).
- Procedural generators turn the final semantics into geometry deterministically, using ports
  for boundary conditions.
- Tiles become a caching and streaming unit only. The model never reasons about them.

```
Level 0  GIS rasters + vectors ──► [global solves: hydrology, arterial roads] ──┐
                                                                                │ constraints
Level 0→1  learned pass: land-use zones → blocks, stands, water bodies ◄────────┤
Level 1→2  learned pass: blocks → parcels, typology + params, tree tokens ◄─────┘
Level 2→3  generators (deterministic): buildings, plants, street furniture, fine terrain
```

Why this split:

- The learned part stays small and can be swapped out (see the "do not depend on any single
  ML model" rule in [ml-generation.md](ml-generation.md) §8).
- The procedural part can be tested without any ML.
- A person can author or edit the semantic grid directly. Test scenarios need this ("put a
  substation here, fenced, next to a two-lane road"). An LLM front end that writes programs
  (CityX-style) can target the same grid.
- Surveyed data overrides learned data cell by cell, following the precedence rule
  surveyed > inferred > procedural from
  [large-world-and-lod.md](../procedural-systems/large-world-and-lod.md) §2.2.

## 6. Evaluation

- **Domain metrics,** as in [ml-generation.md](ml-generation.md) §8: morphometrics for urban
  layout, drainage statistics for terrain, stem-density and gap-fraction for forests.
- **Hold-out site comparison:** generate a stand-in for a site from GIS data alone, then
  compare it with the real lidar for that site.
- **Sensor-level comparison:** run the downstream simulations (line of sight, acoustic
  propagation, camera views) on the real site and on the generated stand-in, and compare the
  results. This is the metric that matters for drone defense, and it can feed back into
  training.

## 7. What this implies for the kernel and procedural core

- Every generator declares:
  - its locality class and halo radius (already recommended),
  - the ports it consumes and produces,
  - its typed parameter schema,
  - a feasibility query (§4.5).
- Semantic grids are attribute data on a world-anchored lattice, stored with the same
  copy-on-write paging as other attributes, so passes can be snapshotted and diffed.
- Every entity carries a **provenance** attribute (surveyed, fitted, learned, procedural)
  with confidence. This extends the provenance requirement in
  [real-world-data-sources.md](real-world-data-sources.md) §9 step 7.
- Generators must emit sensing properties (acoustic and radar materials, surface roughness),
  not only shape; see [sensing-properties-and-lod.md](sensing-properties-and-lod.md).

## 8. Applicability to games

The architecture carries over to games with two differences:

- The training target is authored levels, not survey data, so §4.1 is easier: no inverse
  fitting is needed if the levels were built from the same generator library.
- Determinism across hardware matters less, but recording pass outputs (§4.6) is still useful
  for save games and multiplayer consistency.

## 9. Open questions

- Which generators are worth writing inverse-fitting code for first? Buildings (footprint +
  height + roof from lidar) look cheapest and most valuable.
- What is the smallest useful training set: how many surveyed sites per region typology?
- Should each pass be one model across all content classes, or one model per class
  (buildings, vegetation, ground cover) sharing an input grid?
- Can the feasibility query (§4.5) be made cheap enough for use inside a training loop, or
  does it need its own learned approximation?
- How should a learned pass report uncertainty, so Monte Carlo runs can sample alternative
  refinements of the same site?

---

## References

- P. Merrell, *Example-based model synthesis*, I3D 2007.
- M. Gumin, *WaveFunctionCollapse*, 2016 (GitHub: mxgmn/WaveFunctionCollapse).
- A. Summerville et al., *Procedural Content Generation via Machine Learning (PCGML)*, IEEE
  Transactions on Games, 2018.
- J. Talton et al., *Metropolis procedural modeling*, ACM ToG 2011.
- D. Ritchie et al., *Neurally-guided procedural models*, NeurIPS 2016.
- Z. Hao et al., *GANcraft*, ICCV 2021.
- A. Raistrick et al., *Infinite photorealistic worlds using procedural generation (Infinigen)*,
  CVPR 2023.
- CityX and CityGenAgent: see [ml-generation.md](ml-generation.md) references.
