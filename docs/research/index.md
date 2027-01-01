# Research index

Everything under `docs/research/`. Update this file whenever a research document is added, moved, renamed or removed. The index of all other documents is [docs/index.md](../index.md).

- [README.md](README.md) — **Start here.** Synthesis across all research tracks: answers to the requirements questions (2- vs 3-manifold, holes, attributes, curves, queries), the convergent architecture, cross-track disagreements, consolidated open questions, next steps.

- [sculptcore-brep-reference.md](sculptcore-brep-reference.md) — Sculptcore's SoA mesh B-rep as a reference: what carries over, what must change, what to add

- [uv-unwrapping.md](uv-unwrapping.md) — UV unwrapping: parameterization methods (Tutte, LSCM, ABF++, ARAP, SLIM, BFF), quality metrics, charting, packing, UDIM and lightmap conventions, with sources

- [instance-transform-models.md](instance-transform-models.md) — Survey: what Maya, 3ds Max, Houdini, Fusion 360, SolidWorks, Onshape and USD store for the transform of an instance (pivots, scale, mirroring, order), and what that suggests for the placement record
- [corner-patches.md](corner-patches.md) — Research for OQ-2 of design/blends.md: which surface closes a fillet corner; recommends an N-sided corner-interpolant transfinite patch; kernels, patents, errors found in blends.md §5
- [chamfer-corners.md](chamfer-corners.md) — How Blender, OpenCASCADE, Fusion, T-FLEX and COMSOL join chamfers where convex and concave edges meet, with results on our own test corners
- [surface-intersection.md](surface-intersection.md) — Research, not scheduled: certified surface–surface intersection and a proposed curve kind; OI-SSI-1 to -5
- [point-set-relaxation.md](point-set-relaxation.md) — Survey, not scheduled: dart throwing and particle relaxation for blue or green noise on surfaces; OI-PS-1 to -5
- [uv-xl-factorization.md](uv-xl-factorization.md) — Factorizing very large UV charts (W9b step 1): measurements and the supernodal LDLᵀ design, since built

### B-rep topology (`brep-topology/`)

- [README.md](brep-topology/README.md) — B-rep topology data structures — research
- [01-survey-classical.md](brep-topology/01-survey-classical.md) — 01 — Survey: classical B-rep topology structures (literature)
- [02-survey-systems.md](brep-topology/02-survey-systems.md) — 02 — Survey: topology in industrial kernels and open libraries
- [03-faces-with-holes.md](brep-topology/03-faces-with-holes.md) — 03 — Faces with holes (inner loops)
- [04-surface-vs-volumetric.md](brep-topology/04-surface-vs-volumetric.md) — 04 — Is a 2-manifold enough? Surfaces vs. volumetric cell complexes
- [05-invariants-operators-validity.md](brep-topology/05-invariants-operators-validity.md) — 05 — Topological invariants, Euler operators, validity, robust editing
- [06-memory-layout-performance.md](brep-topology/06-memory-layout-performance.md) — 06 — Memory layout, performance, parallelism, persistence, and naming
- [07-geometry-embedding.md](brep-topology/07-geometry-embedding.md) — 07 — Embedding geometry in topology
- [08-critique-and-recommendation.md](brep-topology/08-critique-and-recommendation.md) — 08 — Critique of existing designs, and the recommended UberTopo topology

### CAD kernels, representations & robustness (`cad-kernels/`)

- [README.md](cad-kernels/README.md) — CAD kernels, geometric representations and numerical robustness
- [booleans-and-operations.md](cad-kernels/booleans-and-operations.md) — Modelling operations: Booleans, offsets, fillets, sweeps, intersection, trimming
- [clearance-and-thickness.md](cad-kernels/clearance-and-thickness.md) — What CAD tools report for clearance, interference and wall thickness; rolling ball against ray; why thickness needs no FEM; algorithms to re-implement
- [kernel-survey.md](cad-kernels/kernel-survey.md) — Survey and critique of geometry kernels
- [recommendations.md](cad-kernels/recommendations.md) — Recommendations: representation, robustness, borrow vs build
- [representations.md](cad-kernels/representations.md) — Geometric representations for multi-LOD environment modelling
- [robustness-and-exact-arithmetic.md](cad-kernels/robustness-and-exact-arithmetic.md) — Robustness: tolerances, exact arithmetic and large coordinates
- [tessellation-lod.md](cad-kernels/tessellation-lod.md) — Tessellation and multi-LOD output

### Curves & surfaces (`curves/`)

- [README.md](curves/README.md) — Curves and Surfaces for Procedural Environment Modelling — Research Index
- [clothoids-and-spirals.md](curves/clothoids-and-spirals.md) — Clothoids, Spirals and Curvature-Defined Curves
- [curve-library-design.md](curves/curve-library-design.md) — Curve Library Design for UberTopo (proposal)
- [numerical-evaluation.md](curves/numerical-evaluation.md) — Numerical Evaluation of Curvature-Defined (Transcendental) Curves
- [road-alignment-standards.md](curves/road-alignment-standards.md) — Road and Rail Alignment Geometry and Interchange Standards
- [space-curves-and-frames.md](curves/space-curves-and-frames.md) — Space Curves and Moving Frames
- [spline-approximation-and-offsets.md](curves/spline-approximation-and-offsets.md) — Polynomial Approximation of Transcendental Curves, and Offsets
- [surfaces-from-curves.md](curves/surfaces-from-curves.md) — Surfaces Built from Curves, and Curve/Surface Data in the B-rep

### Procedural modeling systems (`procedural-systems/`)

- [README.md](procedural-systems/README.md) — Procedural modeling systems: research overview
- [academic-foundations.md](procedural-systems/academic-foundations.md) — Academic foundations of procedural modeling
- [critique-and-recommendations.md](procedural-systems/critique-and-recommendations.md) — Critique of existing procedural systems and recommended architecture for UberTopo
- [determinism-and-identity.md](procedural-systems/determinism-and-identity.md) — Determinism, seeded randomness, stable identity and overrides
- [evaluation-engine-design.md](procedural-systems/evaluation-engine-design.md) — Evaluation engine design for procedural modeling
- [large-world-and-lod.md](procedural-systems/large-world-and-lod.md) — Large worlds, partitioned generation and multi-LOD semantics
- [survey-dcc-and-engine-systems.md](procedural-systems/survey-dcc-and-engine-systems.md) — Survey: general-purpose procedural systems (DCC tools and game engines)
- [survey-domain-and-game-systems.md](procedural-systems/survey-domain-and-game-systems.md) — Survey: domain-specific generators and game world generation

### Environment generation (`environment-generation/`)

- [README.md](environment-generation/README.md) — Environment generation research
- [buildings.md](environment-generation/buildings.md) — Building generation: massing, roofs, facades, openings, typologies
- [infrastructure.md](environment-generation/infrastructure.md) — Physical infrastructure
- [interiors.md](environment-generation/interiors.md) — Interiors and floor plans
- [ml-generation.md](environment-generation/ml-generation.md) — ML-based environment generation (state as of late 2026): a skeptical review
- [learned-tile-generation.md](environment-generation/learned-tile-generation.md) — Evaluation of a learned multi-pass tile generator; recommends learned semantic refinement
- [bidirectional-multiscale-generation.md](environment-generation/bidirectional-multiscale-generation.md) — Architecture proposal: multiscale diffusion over semantic fields with extensible procedural generators
- [real-world-data-sources.md](environment-generation/real-world-data-sources.md) — Real-world data ingestion and procedural fill-in
- [road-networks.md](environment-generation/road-networks.md) — Road networks, junctions, rail, and transport structures
- [sensing-properties-and-lod.md](environment-generation/sensing-properties-and-lod.md) — Cross-cutting: LOD ladders and sensing-relevant properties
- [terrain.md](environment-generation/terrain.md) — Terrain generation
- [urban-layout.md](environment-generation/urban-layout.md) — City layout, land use, blocks and parcels
- [vegetation-and-biomes.md](environment-generation/vegetation-and-biomes.md) — Vegetation and biomes
- [water.md](environment-generation/water.md) — Water: rivers, lakes, wetlands, coasts, canals, bathymetry

### Attributes, queries & large-world data (`attributes-and-queries/`)

- [README.md](attributes-and-queries/README.md) — Attributes, Geometry Queries and Large-World Data Management
- [attribute-propagation.md](attributes-and-queries/attribute-propagation.md) — Attribute Propagation Through Topology Edits
- [attribute-systems-survey.md](attributes-and-queries/attribute-systems-survey.md) — Attribute Systems: A Survey of Existing Designs
- [embedded-geometry-attributes.md](attributes-and-queries/embedded-geometry-attributes.md) — Embedding Curves and Surfaces as Attribute Data
- [large-world-coordinates-and-tiling.md](attributes-and-queries/large-world-coordinates-and-tiling.md) — Large-World Coordinates, Precision, Tiling and Streaming
- [lod-and-simplification.md](attributes-and-queries/lod-and-simplification.md) — Level of Detail, HLOD and Semantics-Preserving Simplification
- [query-types-and-api.md](attributes-and-queries/query-types-and-api.md) — Geometry Query Types and a Unified Query API
- [recommendations.md](attributes-and-queries/recommendations.md) — Recommendations: Attribute System and Query Architecture for UberTopo
- [spatial-acceleration-structures.md](attributes-and-queries/spatial-acceleration-structures.md) — Spatial Acceleration Structures

### Simulation requirements (drone defense) (`simulation-requirements/`)

- [README.md](simulation-requirements/README.md) — Simulation Requirements Research
- [acoustic-drone-localization.md](simulation-requirements/acoustic-drone-localization.md) — Acoustic Drone Detection and Localization: Simulation Chain Requirements
- [eo-ir-camera-simulation.md](simulation-requirements/eo-ir-camera-simulation.md) — EO/IR Camera Simulation: What the Environment Model Must Supply
- [outdoor-acoustics.md](simulation-requirements/outdoor-acoustics.md) — Outdoor and Urban Acoustic Propagation: What the Simulations Need
- [requirements-matrix.md](simulation-requirements/requirements-matrix.md) — Derived Requirements Matrix
- [rf-propagation.md](simulation-requirements/rf-propagation.md) — RF Sensing and Propagation: Radar, RF Detection, GNSS
- [simulators-and-engines.md](simulation-requirements/simulators-and-engines.md) — Simulators, Engines and Interchange Formats
- [validation-and-variation.md](simulation-requirements/validation-and-variation.md) — Validation, Uncertainty Quantification and Scenario Variation
- [vulnerability-surveys.md](simulation-requirements/vulnerability-surveys.md) — Site Vulnerability Surveys and Drone-Swarm Simulation

### Physical simulation of assemblies (`physical-simulation/`)

- [README.md](physical-simulation/README.md) — Physical simulation of CAD assemblies, including printed parts
- [assembly-fem.md](physical-simulation/assembly-fem.md) — Finite element analysis of CAD assemblies
- [calibration.md](physical-simulation/calibration.md) — Calibrating simulations of CAD assemblies with printed parts
- [drones.md](physical-simulation/drones.md) — Structural and physical simulation of drones
- [fdm-parts.md](physical-simulation/fdm-parts.md) — Predicting how FDM parts behave, from the slicer's toolpath
- [material-point-method.md](physical-simulation/material-point-method.md) — Is the material point method good enough for physical answers?
- [mpm-experiment.md](physical-simulation/mpm-experiment.md) — Testing a small MPM program against flows with known answers
- [rocket-engines.md](physical-simulation/rocket-engines.md) — Commercial liquid rocket engines: what simulation does, and what we could support
- [solvers-and-integration.md](physical-simulation/solvers-and-integration.md) — Solvers, and how simulation could fit into UberTopo
- [implicit-scene-objects.md](implicit-scene-objects.md) — Implicit models in a document: how analysis, the scene object, undo and the search tree should work, with measurements
