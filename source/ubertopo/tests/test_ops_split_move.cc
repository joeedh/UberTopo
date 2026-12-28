/* ops/triangulate (plan 2026-12-27-bent-faces, stage 2), faces that bend: the volume of twisted bars and plates by the
 * diagonals' rule, the same diagonals on both sides of plates turned in many ways, bent faces split along the folds
 * they have, and set_positions_split, which splits only what bends. No coredcc. */

#include "ubertopo/topo/face_tess.h"

#include "support/twists.h"

#include <set>

using namespace ubertopo;
using ident::PersistentId;
using namespace ops_test;
using topo::EditCode;
using topo::FaceRef;
using topo::Grp;
using topo::VertRef;

namespace {

std::vector<VertRef> every_corner(const topo::Complex<double> &k)
{
  std::vector<VertRef> out;
  k.verts.for_each_live([&](uint32_t v) { out.push_back(VertRef(v)); });
  return out;
}

/* every face split, then moved; or both in one call. The volume */
double bent_volume(const Lists &l, const Bend &to, bool one_call)
{
  Shuffled m(l, one_call ? 1 : 0);
  m.ed.options().validate = topo::ValidateMode::OnCommit;
  ops::TriangulateResult r;
  if (one_call) {
    UT_CHECK(split_and_move(m, m.ed, to, r) == EditCode::Ok);
  }
  else {
    UT_CHECK(split(m.ed, every_face(m.k), r) == EditCode::Ok);
    UT_CHECK(move_all(m, m.ed, to) == EditCode::Ok);
  }
  UT_CHECK(m.valid(m.ed) && marked(m.k) == 0);
  return volume(m.k);
}

/* The rule's own numbers. With other diagonals, a plate 0.05 thick had from 0.5 to 2 times the right volume. */
void test_volumes()
{
  const double plates[4] = {0.9024, 0.9936, 0.9996, 1.0000}, three[4] = {0.7663, 0.9560, 0.9902, 0.9976};
  for (int i = 0; i < 4; i++) {
    const int bands = 1 << (2 * i);
    const auto same = [&](const Outline &o, double height, double want) {
      for (const bool one_call : {false, true}) {
        const double got = bent_volume(bar(o, height, bands), twist(45, height), one_call) / (area(o) * height);
        if (!(std::fabs(got - want) < 1e-4)) {
          fprintf(stderr, "  %d bands: %.4f, not %.4f\n", bands, got, want);
          UT_CHECK(false);
        }
      }
    };
    same(rectangle(4, 4), 4, plates[i]);
    for (const double thick : {1.0, 0.2, 0.05}) {
      same(rectangle(4, thick), 10, plates[i]);
    }
    same(regular(3, 2.5), 4, three[i]);
  }
}

/* A turned plate's two sides: the same squares are cut the same way. */
void test_both_sides()
{
  std::mt19937 rng(7);
  uint32_t squares = 0, different = 0;
  const int n = 4;
  for (int it = 0; it < 81; it++) {
    /* half of them at common angles: 0, 15 .. 165 degrees round z, tilted by 0, 30, 45 */
    const Turn t = it % 2 ? random_turn(rng, 10) : Turn({0, 0, 1}, 15 * (it / 2 % 12));
    const Turn tilt = it % 2 ? Turn() : Turn({1, 0, 0}, it / 24 % 3 == 0 ? 0 : it / 24 % 3 == 1 ? 30 : 45);
    Lists l = tilt(t(plate(n, 4, 0.1)));
    Shuffled m(l, uint32_t(it));
    ops::TriangulateResult r;
    UT_CHECK(split(m.ed, every_face(m.k), r) == EditCode::Ok);
    std::set<std::pair<uint32_t, uint32_t>> edges;
    m.k.edges.for_each_live([&](uint32_t e) {
      const auto vs = m.k.edge_verts(topo::EdgeRef(e));
      const uint32_t a = m.number(vs[0].i), b = m.number(vs[1].i);
      edges.insert({std::min(a, b), std::max(a, b)});
    });
    const uint32_t side = (n + 1) * (n + 1);
    for (uint32_t j = 0; j < uint32_t(n); j++) {
      for (uint32_t i = 0; i < uint32_t(n); i++) {
        const uint32_t p = j * (n + 1) + i, q = p + n + 2; /* one of the two diagonals */
        squares++;
        different += edges.count({p, q}) != edges.count({side + p, side + q});
      }
    }
  }
  UT_CHECK(squares == 1296 && different == 0);
}

/* a bar with every corner moved at random: its faces are bent */
ops::MeshArrays bent_bar(std::mt19937 &rng, int it)
{
  Lists l = Turn({0, 0, 1}, 15 * (it % 7))(bar(rectangle(4, 4), 4, 1 + it % 3));
  for (V3 &p : l.points) {
    p = {p[0] + between(rng, -0.4, 0.4), p[1] + between(rng, -0.4, 0.4), p[2] + between(rng, -0.2, 0.2)};
  }
  ops::MeshArrays a;
  for (const V3 &p : l.points) {
    for (const double x : p) {
      a.positions.append(x);
    }
  }
  for (const Face &f : l.faces) {
    a.loop_sizes.append(uint32_t(f.size()));
    for (const uint32_t v : f) {
      a.loops.append(v);
    }
  }
  return a;
}

/* Boxes with every corner moved at random: they are bent, and stay as they are. */
void test_bent()
{
  std::mt19937 rng(11);
  uint32_t bent = 0;
  for (int it = 0; it < 40; it++) {
    Made m(bent_bar(rng, it), "bent", true);
    UT_CHECK(m.ok);
    topo::Editor<double> ed(m.k, &m.j);
    bent += marked(m.k);
    const double v0 = volume(m.k);
    ops::TriangulateResult r;
    const uint32_t faces = m.live(Grp::Faces);
    UT_CHECK(split(ed, every_face(m.k), r) == EditCode::Ok && r.face_ids.size() == 2 * faces);
    UT_CHECK(m.valid(ed) && marked(m.k) == 0 && std::fabs(volume(m.k) - v0) < 1e-10 * v0);
    /* and from now on, no turn changes the shape */
    const Turn t = random_turn(rng, 10);
    UT_CHECK(move_all(m, ed, t) == EditCode::Ok && std::fabs(volume(m.k) - v0) < 1e-9 * v0);
  }
  UT_CHECK(bent > 200);
}

void test_split_what_bends()
{
  /* one corner of the top raised along the sides: only the top bends */
  const Bend up = [](const V3 &p) { return p[0] == 4 && p[1] == 4 && p[2] == 4 ? V3{4, 4, 5} : p; };
  Lists cube;
  cube.box({0, 0, 0}, {4, 4, 4});
  for (uint32_t seed = 0; seed < 4; seed++) {
    Shuffled m(cube, seed);
    m.ed.options().validate = topo::ValidateMode::OnCommit;
    const PersistentId h0 = content_hash(m.k), top = m.k.face_id(m.face_on(2, 4));
    UT_CHECK(move_all(m, m.ed, up) == EditCode::NonPlanarFace && content_hash(m.k) == h0);
    ops::TriangulateResult r;
    UT_CHECK(split_and_move(m, m.ed, up, r) == EditCode::Ok && r.face_ids.size() == 2 && r.source_ids[0] == top);
    UT_CHECK(m.j.undo_count() == 1 && m.live(Grp::Faces) == 7);
    const PersistentId h1 = content_hash(m.k);
    UT_CHECK(m.ed.undo() == EditCode::Ok && content_hash(m.k) == h0);
    UT_CHECK(m.ed.redo() == EditCode::Ok && content_hash(m.k) == h1 && m.valid(m.ed));
  }
  /* a turn bends nothing, so it is the same as the plain move */
  std::mt19937 rng(3);
  for (int it = 0; it < 10; it++) {
    const Turn t = random_turn(rng, 100);
    Shuffled a(plate(3, 4, 0.2), 1), b(plate(3, 4, 0.2), 1);
    ops::TriangulateResult r;
    UT_CHECK(split_and_move(a, a.ed, t, r) == EditCode::Ok && r.face_ids.size() == 0 &&
             move_all(b, b.ed, t) == EditCode::Ok);
    UT_CHECK(content_hash(a.k) == content_hash(b.k) && a.j.undo_count() == 1);
  }
  /* twisted: the sides split, and the two ends don't */
  Shuffled m(bar(rectangle(4, 0.2), 10, 4), 2);
  ops::TriangulateResult r;
  UT_CHECK(split_and_move(m, m.ed, twist(45, 10), r) == EditCode::Ok && r.face_ids.size() == 32);
  UT_CHECK(m.live(Grp::Faces) == 34 && m.valid(m.ed));
}

/* One corner moves. Listing the others too, where they are, changes nothing: a bent face elsewhere stays whole. */
void test_leaves_the_rest()
{
  std::mt19937 rng(13);
  uint32_t left = 0, cut = 0;
  for (int it = 0; it < 20; it++) {
    const ops::MeshArrays a = bent_bar(rng, it);
    Made all(a, "bent", true), one(a, "bent", true);
    UT_CHECK(all.ok && one.ok);
    topo::Editor<double> ed_all(all.k, &all.j), ed_one(one.k, &one.j);
    const PersistentId h0 = content_hash(all.k);
    ops::TriangulateResult r_all, r_one;
    UT_CHECK(split_and_move(all, ed_all, [](const V3 &p) { return p; }, r_all) == EditCode::Ok);
    UT_CHECK(content_hash(all.k) == h0 && all.j.undo_count() == 0 && r_all.face_ids.size() == 0);

    const VertRef v = every_corner(all.k)[size_t(it) % 8];
    const auto p = all.k.pos(v);
    const V3 from = {p[0], p[1], p[2]}, to = {p[0] + 0.1, p[1] - 0.1, p[2] + 0.1};
    UT_CHECK(split_and_move(all, ed_all, [&](const V3 &q) { return q == from ? to : q; }, r_all) == EditCode::Ok);
    const VertRef vs[1] = {v};
    const topo::Editor<double>::Point ps[1] = {point(to)};
    UT_CHECK(ops::set_positions_split<double>(ed_one, vs, ps, r_one) == EditCode::Ok);
    UT_CHECK(content_hash(all.k) == content_hash(one.k) && r_all.face_ids.size() == r_one.face_ids.size());
    left += marked(all.k);
    cut += uint32_t(r_all.face_ids.size());
    UT_CHECK(ed_all.undo() == EditCode::Ok && content_hash(all.k) == h0);
  }
  UT_CHECK(left > 50 && cut > 50);
}

/* refused with nothing changed, also when the move is what fails after the split */
void test_refusals()
{
  Lists two;
  two.box({0, 0, 0}, {4, 4, 4});
  two.box({0, 0, 6}, {4, 4, 9});
  Shuffled m(two, 1);
  m.ed.options().validate = topo::ValidateMode::OnCommit;
  const PersistentId h0 = content_hash(m.k), none = ident::kNoId;
  ops::TriangulateResult r;
  const auto refused = [&](const Bend &to, EditCode want) {
    const EditCode c = split_and_move(m, m.ed, to, r);
    const bool ok = c == want && r.face_ids.size() == 0 && r.source_ids.size() == 0 && r.rows.empty() &&
                    content_hash(m.k) == h0 && m.j.undo_count() == 0;
    if (!ok) {
      fprintf(stderr, "  -> %s, not %s\n", topo::edit_code_name(c), topo::edit_code_name(want));
    }
    return ok;
  };
  /* a corner through the box above: the faces are named as they were before the split */
  UT_CHECK(
      refused([](const V3 &p) { return p[0] == 4 && p[1] == 4 && p[2] == 4 ? V3{3, 3, 7} : p; }, EditCode::Invalid));
  const auto &issues = m.ed.report().validation.issues;
  UT_CHECK(issues.size() && issues[0].code == topo::ValidateCode::FaceIntersection);
  UT_CHECK(r.issue.code == EditCode::Invalid && r.issue.id != none && bool(m.face(r.issue.id)));
  topo::EditReport rep = m.ed.report();
  rep.index = 1000, rep.kind = ident::ElemKind::Face;
  r.rows = {{1000, 3}};
  ops::name_sources(rep, r);
  UT_CHECK(rep.index == 3);
  /* two corners at one place */
  UT_CHECK(split_and_move(m, m.ed, [](const V3 &p) { return p == V3{4, 4, 4} ? V3{4, 0, 4} : p; }, r) != EditCode::Ok);
  UT_CHECK(content_hash(m.k) == h0 && m.j.undo_count() == 0 && r.face_ids.size() == 0);
  /* and inside a caller's transaction, the caller rolls back */
  UT_CHECK(m.ed.begin("outer") == EditCode::Ok);
  UT_CHECK(split_and_move(m, m.ed, [](const V3 &p) { return p == V3{4, 4, 4} ? V3{4, 4, 5} : p; }, r) == EditCode::Ok);
  UT_CHECK(r.face_ids.size() == 2);
  m.ed.rollback();
  UT_CHECK(content_hash(m.k) == h0);
}

} // namespace

int main()
{
  test_volumes();
  test_both_sides();
  test_bent();
  test_split_what_bends();
  test_leaves_the_rest();
  test_refusals();
  return ut_test_end();
}
