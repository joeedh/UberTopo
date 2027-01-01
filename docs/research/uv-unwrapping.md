# UV unwrapping: methods, metrics, charting and packing

Research note for [plan 2026-12-02-uv-generation](../plans/2026-12-02-uv-generation.md).
Written 2026-12-02. The methods sections are from the literature. The UDIM and lightmap
sections cite vendor documentation.

## 1. The pipeline

Production UV generation has three stages, and each has its own standard methods:

1. **Charting:** cut the surface into charts, each a topological disk.
2. **Parameterization:** flatten each chart into the plane.
3. **Packing:** place the charts in one or more atlases.

## 2. Parameterization methods

| Method | Energy / idea | Solve | Notes |
|---|---|---|---|
| Tutte / Floater mean-value (Tutte 1963; Floater 2003) | Each vertex is a convex combination of its neighbours, with the boundary fixed to a convex polygon | One sparse linear solve | Bijective when the weights are positive. Mean-value weights always are; cotangent weights are not. High distortion. The usual initializer and the guaranteed floor. |
| LSCM (Lévy et al. 2002) | Least-squares Cauchy–Riemann residual per triangle (conformal) | One sparse linear solve with ≥ 2 pinned vertices | The baseline in Blender ("Conformal"), 3ds Max and Houdini. Can flip triangles and blow up the boundary on nearly closed charts. |
| ABF / ABF++ (Sheffer & de Sturler 2001; Sheffer, Lévy, Mogilnitsky, Bogomyakov 2005) | Relative angle error Σ(α − β)²/β², under triangle-sum, vertex-sum (2π) and wheel (sine-law) constraints | Newton on the KKT system. ABF++ eliminates the diagonal blocks, so each Newton step solves a system the size of the interior vertex count. Angles are then turned into UVs by an LSCM-like least-squares solve. | Blender's default "Angle Based". Angle distortion is lower than LSCM's. Pins enter only in the reconstruction step. |
| ARAP (Liu, Zhang, Xu, Gotsman, Gortler 2008) | Σ ‖J − R‖² per triangle with the best rotation R (isometric) | Local/global alternation: an SVD rotation fit per triangle, then one solve with a constant Laplacian, factored once | Needs an initializer (LSCM or Tutte). Can flip triangles and overlap its own boundary. |
| Symmetric Dirichlet / SLIM (Smith & Schaefer 2015; Rabinovich, Poranne, Panozzo, Sorkine-Hornung 2017) | σ₁² + σ₂² + σ₁⁻² + σ₂⁻², which goes to infinity as a triangle degenerates | SLIM: reweighted proxy solves. Or Newton with projected Hessians. Either way with a line search that never lets a triangle flip. | Locally injective by construction when started from a flip-free map (Tutte). Blender's "Minimum Stretch" (4.3+). |
| BFF (Sawhney & Crane 2017) | Conformal, with the boundary scale or curvature prescribed | Linear solves (Cherrier problem) | Fast. Useful for packing-friendly boundaries. |
| Joint cut and distortion: OptCuts (Li, Kaufman, Kim, Sorkine-Hornung 2018), AutoCuts (Poranne et al. 2017) | Distortion plus seam length | Nonlinear | Mostly research. |

Common building blocks:

- **Flip-free line search** (Smith & Schaefer 2015): det J along a step x + t·dx is
  quadratic in t, per triangle. Capping t below the smallest positive root keeps a
  flip-free map flip-free.
- **Positive-definite Hessians of 2-D distortion energies:** take the eigensystem of each
  2×2 Jacobian and clamp the negative eigenvalues (Smith, de Goes, Kim 2019, *Analytic
  eigensystems for isotropic distortion energies*).
- **Intrinsic Delaunay triangulations** (Bobenko & Springborn 2007; Sharp, Soliman, Crane
  2019): flipping edges until the triangulation is Delaunay makes every cotangent weight
  non-negative, without moving any vertex.

## 3. Quality metrics

All the metrics below come from the per-triangle Jacobian J (from the triangle's 3-D frame
to UV) and its singular values σ₁ ≥ σ₂:

- **Conformal (angle):** σ₁/σ₂. MIPS energy (Hormann & Greiner 2000): σ₁/σ₂ + σ₂/σ₁.
- **Area:** σ₁σ₂, usually as a log.
- **Stretch** (Sander, Snyder, Gortler, Hoppe 2001): defined on the inverse map, from
  texture to surface, whose singular values are 1/σ₂ ≥ 1/σ₁. So
  L² = √((σ₁⁻² + σ₂⁻²)/2) and L∞ = 1/σ₂. The mesh's L² is the square root of the mean of
  L²², weighted by 3-D area. Sander normalizes for total area so that 1 is the minimum.
  These are the texture-mapping metrics.
- **Isometric:** the ARAP energy (σ₁ − 1)² + (σ₂ − 1)², and symmetric Dirichlet.
- **Validity:** sign of det J (flips), boundary self-intersection, and overlap between
  charts. A map that is locally injective and whose chart boundary doesn't cross itself is
  globally injective on a disk.

## 4. Charting

- **Marked seams:** charts are the connected components after cutting the seam edges.
  Charts that aren't disks need extra cuts: a cut graph via tree–cotree for handles,
  and one cut for a closed chart.
- **Automatic charting:**
  - Region growing on normal deviation with proxy normals, as in D-charts (Julius, Kraevoy,
    Sheffer 2005) and Thekla/xatlas.
  - Spectral isocharts (Zhou, Snyder, Guo, Shum 2004): Microsoft UVAtlas.
  - Clustering by normal angle into planar projections: Blender's Smart UV Project, Ministry
    of Flat.
  - Engine use: UE5's AutoUV offers PatchBuilder, UVAtlas and xatlas.
- **Feedback:** split charts whose distortion stays above a bound after flattening
  (isocharts, xatlas).

## 5. Packing and multiple atlases

- **Shape packing:** charts are rasterized at a working resolution, dilated by the padding,
  and placed by scanning for free positions, trying several rotations. xatlas and Unity's
  default packer both use shape packing. Unity's documentation says xatlas "packs UV charts
  according to their shape and orientation rather than their bounding boxes". Bounding-box
  skyline packing is the fast fallback.
- **Texel density:** one scale for all charts, so a texel covers the same 3-D area
  everywhere, optionally weighted per chart.

### UDIM (texture work)

- **Tile number:** 1001 + u + 10·v, for zero-based integer tile indices (u, v) with
  0 ≤ u < 10. UVs keep their integer part, so tile (2, 5) is UDIM 1053 and covers
  u ∈ [2, 3), v ∈ [5, 6). Mari hard-wires the ten-column limit.
- **File names:** a `<UDIM>` token (`name.<UDIM>.exr` → `name.1053.exr`) in Mari, USD
  (`UsdUVTexture`, `UsdShadeUdimUtils`), Houdini and Blender.
- **Mudbox-style `_u#_v#` names** are 1-based (UDIM 1001 = `u1_v1`). Blender's
  `<UVTILE>` token follows that convention.
- **Several texture sets** (several UDIM sequences per asset) are normally split by
  material or face set. USDZ and some real-time pipelines don't support UDIM tiles; the
  workaround is to split by material (GeomSubset).

### Lightmaps

- **A separate UV channel**, e.g. Unity's `Mesh.uv2`. Charts have no overlap and must be
  at least about two texels apart to avoid bleeding.
- **Padding depends on the target lightmap resolution and the object's scale.** Unity
  computes the pack margin from both. Its realtime path also snaps chart boundaries to
  texel centres and adds a half-texel border.
- **Several lightmap pages:** each renderer gets a lightmap index plus a scale and offset
  into that page. Baked UVs are per mesh, shared by its instances; realtime UVs are per
  renderer.

## 6. Sources

- Foundry Mari, *Using UDIM values*:
  <https://learn.foundry.com/mari/Content/user_guide/working_with_patches/using_udim_values.html>
- Foundry Katana, *Using multi-tile textures*:
  <https://learn.foundry.com/katana/Content/ug/checking_uvs/multi_tile_textures.html>
- Blender manual, *UDIMs*:
  <https://docs.blender.org/manual/en/dev/modeling/meshes/uv/workflows/udims.html>
- OpenUSD `UsdShadeUdimUtils`: <https://openusd.org/24.08/api/class_usd_shade_udim_utils.html>
- Houdini, *UDIM in Solaris*: <https://sidefx.com/docs/houdini/solaris/udim.html>
- NVIDIA SimReady, *USDZ UDIM limitation*:
  <https://nvidia.github.io/simready-foundation/2026.08.0/capabilities/core/atomic_asset/requirements/ov-usdz-udim-limitation.html>
- Unity, *Lightmap UVs* and *Packing lightmaps*:
  <https://docs.unity3d.com/6000.2/Documentation/Manual/LightingGiUvs.html>,
  <https://docs.unity3d.com/6000.7/Documentation/Manual/packing-lightmaps.html>
- The papers cited inline in §2–§4.
