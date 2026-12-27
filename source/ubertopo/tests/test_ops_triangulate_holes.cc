/* ops/triangulate on faces with many holes or corners. Recursion once ended the process here, with a stack overflow at
 * 100 round holes on Windows (docs/debugging/topology.md). Also the search for a cut (ops/cut_search.h) against trying
 * every way, and the ids of the triangles, which files keep. No coredcc. */

#include "ubertopo/ops/cut_search.h"

#include "support/twists.h"

#include <set>

using namespace ubertopo;
using ident::PersistentId;
using namespace ops_test;
using topo::EditCode;
using topo::FaceRef;
using topo::Grp;

namespace {

Outline ring(int sides, double radius, double x, double y)
{
  Outline o = regular(sides, radius);
  for (auto &p : o) {
    p = {p.first + x, p.second + y};
  }
  return o;
}
Outline from_origin(double x, double y)
{
  return {{0, 0}, {x, 0}, {x, y}, {0, y}};
}

/* Flat faces at z = 0, each an outline and its holes, all listed counter-clockwise. */
struct Sheet {
  ops::MeshArrays a;
  uint32_t triangles = 0;

  void loop(const Outline &o, bool hole)
  {
    for (size_t i = 0; i < o.size(); i++) {
      const auto &[x, y] = o[hole ? o.size() - 1 - i : i];
      a.loops.append(uint32_t(a.positions.size() / 3));
      for (const double v : {x, y, 0.0}) {
        a.positions.append(v);
      }
    }
    a.loop_sizes.append(uint32_t(o.size()));
  }
  void face(const Outline &outline, const std::vector<Outline> &holes)
  {
    loop(outline, false);
    size_t corners = outline.size();
    for (const Outline &h : holes) {
      loop(h, true);
      corners += h.size();
    }
    a.face_loops.append(uint32_t(holes.size() + 1));
    triangles += uint32_t(corners + 2 * holes.size() - 2);
  }
};
Sheet sheet(const Outline &outline, const std::vector<Outline> &holes)
{
  Sheet s;
  s.face(outline, holes);
  return s;
}

/* n x n holes in a square, each in a field of 4 x 4 */
Sheet grid(int n, const Outline &hole)
{
  std::vector<Outline> holes;
  for (int i = 0; i < n * n; i++) {
    Outline o = hole;
    for (auto &p : o) {
      p = {p.first + 4 * (i % n) + 2, p.second + 4 * (i / n) + 2};
    }
    holes.push_back(o);
  }
  return sheet(from_origin(4 * n, 4 * n), holes);
}

struct Open : Made {
  topo::Editor<double> ed;

  explicit Open(const Sheet &s) : Made(s.a, "sheet"), ed(k, &j)
  {
    ed.options().validate = topo::ValidateMode::OnCommit;
  }
};

bool all_triangles(const topo::Complex<double> &k)
{
  bool all = true;
  k.faces.for_each_live([&](uint32_t f) {
    uint32_t n = 0;
    k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) { k.for_each_coedge(l, [&](topo::CoedgeRef) { n++; }); });
    all = all && n == 3;
  });
  return all;
}

/* Split, undone and redone. @p global: validated once more, at the Global level, which takes half a minute for
 * thousands of triangles as thin as those of a round outline; the commit has checked them already. */
void check(const char *what, const Sheet &s, bool global = true)
{
  Open m(s);
  UT_CHECK(m.ok);
  const PersistentId h0 = content_hash(m.k);
  ops::TriangulateResult r;
  const EditCode c = split(m.ed, every_face(m.k), r);
  const PersistentId h1 = content_hash(m.k);
  bool ok = c == EditCode::Ok && r.face_ids.size() == s.triangles && m.live(Grp::Faces) == s.triangles;
  ok = ok && all_triangles(m.k) && (!global || m.valid(m.ed));
  while (m.j.undo_count()) {
    ok = m.ed.undo() == EditCode::Ok && ok;
  }
  ok = ok && content_hash(m.k) == h0 && m.ed.redo() == EditCode::Ok && content_hash(m.k) == h1;
  if (!ok) {
    fprintf(stderr, "  %s: %s, %d triangles, not %u (%s)\n", what, topo::edit_code_name(c), int(r.face_ids.size()),
            s.triangles, r.issue.detail ? r.issue.detail : "");
  }
  UT_CHECK(ok);
}

void test_many()
{
  check("10 x 10 round holes", grid(10, regular(24, 1.2)));
  check("20 x 20 square holes", grid(20, rectangle(2, 2)));

  std::vector<Outline> row, staggered, nested, wheel;
  for (int i = 0; i < 400; i++) {
    row.push_back(ring(4, 1, 4 * i + 2, 2));
  }
  check("a row of 400 holes", sheet(from_origin(1600, 4), row));
  for (int j = 0; j < 8; j++) {
    for (int i = 0; i < 8; i++) {
      staggered.push_back(ring(24, 0.4, i + 0.6 + 0.5 * (j % 2), 0.87 * j + 0.6));
    }
  }
  check("staggered rows", sheet(from_origin(9, 7.5), staggered));
  for (int r = 0; r < 5; r++) { /* rings of holes inside one another */
    for (int i = 0; i < std::max(1, 6 * r); i++) {
      const double t = 2 * kPi * i / (6 * r + (r == 0));
      nested.push_back(ring(12, 0.35, r * std::cos(t), r * std::sin(t)));
    }
  }
  check("nested rings of holes", sheet(regular(48, 5), nested));
  wheel.push_back(regular(64, 8)); /* one large hole, small ones round it */
  for (int i = 0; i < 60; i++) {
    wheel.push_back(ring(8, 0.3, 9.5 * std::cos(2 * kPi * i / 60), 9.5 * std::sin(2 * kPi * i / 60)));
  }
  check("holes round a hole", sheet(rectangle(30, 30), wheel));
  /* a hole in the bay of another, where that one's own corners see each other */
  const Outline bay{{2, 2}, {10, 2}, {10, 4}, {4, 4}, {4, 8}, {10, 8}, {10, 10}, {2, 10}};
  check("a hole in a bay", sheet(from_origin(12, 12), {bay, {{6, 5}, {8, 5}, {8, 7}, {6, 7}}}));
  check("a hole near the edge", sheet(regular(4000, 10), {ring(4, 0.1, 9.5, 0)}), false);
}

/* set_positions_split on a sheet with many holes, and any order of the faces */
void test_move_and_order()
{
  Open m(grid(10, regular(24, 1.2)));
  const PersistentId h0 = content_hash(m.k);
  ops::TriangulateResult r;
  const Bend up = [](const V3 &p) { return p[0] == 0 && p[1] == 0 ? V3{0, 0, 1} : p; };
  UT_CHECK(split_and_move(m, m.ed, up, r) == EditCode::Ok && r.face_ids.size() == 2602);
  UT_CHECK(m.valid(m.ed) && all_triangles(m.k));
  while (m.j.undo_count()) {
    UT_CHECK(m.ed.undo() == EditCode::Ok);
  }
  UT_CHECK(content_hash(m.k) == h0);

  Sheet two = grid(4, rectangle(2, 2));
  two.face({{100, 0}, {110, 0}, {110, 10}, {100, 10}}, {ring(5, 2, 105, 5)});
  Open a(two), b(two);
  std::vector<FaceRef> fs = every_face(b.k);
  std::reverse(fs.begin(), fs.end());
  ops::TriangulateResult q;
  UT_CHECK(split(a.ed, every_face(a.k), r) == EditCode::Ok && split(b.ed, fs, q) == EditCode::Ok);
  const auto ids = [](const ops::TriangulateResult &x) {
    std::set<std::pair<uint64_t, uint64_t>> out;
    for (const PersistentId &id : x.face_ids) {
      out.insert({id.hi, id.lo});
    }
    return out;
  };
  UT_CHECK(ids(r).size() == two.triangles && ids(r) == ids(q));
}

/* The triangles' ids follow from the order of the cuts, and saved files and scripts name triangles by them. If this
 * fails, the order has changed, or differs between compilers: then the code has to change, not the number. */
void test_ids()
{
  Sheet s = grid(5, {{-1, -1}, {1, -1}, {1.5, 0}, {1, 1}, {-1, 1}});
  s.face({{100, 0}, {107, 1}, {112, 5}, {111, 11}, {106, 15}, {101, 12}, {98, 6}}, {});
  Open m(s);
  ops::TriangulateResult r;
  UT_CHECK(split(m.ed, every_face(m.k), r) == EditCode::Ok);
  uint64_t sum = 0; /* of any order of the list */
  for (const PersistentId &id : r.face_ids) {
    sum += id.lo ^ (id.hi * 3);
  }
  UT_CHECK(sum == 0x2d9099a548e9896eull);
  if (sum != 0x2d9099a548e9896eull) {
    fprintf(stderr, "  the sum of the ids is 0x%016llxull\n", (unsigned long long)sum);
  }
}

/* whether a cut that started at @p begin and has come to the corner @p c, through the holes @p used, can be finished */
bool try_all(const ops::CutSearch &s, const std::vector<uint32_t> &loop, uint32_t c, uint32_t begin,
             std::set<uint32_t> &used)
{
  for (const ops::Diagonal &d : s.diagonals) {
    if (d.a != c && d.b != c) {
      continue;
    }
    const uint32_t to = d.a == c ? d.b : d.a, l = loop[to];
    if (l == 0 && to != begin) {
      return true;
    }
    if (l == 0 || l == loop[c] || used.count(l)) {
      continue;
    }
    used.insert(l);
    for (uint32_t out = s.start[l]; out < s.start[l + 1]; out++) {
      if (out != to && try_all(s, loop, out, begin, used)) {
        return true;
      }
    }
    used.erase(l);
  }
  return false;
}

/* CutSearch::any on random loops and diagonals, which needn't be drawable: it finds a cut exactly when there is one */
void test_search()
{
  std::mt19937 rng(9);
  uint32_t found = 0, none = 0;
  for (int it = 0; it < 4000; it++) {
    ops::CutSearch s;
    std::vector<uint32_t> loop;
    s.start.push_back(0);
    const uint32_t loops = 2 + rng() % 6;
    for (uint32_t l = 0; l < loops; l++) {
      loop.insert(loop.end(), 3 + rng() % 2, l);
      s.start.push_back(uint32_t(loop.size()));
    }
    const uint32_t n = uint32_t(loop.size());
    std::set<std::pair<uint32_t, uint32_t>> ds;
    for (uint32_t i = 0; i < loops + rng() % (2 * loops); i++) {
      const uint32_t a = rng() % n, b = rng() % n;
      if (a != b && (loop[a] || loop[b])) {
        ds.insert({std::min(a, b), std::max(a, b)});
      }
    }
    for (const auto &[a, b] : ds) {
      s.diagonals.push_back({a, b, {0, 0}});
    }
    bool want = false;
    for (uint32_t c = 0; c < s.start[1] && !want; c++) {
      std::set<uint32_t> used;
      want = try_all(s, loop, c, c, used);
    }
    std::vector<uint32_t> path;
    s.index();
    bool ok = s.any(path) == want;
    if (want && ok) {
      ok = path.size() >= 2 && path.size() % 2 == 0 && loop[path[0]] == 0 && loop[path.back()] == 0 &&
           path[0] != path.back();
      std::set<uint32_t> through;
      for (size_t i = 0; ok && i < path.size(); i += 2) {
        ok = ds.count({std::min(path[i], path[i + 1]), std::max(path[i], path[i + 1])}) == 1;
        if (ok && i > 0) {
          ok = loop[path[i - 1]] == loop[path[i]] && loop[path[i]] != 0 && path[i - 1] != path[i] &&
               through.insert(loop[path[i]]).second;
        }
      }
    }
    UT_CHECK(ok);
    found += want, none += !want;
  }
  UT_CHECK(found > 500 && none > 500);
}

} // namespace

int main()
{
  test_search();
  test_ids();
  test_many();
  test_move_and_order();
  return ut_test_end();
}
