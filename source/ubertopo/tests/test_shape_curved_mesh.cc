/* shape/: what is drawn of bodies with curved faces, and the ops that get one
 * (docs/plans/2026-12-25-terrain-and-road.md, stage 2). test_shape_curved.cc has the body itself. */

#include "support/placed_mesh_check.h"
#include "support/shape_curved.h"
#include "support/shape_joins.h"

#include "ubertopo/shape/draw/body_search.h"
#include "ubertopo/shape/draw/placed_faces.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Vec3 = std::array<double, 3>;

double length_of(const Vec3 &v)
{
  return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}
/* The angle between two directions, in radians. */
double angle(const Vec3 &a, const Vec3 &b)
{
  const Vec3 across = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  return std::atan2(length_of(across), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
}

ObjectPtr made(BodyParts parts)
{
  std::string why;
  ObjectPtr out = built_body(std::move(parts), why);
  if (!out) {
    fprintf(stderr, "a body can't be built: %s\n", why.c_str());
    exit(1);
  }
  return out;
}

/* Where the body stands: as it is, turned, and mirrored. */
Vector<PlacedBody, 1> three_times(const ObjectPtr &body)
{
  Vector<PlacedBody, 1> out;
  PlacedBody b;
  b.body = body;
  b.id = test_id("plain");
  out.append(b);
  b.id = test_id("turned");
  b.matrix = {{{0.36, 0.48, -0.8, 100}, {-0.8, 0.6, 0, -40}, {0.48, 0.64, 0.6, 7}}};
  out.append(b);
  b.id = test_id("mirrored");
  b.matrix = {{{0.36, 0.48, 0.8, 100}, {-0.8, 0.6, 0, -40}, {0.48, 0.64, -0.6, 7}}};
  b.mirrored = true;
  out.append(b);
  return out;
}
PlacedMesh mesh_of(const Vector<PlacedBody, 1> &bodies)
{
  PlacedMesh m;
  string why;
  UT_CHECK(shape::build_placed_mesh({bodies.data(), bodies.size()}, shape::MeshLimits(), m, why));
  return m;
}

/* Which way the front of a curved face looks at a point, both in the body's own metres. */
using NormalAt = std::function<Vec3(const Body &, topo::FaceRef, const Vec3 &)>;

/* The mean of what the ground does on each side of the point. */
Vec3 ground_normal(const Body &body, topo::FaceRef f, const Vec3 &at)
{
  const auto *field = body.k.geom.try_get<curves::HeightfieldPool>(body.k.faces.get<".f.surface">()[f.i]);
  const curves::HeightfieldView view(field);
  const double u = at[0] * 8192, v = at[1] * 8192, d = 100;
  const curves::Interval us = view.domain_u(), vs = view.domain_v(u, curves::Side::Above);
  Vec3 sum = {0, 0, 0};
  for (const double du : {-d, d}) {
    for (const double dv : {-d, d}) {
      if (u + du < us.lo || u + du > us.hi || v + dv < vs.lo || v + dv > vs.hi) {
        continue;
      }
      const double h = view.height(u, v);
      const double hu = (view.height(u + du, v) - h) / du, hv = (view.height(u, v + dv) - h) / dv;
      const double length = std::sqrt(hu * hu + hv * hv + 1);
      const Vec3 n = {-hu / length, -hv / length, 1 / length};
      for (int c = 0; c < 3; c++) {
        sum[c] += n[c];
      }
    }
  }
  return sum;
}

bool is_ground(const Body &body, topo::FaceRef f)
{
  return curves::kind_of(body.k.faces.get<".f.surface">()[f.i]) == &curves::heightfield_kind();
}

/* Checks a body where it stands three times. A corner's normal is at most 0.002 radians from that of the ground, and on a
 * road at most 0.001 from what @p road_normal says, if it is given. Blocks have the same normals where they meet. */
void check_mesh(const char *name, const ObjectPtr &body, bool solid, const NormalAt &road_normal = {})
{
  const Vector<PlacedBody, 1> bodies = three_times(body);
  const PlacedMesh m = mesh_of(bodies);
  UT_CHECK(is_sound(m, 0.9) && m.skipped == 0);
  double on_road = 0, on_ground = 0;
  int differ = 0;
  std::map<std::array<float, 3>, std::array<float, 3>> met[3]; /* the ground's normals by place */
  for (size_t p = 0; p < m.parts.size(); p++) {
    const PlacedMesh::Part &part = m.parts[int(p)];
    const PlacedMesh::Face face = m.face(part.face);
    const PlacedBody &placed = bodies[face.placement];
    const Body &own = placed.content();
    const topo::FaceRef f(face.row);
    const bool curved = !own.k.faces.get<".f.surface">()[f.i].none();
    for (uint32_t v = part.first_vertex; v < m.vertex_end(p); v++) {
      const float *normal = m.normals.data() + 3 * size_t(v);
      const Vec3 got = {normal[0], normal[1], normal[2]};
      if (!curved) {
        differ += !std::equal(normal, normal + 3, part.normal);
        continue;
      }
      /* back into the body: the inverse of a turned matrix is its transpose */
      Vec3 at = {0, 0, 0}, turned = {0, 0, 0};
      for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
          at[c] += placed.matrix.m[r][c] * (m.positions[int(3 * v) + r] - placed.matrix.m[r][3]);
        }
      }
      const bool ground = is_ground(own, f);
      if (ground) {
        const float *place = m.positions.data() + 3 * size_t(v);
        const auto [it, first] = met[face.placement].try_emplace({place[0], place[1], place[2]});
        if (first) {
          std::copy_n(normal, 3, it->second.begin());
        }
        differ += !std::equal(normal, normal + 3, it->second.begin());
      }
      if (!ground && !road_normal) {
        continue;
      }
      const Vec3 there = ground ? ground_normal(own, f, at) : road_normal(own, f, at);
      for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
          turned[r] += placed.matrix.m[r][c] * there[c];
        }
      }
      double &worst = ground ? on_ground : on_road;
      worst = std::max(worst, angle(got, turned));
    }
  }
  if (!(on_ground <= 0.002 && on_road <= 0.001)) {
    fprintf(stderr, "%s: a normal is off by %.4f on the ground, and by %.4f on a road\n", name, on_ground, on_road);
  }
  UT_CHECK(differ == 0 && on_ground <= 0.002 && on_road <= 0.001);

  /* the triangles of a solid body leave no gap: each side of one is the side of another, the other way round */
  std::map<std::pair<std::array<float, 3>, std::array<float, 3>>, int> sides;
  double volume[3] = {0, 0, 0}, area[3] = {0, 0, 0};
  for (size_t p = 0; p < m.parts.size(); p++) {
    const int placement = m.face(m.parts[int(p)].face).placement;
    for (uint32_t i = m.parts[int(p)].first_index; i < m.index_end(p); i += 3) {
      std::array<float, 3> at[3];
      double corner[3][3], n[3] = {0, 0, 0};
      for (int c = 0; c < 3; c++) {
        std::copy_n(m.positions.data() + 3 * size_t(m.indices[int(i) + c]), 3, at[c].begin());
        for (int d = 0; d < 3; d++) {
          corner[c][d] = at[c][d] - m.positions[int(3 * m.parts[int(p)].first_vertex) + d];
        }
      }
      for (int c = 0; c < 3; c++) {
        add_corner(corner[c], corner[(c + 1) % 3], n);
        sides[{at[c], at[(c + 1) % 3]}]++;
        sides[{at[(c + 1) % 3], at[c]}]--;
      }
      area[placement] += length_of({n[0], n[1], n[2]});
      for (int c = 0; c < 3; c++) {
        volume[placement] += n[c] * at[0][c] / 3;
      }
    }
  }
  UT_CHECK(!solid || std::all_of(sides.begin(), sides.end(), [](const auto &side) { return side.second == 0; }));
  UT_CHECK(!solid || (volume[0] > 0 && std::fabs(volume[1] - volume[0]) < 1e-3 * volume[0] &&
                      std::fabs(volume[2] - volume[0]) < 1e-3 * volume[0]));

  /* what a host says of a face adds up to the same area */
  double facts[3] = {0, 0, 0};
  bool one = true;
  for (uint32_t n = 0; n < m.faces; n++) {
    const shape::FaceFacts face = shape::face_facts(m, n);
    facts[m.face(n).placement] += face.area;
    one = one && std::fabs(length_of({face.normal[0], face.normal[1], face.normal[2]}) - 1) < 1e-6;
  }
  for (int i = 0; i < 3; i++) {
    UT_CHECK(one && std::fabs(facts[i] - area[i]) < 1e-5 * area[i]);
  }
}

/* Of road_body(): its middle is 0.25 m above the sides, which are 3 m away, and the center of the bend is 512 m to the
 * left. */
Vec3 bend_normal(const Body &body, topo::FaceRef f, const Vec3 &at)
{
  double left = 0; /* over 0 for a face on that side */
  body.k.for_each_loop(f, [&](topo::LoopRef l) {
    body.k.for_each_coedge(l, [&](topo::CoedgeRef c) {
      const auto p = geom::to_double3<geom::Lattice>(body.k.pos(body.k.start_vert(c)));
      left += 512 - std::hypot(p[0] / 8192, 512 - p[1] / 8192);
    });
  });
  const double x = -at[0], y = 512 - at[1], slope = (left > 0 ? 1 : -1) / (12 * std::hypot(x, y));
  return {slope * x, slope * y, 1};
}

void test_meshes()
{
  /* heights that jump by up to 1.25 m within 5 m */
  check_mesh("ground", made(ground_body(1, false)), false);
  check_mesh("solid ground", made(ground_body(2, true)), true);
  check_mesh("a road in the ground", made(road_body()), false, bend_normal);
  gen::tile::TileOptions options;
  options.blocks = 8;
  gen::tile::TilePlan plan;
  CurvedMaker::need(gen::tile::plan_tile(options, plan));
  check_mesh("a small tile", made(tile_parts(plan, true)), true);
}

/* ---- The ops that get such a body ---- */

void test_ops()
{
  /* body.realize joins faces by their corners */
  JoinBench b;
  constexpr const char *kText = "of \"roads\": it is a body with curved faces or edges, and only bodies of flat faces "
                                "can be joined; input parts is from";
  const Mesh cube = prism({{0, 0}, {1, 0}, {1, 1}, {0, 1}}, 0, 1);
  const PartRows good = {"cubes", cube, placed_at({{0, 0, 0}, {5, 0, 0}})};
  PartRows road = {"roads", cube, placed_at({{0, 0, 0}})};
  road.body = [] { return cut_road_body(); };
  UT_CHECK(b.refuses({road}, kText) && b.refuses({good, road}, kText));
  road.body = [cube] {
    BodyParts parts = parts_from(cube);
    parts.edges.append(BodyParts::Edge{parts.corners[0], parts.corners[1], PoolRef(), 0, 0, 1.0 / 1024});
    return parts;
  };
  UT_CHECK(b.refuses({road}, kText));

  /* body.set_columns keeps the curves, and a prototype takes such a body */
  for (const auto &make : {std::function<BodyParts()>(road_body), std::function<BodyParts()>([] {
                             return ground_body(2, true);
                           })})
  {
    DefMaker d(wire_table(), "d1");
    body_makers() = {make};
    const std::string body = d.add("test.body", {});
    const std::string rows = d.add("shape.faces", {{"shape", add_building(d, {kRectangle, equal_storeys(1, 3)})}});
    const TypeId names = wire_table().find_type(kColumnNameType);
    ListBuilder none(wire_table().type(names)->list);
    const std::string flags = d.add("column.is", {{"a", get_column(d, rows, "class")}, {"text", text_value("none")}});
    d.out("body", body);
    d.out("body", d.add("body.set_columns", {{"body", body},
                                             {"faces", d.add("filter", {{"items", rows}, {"flags", flags}})},
                                             {"columns", list_value(names, none.finish())}}));
    const std::string part = d.add("proto.make.body", {{"content", body}});
    d.out("coll", d.add("place.set", {{"prototype", part}, {"frame", d.add("frame.make", {})}}));
    WireBench w({&d});
    w.run_ok();
    UT_CHECK(w.r.outputs[0].hash() == w.r.outputs[1].hash() && passes_body_check(w.body(1)));
    Vector<PlacedBody, 1> bodies;
    string why;
    UT_CHECK(shape::add_bodies(wire_table(), wire_table().find_type(kCollType), w.r.outputs[2], "items", bodies, why) ==
             shape::BodyList::Added);
    UT_CHECK(is_sound(mesh_of(bodies), 0.9));
  }
}

} // namespace

int main()
{
  test_meshes();
  test_ops();
  return ut_test_end();
}