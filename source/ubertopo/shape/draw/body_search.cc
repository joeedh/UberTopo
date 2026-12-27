#include "ubertopo/shape/draw/body_search.h"

#include "ubertopo/topo/face_mesh.h"

namespace ubertopo::shape {

void BodySearch::build(const Body &body)
{
  topo::TessCache<geom::Lattice> triangles;
  triangles.build(body.k);
  topo::FaceMesh drawn;
  topo::face_mesh(triangles, drawn);
  Vector<Tree::Block> blocks;
  for (const topo::FaceMeshPart &part : drawn.parts) {
    const topo::TessFace<geom::Lattice> face = triangles.face(part.face);
    Tree::append_blocks(part.face, face.pts, face.tris, true, blocks);
  }
  tree_.build_from_blocks(body.k, {blocks.data(), blocks.size()}, 0, Tree::Layout::kDefaultBlocks);
}

} // namespace ubertopo::shape
