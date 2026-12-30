/* Solids are drawn from outside, also where a face has its front inside, such as the bottom of an extruded block
 * (TurnedFaces in shape/draw/drawn_faces.h, docs/plans/2026-12-30-solid-bottoms.md). The faces themselves stay. */

#include "support/body_copies_check.h"
#include "support/proc_curved_street.h"
#include "support/shape_curved.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Bodies = Vector<PlacedBody, 1>;

/* Turned about the y axis, so that its bottom looks up or to a side. */
Frame tipped(double x, double degrees)
{
  Frame f = frame_at(x, 3, 2);
  const double half = degrees * 3.14159265358979323846 / 360;
  f.turn[0] = std::cos(half);
  f.turn[2] = std::sin(half);
  return f;
}
/* As proc.extrude makes a block: the front of its bottom is up. */
Mesh extruded(Mesh m)
{
  for (Mesh::Face &f : m.faces) {
    if (f.name == "bottom") {
      std::reverse(f.loops[0].begin(), f.loops[0].end());
      std::swap(f.front, f.behind);
    }
  }
  return m;
}
bool turned(const ObjectPtr &body, uint32_t row)
{
  return shape::TurnedFaces(static_cast<const Body &>(*body))(row);
}
int turned_faces(const PlacedMesh &m)
{
  int count = 0;
  for (uint32_t n = 0; n < m.faces; n++) {
    const PlacedMesh::Face f = m.face(n);
    count += turned(m.placements[f.placement].body, f.row);
  }
  return count;
}

/* All triangles of solids: a point a little before each is outside its body, and one behind it inside. */
bool from_outside(const PlacedMesh &m)
{
  constexpr double step = 1e-3;
  int wrong = 0;
  for (size_t i = 0; i < m.parts.size(); i++) {
    const int placement = m.face(m.parts[i].face).placement;
    for (uint32_t t = m.parts[i].first_index; t < m.index_end(i); t += 3) {
      double p[3][3], n[3] = {0, 0, 0};
      for (int k = 0; k < 3; k++) {
        for (int c = 0; c < 3; c++) {
          p[k][c] = m.positions[3 * size_t(m.indices[t + k]) + c];
        }
      }
      for (int k = 0; k < 3; k++) {
        add_corner(p[k], p[(k + 1) % 3], n);
      }
      const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      double before[3], behind[3];
      for (int c = 0; c < 3; c++) {
        /* not in the middle, where the ray would meet a diagonal of the face on the other side */
        const double middle = 0.41 * p[0][c] + 0.33 * p[1][c] + 0.26 * p[2][c];
        before[c] = middle + step * n[c] / length;
        behind[c] = middle - step * n[c] / length;
      }
      wrong += is_inside(m, placement, before) || !is_inside(m, placement, behind);
    }
  }
  if (wrong > 0) {
    fprintf(stderr, "%d of %zu triangles look into their solid\n", wrong, m.indices.size() / 3);
  }
  return wrong == 0 && m.parts.size() > 0;
}
double volume_of(const PlacedMesh &m)
{
  double sum = 0;
  for (const auto &[name, s] : sums_of_mesh(m)) {
    sum += s.volume;
  }
  return sum;
}
bool same_mesh(const PlacedMesh &a, const PlacedMesh &b)
{
  const auto same = [](const auto &x, const auto &y) { return std::equal(x.begin(), x.end(), y.begin(), y.end()); };
  bool good = same(a.positions, b.positions) && same(a.normals, b.normals) && same(a.indices, b.indices);
  good = good && a.parts.size() == b.parts.size() && a.faces == b.faces;
  for (size_t i = 0; good && i < a.parts.size(); i++) {
    good = std::equal(a.parts[i].normal, a.parts[i].normal + 3, b.parts[i].normal);
  }
  return good;
}

/* A block of 2 by 3 by 4 m in many places, plain and mirrored, once upside down and once 3 times as large. */
void test_block()
{
  Mesh m = extruded(box({0, 0, 0}, {2, 3, 4}));
  const ObjectPtr solid = body_of(m);
  Bodies all;
  double want = 0;
  for (int i = 0; i < 12; i++) {
    const double scale = i == 5 ? 3 : 1;
    all.append(stands(solid, i, tipped(12 * i, 30 * i), i % 2 == 1, "", scale));
    want += 24 * scale * scale * scale;
  }
  const PlacedMesh drawn = placed_mesh(all, false);
  UT_CHECK(is_sound(drawn) && from_outside(drawn) && std::fabs(volume_of(drawn) - want) < 1e-2);
  UT_CHECK(turned_faces(drawn) == 12);
  /* the first one stands upright: its bottom is drawn from below, and the face itself looks up */
  int bottoms = 0;
  for (const PlacedMesh::Part &p : drawn.parts) {
    const shape::FaceFacts facts = shape::face_facts(drawn, p.face);
    if (drawn.face(p.face).placement == 0 && facts.name == "bottom_0") {
      UT_CHECK(p.normal[2] == -1 && facts.normal[2] == 1 && facts.area == 6);
      bottoms++;
    }
  }
  UT_CHECK(bottoms == 1);
  /* It draws what a block whose bottom has its front outside does. */
  Bodies one, other;
  one.append(stands(solid, 0, Frame()));
  other.append(stands(body_of(box({0, 0, 0}, {2, 3, 4})), 0, Frame()));
  UT_CHECK(same_sums(sums_of_mesh(placed_mesh(one, false)), sums_of_mesh(placed_mesh(other, false))));

  /* Nothing changes if its inside is empty, or if nobody says what it is. */
  const auto with = [&](Occupancy inside) {
    m.spaces = {inside};
    Bodies out;
    out.append(stands(body_of(m), 0, tipped(0, 25), true));
    return placed_mesh(out, false);
  };
  const PlacedMesh room = with(Occupancy::Empty), quiet = with(Occupancy::Unknown), full = with(Occupancy::Solid);
  UT_CHECK(same_mesh(room, quiet) && !same_mesh(full, quiet));
  UT_CHECK(turned_faces(room) == 0 && turned_faces(quiet) == 0 && turned_faces(full) == 1);
}

/* Two boxes, one on the other. The face between them, and all others, with the front on either side and with every pair
 * of spaces. */
void test_spaces()
{
  const Occupancy kinds[3] = {Occupancy::Unknown, Occupancy::Solid, Occupancy::Empty};
  int turned_ones = 0;
  for (const Occupancy low : kinds) {
    for (const Occupancy high : kinds) {
      for (const bool other_way : {false, true}) {
        Mesh m = box({0, 0, 1}, {2, 3, 3});
        const Mesh above = box({0, 0, 3}, {2, 3, 6});
        m.points.insert(m.points.end(), above.points.begin() + 4, above.points.end());
        m.faces.back().front = 2; /* the top of the low box is the floor of the high one */
        for (const Mesh::Face &f : above.faces) {
          if (f.name != "bottom") {
            m.faces.push_back(f);
            m.faces.back().behind = 2;
            for (int &corner : m.faces.back().loops[0]) {
              corner += 4;
            }
          }
        }
        m.spaces = {low, high};
        for (Mesh::Face &f : m.faces) {
          if (other_way) {
            std::reverse(f.loops[0].begin(), f.loops[0].end());
            std::swap(f.front, f.behind);
          }
        }
        const ObjectPtr body = body_of(m);
        const auto &k = static_cast<const Body &>(*body).k;
        int wrong = 0, faces = 0;
        for (const auto &[id, face] : faces_of(k, static_cast<const Body &>(*body))) {
          uint32_t row = 0;
          while (k.face_id(topo::FaceRef(row)) != id) {
            row++;
          }
          wrong += turned(body, row) != seen_from_behind(k, face);
          turned_ones += turned(body, row);
          faces++;
        }
        UT_CHECK(wrong == 0 && faces == 11);
        Bodies one;
        one.append(stands(body, 0, Frame()));
        const PlacedMesh drawn = placed_mesh(one, false);
        UT_CHECK(is_sound(drawn));
        UT_CHECK(same_sums(sums_of_mesh(drawn), sums_of_bodies({one.data(), one.size()})));
      }
    }
  }
  /* The fronts outside: only the face between them, whose front is in the high box. That is 1, if the high box is solid
   * and the low one is empty. The fronts inside: the 5 outer faces of each solid box, which are 5 * (3 + 3), and the face
   * between, if the low box is solid and the high one empty. */
  UT_CHECK(turned_ones == 1 + 30 + 1);
}

/* Bodies that are drawn as copies, some of them mirrored. */
void test_copies()
{
  Mesh m = extruded(post(30, 0.3));
  const ObjectPtr solid = body_of(m);
  m.spaces = {Occupancy::Unknown};
  const ObjectPtr quiet = body_of(m, 1);
  Bodies all;
  for (int i = 0; i < 16; i++) {
    all.append(stands(solid, i, tipped(12 * i, 23 * i), i % 3 == 1));
    all.append(stands(quiet, 100 + i, tipped(12 * i + 6, 23 * i), i % 3 == 1));
  }
  /* equal faces, but the bottoms are drawn from other sides */
  const PlacedMesh drawn = check_with_copies(all);
  UT_CHECK(drawn.copies.size() == 32 && drawn.kinds.size() == 2 &&
           drawn.kinds[0].mesh->key != drawn.kinds[1].mesh->key);
  Bodies some;
  for (int i = 0; i < 16; i++) {
    some.append(all[2 * i]);
  }
  UT_CHECK(from_outside(placed_mesh(some, false)) && turned_faces(drawn) == 16);
}

/* Ground as the bottom of a solid: its front is up, inside. The normal of each vertex turns with the triangles. */
void test_curved()
{
  constexpr int kBlocks = 2;
  const auto made = [&](bool says) {
    CurvedMaker m;
    const PoolRef ground = m.add_ground(0, 0, 2 * kBlocks + 1, [](int i, int j) { return ((7 * i + 5 * j) % 11) / 8.0; });
    const auto corner = [&](int i, int j) { return m.vertex_on_ground(ground, 10 * i, 10 * j); };
    for (int j = 0; j < kBlocks; j++) {
      for (int i = 0; i < kBlocks; i++) {
        const std::vector<uint32_t> loop = {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)};
        for (int c = 0; c < 4; c++) {
          m.drape(ground, loop[c], loop[(c + 1) % 4]);
        }
        m.face("ground", ground, loop, {}, i, j);
      }
    }
    const double high = 5 * CurvedMaker::kUnit, far = 10 * kBlocks * CurvedMaker::kUnit;
    const uint32_t over[4] = {m.vertex_at(0, 0, high), m.vertex_at(far, 0, high), m.vertex_at(far, far, high),
                              m.vertex_at(0, far, high)};
    for (int side = 0; side < 4; side++) {
      std::vector<uint32_t> loop;
      for (int i = 0; i <= kBlocks; i++) {
        loop.push_back(side == 0 ? corner(i, 0) : side == 1 ? corner(kBlocks, i) :
                       side == 2 ? corner(kBlocks - i, kBlocks) : corner(0, kBlocks - i));
      }
      loop.push_back(over[(side + 1) % 4]);
      loop.push_back(over[side]);
      m.face("wall", PoolRef(), loop, {}, side);
    }
    m.face("top", PoolRef(), {over[0], over[1], over[2], over[3]}, {});
    m.fill();
    for (int i = 0; i < kBlocks * kBlocks; i++) {
      std::swap(m.parts.faces[i].side[0], m.parts.faces[i].side[1]);
    }
    if (!says) {
      m.parts.inside.clear();
    }
    std::string why;
    ObjectPtr out = built_body(m.finish(), why);
    UT_CHECK(out);
    return out;
  };
  Bodies solid, quiet;
  for (int i = 0; i < 3; i++) {
    const Frame f = turned_at(60 * i, 0, 0, 37 * i);
    solid.append(stands(made(true), i, f, i == 1));
    quiet.append(stands(made(false), i, f, i == 1));
  }
  const PlacedMesh drawn = placed_mesh(solid, false), before = placed_mesh(quiet, false);
  UT_CHECK(is_sound(drawn, 0.9) && is_sound(before, 0.9) && drawn.faces == before.faces);
  UT_CHECK(turned_faces(drawn) == 3 * kBlocks * kBlocks && turned_faces(before) == 0 && from_outside(drawn));
  UT_CHECK(drawn.normals.size() == before.normals.size());
  int wrong = 0, opposite = 0;
  for (size_t i = 0; i < drawn.parts.size(); i++) {
    const PlacedMesh::Face f = drawn.face(drawn.parts[i].face);
    const double way = turned(drawn.placements[f.placement].body, f.row) ? -1 : 1;
    for (uint32_t v = drawn.parts[i].first_vertex; v < drawn.vertex_end(i); v++) {
      for (int c = 0; c < 3; c++) {
        wrong += drawn.normals[3 * size_t(v) + c] != way * before.normals[3 * size_t(v) + c];
        opposite += way < 0;
      }
    }
    /* what is said of the face is the same */
    const shape::FaceFacts a = shape::face_facts(drawn, drawn.parts[i].face);
    const shape::FaceFacts b = shape::face_facts(before, drawn.parts[i].face);
    for (int c = 0; c < 3; c++) {
      wrong += std::fabs(a.normal[c] - b.normal[c]) > 1e-6;
    }
  }
  UT_CHECK(wrong == 0 && opposite > 0);
}

/* Lamps whose arms are bent beyond the horizontal, so that a bottom is seen from above, and a tower with rooms. */
void test_bent()
{
  Bench b;
  b.table = &product_table();
  const std::string text = read_file("curved_street.graph.txt");
  b.use(text);
  Error error;
  UT_CHECK(read_values(read_file("curved_street.values.txt"), b.program, *b.table, b.layout, hash_graph_text(text),
                       Limits(), b.values, error));
  b.run_ok();
  const auto bodies = [&](int output) {
    const auto &socket = b.program.defs[b.program.root].outs[output];
    Bodies out;
    string why;
    UT_CHECK(shape::add_bodies(*b.table, socket.type, b.r.outputs[output], "out", out, why) == shape::BodyList::Added);
    return out;
  };
  /* a pole and a head for each lamp */
  Bodies lamps = bodies(curved_street::kLamps);
  const PlacedMesh drawn = placed_mesh(lamps, false);
  UT_CHECK(from_outside(drawn) && lamps.size() > 2 && turned_faces(drawn) == int(lamps.size()));
  check_with_copies(lamps);
  /* the mast on the tower is solid, and the tower isn't */
  const PlacedMesh tower = placed_mesh(bodies(curved_street::kTower), false);
  UT_CHECK(tower.placements.size() == 2 && turned_faces(tower) == 1);
}

} // namespace

int main()
{
  test_block();
  test_spaces();
  test_copies();
  test_curved();
  test_bent();
  return ut_test_end();
}
