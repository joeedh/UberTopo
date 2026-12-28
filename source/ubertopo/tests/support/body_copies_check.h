#pragma once

/* Compares a mesh that lists its repeated bodies (shape/draw/body_mesh.h) with one of the same bodies that doesn't, face
 * by face, and makes bodies with a given number of triangles. */

#include "placed_mesh_check.h"
#include "shape_joins.h"

#include "ubertopo/shape/draw/body_copies.h"
#include "ubertopo/shape/draw/placed_faces.h"

namespace ubertopo::test {

/** What a host draws for a face: corners, normals, and triangles as places in them. */
struct DrawnFace {
  std::string material;
  std::vector<std::array<double, 3>> at, normals;
  std::vector<std::array<uint32_t, 3>> triangles;
  float normal[3] = {0, 0, 0};
};
using DrawnByNumber = std::map<uint32_t, DrawnFace>;

/** Starts each triangle with its smallest corner, which doesn't turn it round. */
inline std::array<uint32_t, 3> smallest_first(std::array<uint32_t, 3> t)
{
  std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
  return t;
}

/** The part @p i of @p from, whose points go through the 12 numbers of @p to if there are any. The normals have length 1
 * whatever size a copy has, as a renderer makes them. */
inline DrawnFace drawn_face(const shape::DrawnFaces &from, size_t i, std::string material, const float *to = nullptr,
                            const double *origin = nullptr)
{
  DrawnFace out;
  out.material = std::move(material);
  const shape::DrawnFaces::Part &part = from.parts[i];
  double turn = 1;
  if (to) {
    turn = double(to[0]) * (double(to[5]) * to[10] - double(to[6]) * to[9]) -
           double(to[1]) * (double(to[4]) * to[10] - double(to[6]) * to[8]) +
           double(to[2]) * (double(to[4]) * to[9] - double(to[5]) * to[8]);
  }
  const auto along = [&](const float *v, bool point) {
    std::array<double, 3> p = {v[0], v[1], v[2]};
    for (int r = 0; to && r < 3; r++) {
      const float *m = to + 4 * r;
      p[r] = double(m[0]) * v[0] + double(m[1]) * v[1] + double(m[2]) * v[2] + (point ? m[3] + origin[r] : 0);
    }
    const double length = to && !point ? std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) : 1;
    for (int r = 0; length != 1 && length > 0 && r < 3; r++) {
      p[r] /= length;
    }
    return p;
  };
  for (uint32_t v = part.first_vertex; v < from.vertex_end(i); v++) {
    out.at.push_back(along(&from.positions[3 * size_t(v)], true));
    out.normals.push_back(along(&from.normals[3 * size_t(v)], false));
  }
  for (uint32_t t = part.first_index; t < from.index_end(i); t += 3) {
    std::array<uint32_t, 3> tri;
    for (int c = 0; c < 3; c++) {
      tri[c] = from.indices[t + c] - part.first_vertex;
    }
    if (turn < 0) {
      std::swap(tri[1], tri[2]);
    }
    out.triangles.push_back(smallest_first(tri));
  }
  const std::array<double, 3> n = along(part.normal, false);
  for (int c = 0; c < 3; c++) {
    out.normal[c] = float(n[c]);
  }
  return out;
}

/** All faces that are drawn: those of the arrays, and those of the copies in @p list. A number that is drawn twice
 * fails the test. */
inline DrawnByNumber all_drawn(const PlacedMesh &m, const shape::BodyCopyList &list)
{
  DrawnByNumber out;
  bool once = true;
  for (size_t i = 0; i < m.parts.size(); i++) {
    once = out.emplace(m.parts[i].face, drawn_face(m, i, m.materials[m.parts[i].material].c_str())).second && once;
  }
  UT_CHECK(list.count() == m.copies.size());
  for (size_t c = 0; c < list.count(); c++) {
    const shape::BodyKind &kind = list.kinds[list.kind[c]];
    const uint32_t first = m.placements[m.copies[c].placement].first_face;
    for (size_t i = 0; i < kind.mesh->parts.size(); i++) {
      const shape::DrawnFaces::Part &part = kind.mesh->parts[i];
      once = out.emplace(first + part.face, drawn_face(*kind.mesh, i, kind.material_name(part.material).c_str(),
                                                       &list.transforms[12 * c], list.origin))
                 .second &&
             once;
    }
  }
  UT_CHECK(once);
  return out;
}

/** Whether both draw the same. Points can differ by @p within metres. */
inline bool same_drawn(const DrawnByNumber &a, const DrawnByNumber &b, double within)
{
  const auto near = [](const auto &p, const auto &q, double most) {
    return std::fabs(p[0] - q[0]) <= most && std::fabs(p[1] - q[1]) <= most && std::fabs(p[2] - q[2]) <= most;
  };
  int wrong = a.size() == b.size() ? 0 : 1;
  for (const auto &[number, face] : a) {
    const auto found = b.find(number);
    if (found == b.end()) {
      wrong++;
      continue;
    }
    const DrawnFace &other = found->second;
    bool same = face.material == other.material && face.triangles == other.triangles;
    same = same && face.at.size() == other.at.size();
    same = same && near(face.normal, other.normal, 1e-6);
    for (size_t i = 0; same && i < face.at.size(); i++) {
      same = near(face.at[i], other.at[i], within) && near(face.normals[i], other.normals[i], 1e-6);
    }
    wrong += same ? 0 : 1;
  }
  if (wrong > 0) {
    fprintf(stderr, "%d of %zu and %zu faces differ\n", wrong, a.size(), b.size());
  }
  return wrong == 0;
}

inline PlacedMesh placed_mesh(const Vector<PlacedBody, 1> &bodies, bool list, uint64_t most = shape::kMostCopies)
{
  PlacedMesh m;
  string why;
  UT_CHECK(shape::build_placed_mesh({bodies.data(), bodies.size()}, shape::MeshLimits(), m, why,
                                    shape::CopyRule{list, most}));
  UT_CHECK(why.size() == 0);
  return m;
}
inline shape::BodyCopyList copy_list(const PlacedMesh &m)
{
  shape::BodyCopyList out;
  string why;
  UT_CHECK(shape::build_body_copies(m, nullptr, out, why) && why.size() == 0);
  return out;
}

/** Whether a mesh with copies and its list draw what the mesh alone does, and whether the same is known of all faces.
 * Gives the mesh with copies. */
inline PlacedMesh check_with_copies(const Vector<PlacedBody, 1> &bodies, double within = 1e-4)
{
  const PlacedMesh alone = placed_mesh(bodies, false);
  PlacedMesh m = placed_mesh(bodies, true);
  UT_CHECK(alone.copies.size() == 0 && alone.kinds.size() == 0 && alone.kinds_with_rooms == 0);
  UT_CHECK(m.faces == alone.faces && m.wires == alone.wires && m.placements.size() == alone.placements.size());
  UT_CHECK(is_sound(m, 0.5));
  UT_CHECK(same_drawn(all_drawn(m, copy_list(m)), all_drawn(alone, shape::BodyCopyList()), within));
  int wrong = 0;
  std::set<PersistentId> keys;
  for (size_t i = 0; i < m.copies.size(); i++) {
    const shape::BodyCopy &c = m.copies[i];
    wrong += m.copy_at(c.placement) != &c || !keys.insert(c.key).second;
    wrong += i > 0 && m.copies[i - 1].placement >= c.placement;
  }
  for (size_t i = 0; i < m.placements.size(); i++) {
    const auto &a = m.placements[i], &b = alone.placements[i];
    wrong += a.first_face != b.first_face || a.id != b.id || a.body.get() != b.body.get();
  }
  for (uint32_t n = 0; n < m.faces; n++) {
    const shape::FaceFacts a = shape::face_facts(m, n), b = shape::face_facts(alone, n);
    wrong += a.name != b.name || a.material != b.material || std::fabs(a.area - b.area) > 1e-3 * b.area;
    for (int c = 0; c < 3; c++) {
      wrong += std::fabs(a.normal[c] - b.normal[c]) > 1e-6;
    }
  }
  UT_CHECK(wrong == 0);
  /* to the last bit, as a pick depends on it */
  double lo[3], hi[3];
  m.whole_box(lo, hi);
  UT_CHECK(std::equal(lo, lo + 3, alone.lo) && std::equal(hi, hi + 3, alone.hi));
  return m;
}

/** A prism that stands on a polygon, 4 * sides - 4 triangles. The roof is a point if @p roof isn't 0, which gives 2
 * more. @p loose adds triangles that enclose nothing. */
inline Mesh post(int sides, double radius, double roof = 0, int loose = 0)
{
  Plan plan;
  for (int i = 0; i < sides; i++) {
    const double a = 6.283185307179586 * i / sides;
    plan.push_back({radius * std::cos(a), radius * std::sin(a)});
  }
  Mesh m = prism(plan, 0, 4);
  if (roof > 0) {
    m.faces.pop_back();
    m.points.push_back({0, 0, 4 + roof});
    for (int i = 0; i < sides; i++) {
      m.add({sides + i, sides + (i + 1) % sides, 2 * sides}, "top");
    }
  }
  for (int i = 0; i < loose; i++) {
    const int at = int(m.points.size());
    const double x = 2 * radius + i;
    m.points.push_back({x, 0, 1});
    m.points.push_back({x + 0.5, 0, 1});
    m.points.push_back({x, 0.5, 1});
    m.faces.push_back({{{at, at + 1, at + 2}}, 0, 0, "loose"});
  }
  return m;
}

/** What a test says of a body beside its shape. @p node: bodies of different nodes have different ids and classes of
 * faces. @p materials: a name for each class, or none. */
inline ObjectPtr body_of(const Mesh &m, int node = 0, const std::map<std::string, std::string> &materials = {})
{
  BodyParts parts = parts_from(m);
  const auto other = [&](PersistentId &id) {
    id = id == PersistentId() ? id : ident::derive(ident::tag::TestOnly, "node", node, id);
  };
  for (auto &v : parts.vertices) {
    other(v.id);
  }
  for (auto &space : parts.inside) {
    other(space.first);
  }
  std::map<std::string, uint32_t> number; /* of each name of a material, once */
  std::vector<std::string> own;
  for (const string &name : parts.classes) {
    const auto found = materials.find(name.c_str());
    own.push_back(found == materials.end() ? "" : found->second);
    number[own.back()] = 0;
  }
  parts.materials.clear();
  for (auto &[name, at] : number) {
    at = uint32_t(parts.materials.size());
    parts.materials.append(name.c_str());
  }
  for (auto &f : parts.faces) {
    other(f.id);
    other(f.side[0]);
    other(f.side[1]);
    f.material = number[own[f.name]];
  }
  for (string &name : parts.classes) {
    name = (std::string(name.c_str()) + "_" + std::to_string(node)).c_str();
  }
  Body body;
  uint32_t bent = 0;
  shape::BodyFault fault;
  if (!shape::build_body(std::move(parts), body, bent, fault)) {
    fprintf(stderr, "a body can't be built: fault %d, %s\n", int(fault.kind), fault.text.c_str());
    exit(1);
  }
  return make_object(std::move(body));
}

inline Frame turned_at(double x, double y, double z, double degrees)
{
  Frame f = frame_at(x, y, z);
  const double half = degrees * 3.14159265358979323846 / 360;
  f.turn[0] = std::cos(half);
  f.turn[3] = std::sin(half);
  return f;
}

inline PlacedBody stands(const ObjectPtr &body, int id, const Frame &f, bool mirrored = false,
                         const std::string &material = "", double scale = 1)
{
  PlacedBody b;
  b.body = body;
  b.id = test_id("placement", id);
  b.matrix = placement_matrix(f, mirrored, scale);
  b.mirrored = mirrored;
  b.scale = scale;
  b.material = material.c_str();
  return b;
}

} // namespace ubertopo::test
