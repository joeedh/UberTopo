# Requests from host projects

What forgedcc and coredcc have asked UberTopo for and nothing has built yet. Each entry
says where the request came from and whether the owner has accepted it. When a plan takes
an entry up, the entry points to the plan. When the work is built, the entry is removed.

## Face numbers in the render mesh (accepted; for B3)

- **Taken up by** [the plan for B3's first half](../plans/2026-12-20-b3-render-geometry.md) (2026-12-20, not built).

- **From:** forgedcc-1, the renderer plan (forgedcc
  `docs/plans/2026-12-17-renderer-pipeline.md`, "For ubertopo", Proposal 2; PR
  joeedh/forgedcc#13). The owner took the proposal on 2026-12-17 and asked on 2026-12-18
  for it to be recorded here as a requirement for B3.
- **What:** when B3's render tessellation is built, every vertex carries the number of the
  face it belongs to, and there is a way from that number to the face's `PersistentId`.
  forgedcc uses it for a face id output (which face is under a pixel) and for outlines.
- **The attribute (settled in coredcc master `c5b229e`, `scene/render_geometry.h`):**
  `GeometryRole::Face`, named `face`.
  - One float per vertex: a whole number from 0, or −1 for no face.
  - At most `kGeometryMaxFace` (2^24 − 1 = 16,777,215). `GeometryBuffers` refuses
    anything else with `InvalidArgument`.
  - coredcc does not check that a triangle's three vertices carry the same number. B3's
    source must get that right.
  - T(f) supplies the same attribute where a face has no render layer
    (`plans/2026-12-02-uv-generation.md`, "Render layer (B3, not in this plan)").
- **Fits the design:** each face's entry in the cache has its own corners, so a vertex
  belongs to exactly one face.
- **For B3's plan:**
  - A face number is valid only for the mesh it came with. An edit can renumber faces,
    so a reader that keeps one across an edit has to go through the persistent id.
    forgedcc assumes the same.
  - A complex with more than 16,777,215 faces can't be numbered within the limit. B3
    must decide what it does then (refuse, or number only some faces). Whether coredcc
    later needs an integer attribute is forge-planner's call.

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
- **Recommendation (not decided):** a small plan of its own, overlap and clearance first.
  Wall thickness needs a definition before it can be built (for example along a ray, or
  the largest sphere that fits).
