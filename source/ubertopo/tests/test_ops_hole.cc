/* ops/hole (forgedcc's script geometry plan, stage 6): a hole in a box's
 * face, then a second in the same face with other ids; a hole that crosses
 * the outline, one off the face's plane and too few corners, refused with
 * nothing changed; undo gives the hash back. Each result valid at the Global
 * level. No coredcc. */

#include "ubertopo/ops/hole.h"
#include "ubertopo/ops/primitives.h"

#include "support/ops_fixture.h"

#include <string>
#include <vector>

using namespace ubertopo;
using ident::PersistentId;
using ops_test::Made;
using topo::EditCode;
using topo::FaceRef;
using P = topo::Editor<double>::Point;

namespace {

/* a rectangle in the plane y = @p y, from (x0, z0) to (x1, z1) */
std::vector<P> rect(double x0, double z0, double x1, double z1, double y = 0)
{
  return {{x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}};
}

ops::HoleResult cut(topo::Editor<double> &ed, FaceRef f, const std::vector<P> &poly, EditCode want = EditCode::Ok)
{
  ops::HoleResult r;
  const EditCode c = ops::cut_hole<double>(ed, f, {poly.data(), poly.size()}, "", r);
  if (c != want) {
    fprintf(stderr, "  -> cut_hole gave %s (%s), not %s\n", topo::edit_code_name(c), r.issue.detail ? r.issue.detail : "",
            topo::edit_code_name(want));
  }
  UT_CHECK(c == want);
  return r;
}

uint32_t loops_of(const topo::Complex<double> &k, FaceRef f)
{
  uint32_t n = 0;
  k.for_each_loop(f, [&](topo::LoopRef) { n++; });
  return n;
}

void test_holes()
{
  Made m(ops::box_arrays(4, 4, 4), "box");
  topo::Editor<double> ed(m.k, &m.j);
  const FaceRef front = m.face_on(1, 0);
  const PersistentId id = m.k.face_id(front);
  const PersistentId h0 = content_hash(m.k);
  const ops::HoleResult a = cut(ed, front, rect(1, 1, 2, 2));
  UT_CHECK(a.vert_ids.size() == 4);
  for (const PersistentId v : a.vert_ids) {
    UT_CHECK(ed.find_id(topo::Grp::Verts, v).count == 1);
  }
  UT_CHECK(loops_of(m.k, m.face(id)) == 2);
  UT_CHECK(m.valid(ed));
  /* a second hole: another ordinal, so other ids */
  const ops::HoleResult b = cut(ed, m.face(id), rect(2.5, 1, 3.5, 3));
  UT_CHECK(b.vert_ids.size() == 4 && b.vert_ids[0] != a.vert_ids[0]);
  UT_CHECK(loops_of(m.k, m.face(id)) == 3);
  UT_CHECK(m.valid(ed));
  /* undo, all the way */
  const uint32_t steps = m.j.undo_count();
  for (uint32_t i = 0; i < steps; i++) {
    UT_CHECK(ed.undo() == EditCode::Ok);
  }
  UT_CHECK(content_hash(m.k) == h0);
}

/* refused with nothing changed: the code, and the hash and journal as they were */
void refused(Made &m, topo::Editor<double> &ed, FaceRef f, const std::vector<P> &poly, const char *what)
{
  const PersistentId h0 = content_hash(m.k);
  const uint32_t steps = m.j.undo_count();
  ops::HoleResult r;
  const EditCode c = ops::cut_hole<double>(ed, f, {poly.data(), poly.size()}, "", r);
  printf("  %s: %s%s%s\n", what, topo::edit_code_name(c), r.issue.detail ? ", " : "", r.issue.detail ? r.issue.detail : "");
  UT_CHECK(c != EditCode::Ok && !r.issue.ok());
  UT_CHECK(content_hash(m.k) == h0 && m.j.undo_count() == steps);
}

void test_refusals()
{
  Made m(ops::box_arrays(4, 4, 4), "box");
  topo::Editor<double> ed(m.k, &m.j);
  const FaceRef front = m.face_on(1, 0);
  refused(m, ed, front, rect(3, 1, 5, 2), "across the outline");
  refused(m, ed, front, rect(1, 1, 2, 2, 0.5), "off the plane");
  refused(m, ed, front, {{1, 0, 1}, {2, 0, 1}}, "two corners");
  refused(m, ed, front, rect(1, 1, 1, 2), "no area");
  /* inside another hole */
  cut(ed, front, rect(1, 1, 3, 3));
  refused(m, ed, m.face(m.k.face_id(front)), rect(1.5, 1.5, 2.5, 2.5), "inside a hole");
  UT_CHECK(m.valid(ed));
}

} // namespace

int main()
{
  test_holes();
  test_refusals();
  return ut_test_end();
}
