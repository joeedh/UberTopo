# Requests from host projects

What forgedcc and coredcc have asked UberTopo for and nothing has built yet. Each entry
says where the request came from and whether the owner has accepted it. When a plan takes
an entry up, the entry points to the plan. When the work is built, the entry is removed.

## Clearance, overlap and wall thickness between solids (proposal; not accepted)

- **From:** forgedcc-1, the cut view plan (forgedcc branch `cut-view-1`,
  `docs/plans/2026-12-19-cut-view.md`, "For ubertopo"). A suggestion from forgedcc, not yet a
  request the owner has made of UberTopo.
- **What:** queries for
  - the clearance between two solids (their minimum distance);
  - their overlap (whether they intersect, and by how much);
  - the wall thickness of a solid.
- **Why:** a CAD agent asks these. A picture can suggest a gap, and only the kernel can
  say how big it is.
- **What UberTopo has:**
  - The exact Booleans (DEC-022) could probably give the shared volume, so overlap is
    the closest to existing code.
  - Clearance and wall thickness would be new. No query for them exists.
- **Already wanted here:** the research docs list clearance from a drone's path to the
  scene as a query type (`research/attributes-and-queries/query-types-and-api.md`;
  `research/cad-kernels/booleans-and-operations.md`, clearance envelopes).
- **Plan:** the owner approved planning all three on 2026-12-22:
  [2026-12-22-clearance-overlap-thickness.md](../plans/2026-12-22-clearance-overlap-thickness.md)
  (v4 after three pressure tests, not approved). Clearance and thickness first; overlap after its own review. Thickness is the largest inscribed ball, which needs no FEM.
- **Recommendation (not decided):** a small plan of its own, overlap and clearance first.
  Wall thickness needs a definition before it can be built (for example along a ray, or
  the largest sphere that fits).
