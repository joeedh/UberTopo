/* ops/mesh_arrays: a complex from flat arrays, the run part of
 * `ubertopo.complex.make` (forgedcc's docs/plans/2026-12-22-script-geometry.md,
 * stage 3). No coredcc. */

#include "ubertopo/ops/mesh_arrays.h"
#include "ubertopo/topo/io.h"

#include "ut_test.h"

#include <array>
#include <cmath>
#include <limits>

using namespace ubertopo;
namespace util = litestl::util;
using ops::ArraysCode;
using ops::MeshArrays;
using ident::PersistentId;

namespace {

std::span<const PersistentId> sp(const util::Vector<PersistentId> &v)
{
  return {v.data(), v.size()};
}

/* Corner i at bits x | y << 1 | z << 2, each face counter-clockwise from outside, as forgedcc's addBox. */
constexpr std::array<std::array<uint32_t, 4>, 6> kBoxFaces = {{
    {0, 2, 3, 1},
    {4, 5, 7, 6},
    {0, 1, 5, 4},
    {2, 6, 7, 3},
    {0, 4, 6, 2},
    {1, 3, 7, 5},
}};

MeshArrays box_arrays(double size)
{
  MeshArrays a;
  for (int i = 0; i < 8; i++) {
    a.positions.append((i & 1) * size);
    a.positions.append(((i >> 1) & 1) * size);
    a.positions.append(((i >> 2) & 1) * size);
  }
  for (const auto &f : kBoxFaces) {
    for (uint32_t v : f) {
      a.loops.append(v);
    }
    a.loop_sizes.append(4);
  }
  return a;
}

/* The ids forgedcc's addBox derives, and the complex its Builder code makes from them. */
struct SpikeBox {
  util::Vector<PersistentId> vert_ids, face_ids;
  topo::Complex<double> k;
};

SpikeBox spike_box(double size)
{
  SpikeBox s;
  const PersistentId root = ident::derive(ident::tag::GeneratorEmit, std::string_view("forgedcc.box"),
                                          std::string_view("box"));
  topo::Builder<double> b;
  std::array<uint32_t, 8> v{};
  for (int i = 0; i < 8; i++) {
    const int cx = i & 1, cy = (i >> 1) & 1, cz = (i >> 2) & 1;
    s.vert_ids.append(ident::derive_generator(root, "v", cx, cy, cz));
    v[i] = b.vertex(s.vert_ids[i], {cx * size, cy * size, cz * size});
  }
  for (int f = 0; f < 6; f++) {
    const std::array<uint32_t, 4> keys = {v[kBoxFaces[f][0]], v[kBoxFaces[f][1]], v[kBoxFaces[f][2]],
                                          v[kBoxFaces[f][3]]};
    const uint32_t sizes[] = {4};
    s.face_ids.append(ident::derive_generator(root, "f", f));
    b.face(s.face_ids[f], keys, sizes);
  }
  topo::BuildReport r;
  UT_CHECK(b.build(s.k, r) && r.ok());
  return s;
}

struct Ids {
  util::Vector<PersistentId> verts, faces;
};

Ids derived(const MeshArrays &a, std::string_view seed)
{
  Ids ids;
  const PersistentId root = ident::derive(ident::tag::GeneratorEmit, std::string_view("ubertopo.complex.make"), seed);
  ops::derive_ids(root, "v", a.vertex_count(), ids.verts);
  ops::derive_ids(root, "f", a.face_count(), ids.faces);
  return ids;
}

bool build(const MeshArrays &a, const Ids &ids, topo::Complex<double> &k, topo::BuildReport &r,
           topo::BuildPolicy policy = {})
{
  UT_CHECK(ops::check_arrays(a, sp(ids.verts), sp(ids.faces)).ok());
  return ops::build_from_arrays<double>(a, sp(ids.verts), sp(ids.faces), policy, k, r);
}

void test_box()
{
  const MeshArrays a = box_arrays(2);
  UT_CHECK(a.vertex_count() == 8 && a.face_count() == 6);
  const Ids ids = derived(a, "box");
  topo::Complex<double> k;
  topo::BuildReport r;
  UT_CHECK(build(a, ids, k, r) && r.ok() && r.warnings == 0);
  UT_CHECK(k.verts.live_count() == 8 && k.edges.live_count() == 12 && k.faces.live_count() == 6 &&
           k.loops.live_count() == 6 && k.coedges.live_count() == 24);
  /* every input id is in the complex, at its position */
  const auto &vid = k.verts.template get<".id">();
  const auto &pos = k.verts.template get<"pos">();
  for (uint32_t i = 0; i < 8; i++) {
    bool found = false;
    for (uint32_t r2 = 0; r2 < k.verts.capacity(); r2++) {
      if (vid[r2] == ids.verts[int(i)]) {
        found = pos[r2][0] == a.positions[int(3 * i)] && pos[r2][1] == a.positions[int(3 * i + 1)] &&
                pos[r2][2] == a.positions[int(3 * i + 2)];
      }
    }
    UT_CHECK(found);
  }
  /* the same seed gives the same ids, another seed others */
  const Ids again = derived(a, "box"), other = derived(a, "other");
  UT_CHECK(again.verts[3] == ids.verts[3] && other.verts[3] != ids.verts[3] && ids.verts[3] != ids.verts[4]);
}

void test_spike_ids()
{
  const SpikeBox s = spike_box(2);
  const MeshArrays a = box_arrays(2);
  Ids ids;
  for (const PersistentId &id : s.vert_ids) {
    ids.verts.append(id);
  }
  for (const PersistentId &id : s.face_ids) {
    ids.faces.append(id);
  }
  topo::Complex<double> k;
  topo::BuildReport r;
  UT_CHECK(build(a, ids, k, r) && r.ok());
  UT_CHECK(topo::content_hash(k) == topo::content_hash(s.k));
}

void test_hole()
{
  /* a 10 x 10 sheet, counter-clockwise from +z, with a clockwise 4 x 4 hole */
  MeshArrays a;
  const double xy[8][2] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}, {3, 3}, {3, 7}, {7, 7}, {7, 3}};
  for (const auto &p : xy) {
    a.positions.append(p[0]);
    a.positions.append(p[1]);
    a.positions.append(0);
  }
  for (uint32_t v = 0; v < 8; v++) {
    a.loops.append(v);
  }
  a.loop_sizes.append(4);
  a.loop_sizes.append(4);
  a.face_loops.append(2);
  UT_CHECK(a.face_count() == 1);
  topo::Complex<double> k;
  topo::BuildReport r;
  UT_CHECK(build(a, derived(a, "sheet"), k, r) && r.ok());
  UT_CHECK(k.faces.live_count() == 1 && k.loops.live_count() == 2 && k.edges.live_count() == 8);

  /* the hole wound like its outer loop: the Builder's HoleOrientation, naming face 0 */
  MeshArrays bad = a;
  bad.loops[5] = 7;
  bad.loops[7] = 5;
  topo::Complex<double> k2;
  topo::BuildReport r2;
  UT_CHECK(!build(bad, derived(bad, "sheet"), k2, r2));
  UT_CHECK(r2.count(topo::BuildCode::HoleOrientation) == 1 && r2.issues[0].key == 0);
  UT_CHECK(k2.faces.capacity() == 0);
}

void test_weld()
{
  /* two triangles over the square (0,0)-(1,1), each with its own corners on the diagonal */
  MeshArrays a;
  const double xy[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
  for (const auto &p : xy) {
    a.positions.append(p[0]);
    a.positions.append(p[1]);
    a.positions.append(0);
  }
  for (uint32_t v = 0; v < 6; v++) {
    a.loops.append(v);
  }
  a.loop_sizes.append(3);
  a.loop_sizes.append(3);
  const Ids ids = derived(a, "weld");

  topo::Complex<double> apart;
  topo::BuildReport r;
  UT_CHECK(build(a, ids, apart, r) && r.ok());
  UT_CHECK(apart.verts.live_count() == 6 && apart.edges.live_count() == 6);
  util::Vector<PersistentId> kept;
  ops::welded_ids(a, sp(ids.verts), false, kept);
  UT_CHECK(kept.size() == 6 && kept[3] == ids.verts[3]);

  topo::BuildPolicy weld;
  weld.weld_equal_positions = true;
  topo::Complex<double> joined;
  topo::BuildReport r2;
  UT_CHECK(build(a, ids, joined, r2, weld) && r2.ok());
  UT_CHECK(joined.verts.live_count() == 4 && joined.edges.live_count() == 5);
  ops::welded_ids(a, sp(ids.verts), true, kept);
  UT_CHECK(kept[0] == kept[3] && kept[2] == kept[4] && kept[0] == std::min(ids.verts[0], ids.verts[3]));
  UT_CHECK(kept[1] == ids.verts[1] && kept[5] == ids.verts[5]);
  /* every welded id is a vertex of the complex */
  const auto &vid = joined.verts.template get<".id">();
  for (const PersistentId &id : kept) {
    bool found = false;
    for (uint32_t row = 0; row < joined.verts.capacity(); row++) {
      found = found || vid[row] == id;
    }
    UT_CHECK(found);
  }
}

void expect(const MeshArrays &a, const Ids &ids, ArraysCode code, uint64_t index = 0)
{
  const ops::ArraysIssue i = ops::check_arrays(a, sp(ids.verts), sp(ids.faces));
  UT_CHECK(i.code == code);
  UT_CHECK(i.index == index);
  if (i.code != code) {
    fprintf(stderr, "  expected %s, got %s\n", ops::arrays_code_name(code), ops::arrays_code_name(i.code));
  }
}

void test_refusals()
{
  const MeshArrays box = box_arrays(1);
  const Ids ids = derived(box, "r");
  const Ids none;
  expect(box, ids, ArraysCode::Ok);
  expect(MeshArrays{}, none, ArraysCode::NoVertices);
  {
    MeshArrays a = box;
    a.positions.append(1);
    expect(a, none, ArraysCode::PositionCount);
  }
  {
    MeshArrays a = box;
    a.loops.clear();
    a.loop_sizes.clear();
    expect(a, none, ArraysCode::NoFaces);
  }
  {
    MeshArrays a = box;
    a.positions[13] = std::numeric_limits<double>::quiet_NaN();
    expect(a, none, ArraysCode::NonFinite, 4);
    a.positions[13] = std::numeric_limits<double>::infinity();
    expect(a, none, ArraysCode::NonFinite, 4);
    a.positions[13] = 1e61;
    expect(a, none, ArraysCode::TooLarge, 4);
  }
  {
    MeshArrays a = box;
    a.loop_sizes[2] = 3;
    const ops::ArraysIssue i = ops::check_arrays(a, {}, {});
    UT_CHECK(i.code == ArraysCode::LoopSizes && i.count == 23 && i.expected == 24);
  }
  {
    MeshArrays a = box;
    a.face_loops.append(2);
    a.face_loops.append(2);
    expect(a, none, ArraysCode::FaceLoops);
  }
  {
    MeshArrays a = box;
    a.loops[9] = 8;
    const ops::ArraysIssue i = ops::check_arrays(a, {}, {});
    UT_CHECK(i.code == ArraysCode::IndexOutOfRange && i.index == 9 && i.count == 8 && i.expected == 8);
  }
  {
    Ids short_ids = derived(box, "r");
    short_ids.verts.pop_back();
    const ops::ArraysIssue i = ops::check_arrays(box, sp(short_ids.verts), sp(short_ids.faces));
    UT_CHECK(i.code == ArraysCode::VertIdCount && i.count == 7 && i.expected == 8);
    short_ids = derived(box, "r");
    short_ids.faces.append(ident::kNoId);
    expect(box, short_ids, ArraysCode::FaceIdCount);
  }
  {
    Ids zero = derived(box, "r");
    zero.verts[5] = ident::kNoId;
    expect(box, zero, ArraysCode::ZeroVertId, 5);
    zero = derived(box, "r");
    zero.faces[2] = ident::kNoId;
    expect(box, zero, ArraysCode::ZeroFaceId, 2);
  }
  {
    /* corner 7 off the +z plane: face 1 bends (the +x and +y faces keep x = 1 and y = 1). The Builder refuses it,
     * naming face 1, unless the complex may project faces */
    MeshArrays a = box;
    a.positions[3 * 7 + 2] = 1.25;
    topo::Complex<double> k;
    topo::BuildReport r;
    UT_CHECK(!build(a, derived(a, "np"), k, r) && r.errors == 1 && r.issues[0].key == 1);
    UT_CHECK(r.count(topo::BuildCode::NotProjectable) + r.count(topo::BuildCode::NonPlanarFace) == 1);
    topo::BuildPolicy projectable;
    projectable.allow_projectable_faces = true;
    topo::Complex<double> k2;
    topo::BuildReport r2;
    UT_CHECK(build(a, derived(a, "np"), k2, r2, projectable) && r2.ok() && r2.projected_faces == 1);
  }
}

} // namespace

int main()
{
  test_box();
  test_spike_ids();
  test_hole();
  test_weld();
  test_refusals();
  return ut_test_end();
}
