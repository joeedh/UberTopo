/* The .blend mesh reader (tests/support/blend_mesh.h, OI-UV-1) on the owner's
 * converted corpus. The meshes are private and stay outside the repository:
 * the test reads them from UBERTOPO_BLEND_DIR (a directory written by
 * tools/uv/blend_convert.mjs) and is skipped (exit code 77) when it is unset.
 *
 * For every manifest entry: the reader's counts (points, edges, faces,
 * corners, materials, seams, loose seams, and per layout its name, pins and
 * non-finite UVs) equal the manifest's, which blend_convert.mjs took from
 * blendex's own output; the mesh is consistent (corners, loops, layouts the
 * size of the corners). Then the 46-face Nami mesh builds in double and in
 * float, and every face the reader and the builder didn't drop is a live
 * face of the complex. Nami's faces with two consecutive corners at one
 * position reach the builder, which drops them as DegenerateLoop. */

#include <cstdio>
#include <cstring>
#include <string_view>

#include "support/blend_mesh.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test;
namespace util = litestl::util;

namespace {

constexpr int kSkip = 77;

std::string_view sv(const util::string &s)
{
  return std::string_view(s);
}

void check_entry(const util::string &dir, const blend::ManifestEntry &e, UvTestMesh &mesh, blend::ReadReport &rr)
{
  const util::string jp = blend::join_path(sv(dir), sv(e.json));
  const util::string bp = blend::join_path(sv(dir), sv(e.buffer));
  const bool ok = blend::read_mesh(jp.c_str(), bp.c_str(), sv(e.mesh), mesh, rr);
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "%s: %s\n", e.id.c_str(), rr.error.c_str());
    return;
  }
  UT_CHECK(rr.points == e.points);
  UT_CHECK(rr.edges == e.edges);
  UT_CHECK(rr.faces == e.faces);
  UT_CHECK(rr.corners == e.corners);
  UT_CHECK(rr.materials == e.materials);
  UT_CHECK(rr.seams == e.seams);
  UT_CHECK(rr.seams_loose == e.seams_loose);
  UT_CHECK(rr.layouts.size() == e.layouts.size());
  for (int i = 0; i < rr.layouts.size() && i < e.layouts.size(); i++) {
    UT_CHECK(sv(rr.layouts[i].name) == sv(e.layouts[i].name));
    UT_CHECK(rr.layouts[i].pins == e.layouts[i].pins);
    UT_CHECK(rr.layouts[i].nonfinite == e.layouts[i].nonfinite);
  }
  /* the mesh: what was kept, consistently */
  const uint32_t dropped = rr.short_faces + rr.repeated_faces + rr.nonfinite_faces;
  UT_CHECK(uint32_t(mesh.polygons.size()) + dropped == rr.faces);
  UT_CHECK(uint32_t(rr.face_of_polygon.size()) == uint32_t(mesh.polygons.size()));
  UT_CHECK(uint32_t(rr.point_of_position.size()) == uint32_t(mesh.positions.size()));
  UT_CHECK(uint32_t(mesh.positions.size()) + rr.unused_points == rr.points);
  UT_CHECK(mesh.loop_count() == uint32_t(mesh.polygons.size())); /* one loop per face */
  UT_CHECK(mesh.corner_count() <= rr.corners);
  UT_CHECK(mesh.layouts.size() == rr.layouts.size());
  for (const UvTestLayout &l : mesh.layouts) {
    UT_CHECK(l.uv.size() == 0 || uint32_t(l.uv.size()) == mesh.corner_count());
    UT_CHECK(l.pin.size() == 0 || uint32_t(l.pin.size()) == mesh.corner_count());
    for (const auto &s : l.seams) {
      UT_CHECK(s[0] < uint32_t(mesh.positions.size()) && s[1] < uint32_t(mesh.positions.size()));
    }
  }
  for (uint32_t c = 0; c < mesh.corner_count(); c++) {
    UT_CHECK(mesh.corner_vert[int(c)] < uint32_t(mesh.positions.size()));
  }
  printf("%-22s %6u faces (%u dropped by the reader), %6u corners, %u layouts\n", e.id.c_str(), rr.faces, dropped,
         rr.corners, uint32_t(rr.layouts.size()));
}

template <geom::CoordType C> void build_nami(const UvTestMesh &read, const blend::ReadReport &rr)
{
  UvTestMesh mesh = read;
  topo::Complex<C> k;
  UvBuildReport br;
  util::Vector<blend::DroppedFace> dropped;
  util::Vector<uint32_t> kept_of;
  const bool ok = blend::build_blend_complex<C>(mesh, k, br, dropped, kept_of);
  UT_CHECK(ok);
  if (!ok) {
    return;
  }
  uint32_t live = 0;
  k.faces.for_each_live([&](uint32_t) { live++; });
  UT_CHECK(live == uint32_t(mesh.polygons.size()));
  UT_CHECK(live + uint32_t(dropped.size()) == uint32_t(read.polygons.size()));
  UT_CHECK(uint32_t(kept_of.size()) == live);
  /* every layout was written: each layout's coord column exists */
  for (const UvTestLayout &l : mesh.layouts) {
    UT_CHECK(uv::find<"coord">(k, sv(l.name)) != nullptr);
  }
  /* every drop names a face, with a code that keys one */
  uint32_t degenerate = 0, notproj = 0;
  for (const blend::DroppedFace &d : dropped) {
    UT_CHECK(topo::build_code_keys_face(d.code) && d.polygon < uint32_t(read.polygons.size()));
    degenerate += d.code == topo::BuildCode::DegenerateLoop;
    notproj += d.code == topo::BuildCode::NotProjectable;
  }
  /* Nami has faces with two consecutive corners at one position: the reader
   * keeps them and the builder reports them as DegenerateLoop */
  UT_CHECK(degenerate > 0);
  printf("nami (%s): %u faces built, %u dropped by the builder (%u DegenerateLoop, %u NotProjectable), %u by the "
         "reader\n",
         sizeof(C) == 8 ? "double" : "float", live, uint32_t(dropped.size()), degenerate, notproj,
         rr.faces - uint32_t(read.polygons.size()));
}

} // namespace

int main()
{
  const char *env = blend::blend_dir_from_env();
  if (!env[0]) {
    printf("SKIP: UBERTOPO_BLEND_DIR is not set (the converted .blend meshes are local only)\n");
    return kSkip;
  }
  const util::string dir = blend::detail::to_string(env);
  util::Vector<blend::ManifestEntry> entries;
  util::string err;
  if (!blend::read_manifest(sv(dir), entries, err)) {
    fprintf(stderr, "can't read the manifest in %s: %s\n", dir.c_str(), err.c_str());
    return 1;
  }
  UT_CHECK(entries.size() > 0);
  bool nami = false;
  for (const blend::ManifestEntry &e : entries) {
    UvTestMesh mesh;
    blend::ReadReport rr;
    check_entry(dir, e, mesh, rr);
    if (sv(e.id) == "nami-plane" && rr.ok()) {
      nami = true;
      UT_CHECK(rr.faces == 46);
      build_nami<double>(mesh, rr);
      build_nami<float>(mesh, rr);
    }
  }
  UT_CHECK(nami);
  return ut_test_end();
}
