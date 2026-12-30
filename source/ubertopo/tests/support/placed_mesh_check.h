#pragma once

/* Compares a mesh of placed bodies (shape/draw/placed_mesh.h) with the faces of the bodies, which are read and measured
 * here by another way: loops of whole steps instead of triangles. And writes such a mesh as JSON for pictures. */

#include "proc_building_proof.h"

#include "ubertopo/shape/draw/placed_mesh.h"

namespace ubertopo::test {

using shape::PlacedBody;
using shape::PlacedMesh;

/** Of all faces with one material. */
struct SurfaceSums {
  double area = 0;
  /** What the faces add to the volume that they enclose, behind them. */
  double volume = 0;
  int triangles = 0;

  bool near(const SurfaceSums &b) const
  {
    return triangles == b.triangles && std::fabs(area - b.area) <= 1e-5 * (1 + b.area) &&
           std::fabs(volume - b.volume) <= 1e-4 * (1 + b.area);
  }
};
using SumsByMaterial = std::map<std::string, SurfaceSums>;

inline void add_corner(const double a[3], const double b[3], double n[3])
{
  for (int c = 0; c < 3; c++) {
    const int d = (c + 1) % 3, e = (c + 2) % 3;
    n[c] += (a[d] * b[e] - a[e] * b[d]) / 2;
  }
}

/** Whether a face has to be drawn from behind: its front is in a space that is solid, and its back is not in one, but
 * outside or in an empty space. The spaces are found by their ids. */
inline bool seen_from_behind(const topo::Complex<geom::Lattice> &k, const BodyFace &face)
{
  const auto *said = topo::occupancy_column(k);
  const auto is = [&](int side, topo::Occupancy what) {
    bool found = false;
    k.regions.for_each_live([&](uint32_t r) {
      found = found || (r != 0 && k.regions.get<".id">()[r] == face.region[side] && (*said)[r] == uint8_t(what));
    });
    return found;
  };
  const bool open = face.region[1] == k.regions.get<".id">()[0];
  return said && is(0, topo::Occupancy::Solid) && (open || is(1, topo::Occupancy::Empty));
}

/** From the loops of the bodies' faces, as they have to be drawn. */
inline SumsByMaterial sums_of_bodies(std::span<const PlacedBody> bodies)
{
  SumsByMaterial out;
  for (const PlacedBody &b : bodies) {
    for (const auto &[id, face] : faces_of(b.content().k, b.content())) {
      const bool other_way = b.mirrored != seen_from_behind(b.content().k, face);
      double n[3] = {0, 0, 0}, on[3] = {0, 0, 0};
      int corners = 0;
      for (const auto &loop : face.loops) {
        std::vector<std::array<double, 3>> at;
        for (const Point3 &p : loop) {
          const double own[3] = {double(p[0]) / 8192, double(p[1]) / 8192, double(p[2]) / 8192};
          at.emplace_back();
          b.matrix.point(own, at.back().data());
        }
        for (size_t i = 0; i < at.size(); i++) {
          const auto &p = at[i], &q = at[(i + 1) % at.size()];
          other_way ? add_corner(q.data(), p.data(), n) : add_corner(p.data(), q.data(), n);
        }
        std::copy_n(at[0].data(), 3, on);
        corners += int(loop.size());
      }
      SurfaceSums &sum = out[face.material.empty() ? b.material.c_str() : face.material];
      sum.area += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      sum.volume += (n[0] * on[0] + n[1] * on[1] + n[2] * on[2]) / 3;
      sum.triangles += corners + 2 * (int(face.loops.size()) - 1) - 2;
    }
  }
  return out;
}

/** From triangles, as a host has them. @p material gives the name for a triangle. */
template <typename Name>
SumsByMaterial sums_of_triangles(std::span<const float> positions, std::span<const uint32_t> indices, Name &&material)
{
  SumsByMaterial out;
  for (size_t t = 0; t < indices.size() / 3; t++) {
    double p[3][3], n[3] = {0, 0, 0};
    for (int i = 0; i < 3; i++) {
      for (int c = 0; c < 3; c++) {
        p[i][c] = positions[3 * indices[3 * t + i] + c];
      }
    }
    for (int i = 0; i < 3; i++) {
      add_corner(p[i], p[(i + 1) % 3], n);
    }
    SurfaceSums &sum = out[material(uint32_t(t))];
    sum.area += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    sum.volume += (n[0] * p[0][0] + n[1] * p[0][1] + n[2] * p[0][2]) / 3;
    sum.triangles++;
  }
  return out;
}
inline SumsByMaterial sums_of_mesh(const PlacedMesh &m)
{
  size_t part = 0;
  return sums_of_triangles({m.positions.data(), m.positions.size()}, {m.indices.data(), m.indices.size()},
                           [&](uint32_t t) {
                             while (m.index_end(part) <= 3 * t) {
                               part++;
                             }
                             return std::string(m.materials[m.parts[part].material].c_str());
                           });
}

inline bool same_sums(const SumsByMaterial &a, const SumsByMaterial &want)
{
  bool same = a.size() == want.size();
  for (const auto &[name, sum] : want) {
    const auto found = a.find(name);
    same = same && found != a.end() && found->second.near(sum);
  }
  if (!same) {
    for (const auto *sums : {&a, &want}) {
      fprintf(stderr, sums == &a ? "the mesh:\n" : "wanted:\n");
      for (const auto &[name, sum] : *sums) {
        fprintf(stderr, "  \"%s\" %.6f m2, %.6f m3, %d triangles\n", name.c_str(), sum.area, sum.volume,
                sum.triangles);
      }
    }
  }
  return same;
}
/** `brick 436.48, wood 2.42`: the area of each material. */
inline std::string areas_text(const SumsByMaterial &sums)
{
  std::string out;
  for (const auto &[name, sum] : sums) {
    char text[80];
    snprintf(text, sizeof(text), "%s%s %.2f", out.empty() ? "" : ", ", name.c_str(), sum.area);
    out += text;
  }
  return out;
}

/** What holds for every mesh: the ranges of its parts, normals that fit the triangles, bounds, sorted names that are
 * all used, and the meaning of each number. @p least is the smallest cosine between a normal and its triangle's: a
 * curved face needs a smaller one. */
inline bool is_sound(const PlacedMesh &m, double least = 0.999)
{
  bool good = m.vertex_count() * size_t(3) == m.positions.size() && m.normals.size() == m.positions.size();
  std::vector<bool> used(m.materials.size());
  double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
  uint32_t vertex = 0, index = 0, face = 0;
  for (size_t i = 0; i < m.parts.size(); i++) {
    const PlacedMesh::Part &p = m.parts[i];
    good = good && p.first_vertex == vertex && p.first_index == index && (i == 0 || p.face > face) && p.face < m.faces;
    vertex = m.vertex_end(i);
    index = m.index_end(i);
    face = p.face;
    good = good && p.material < m.materials.size() && index > p.first_index && index % 3 == 0;
    if (!good) {
      return false;
    }
    used[p.material] = true;
    const auto has_length_1 = [](const float *n) {
      return std::fabs(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] - 1) < 1e-6;
    };
    good = has_length_1(p.normal);
    bool bent = false; /* then the face's own normal is only a mean */
    for (uint32_t v = p.first_vertex; v < vertex; v++) {
      const float *own = m.normals.data() + 3 * size_t(v);
      good = good && has_length_1(own);
      bent = bent || !std::equal(own, own + 3, p.normal);
    }
    double whole[3] = {0, 0, 0}; /* of all triangles: a mean has to look to the same side */
    for (uint32_t t = p.first_index; t < index; t += 3) {
      double at[3][3], own[3] = {0, 0, 0};
      for (int k = 0; k < 3; k++) {
        const uint32_t v = m.indices[t + k];
        good = good && v >= p.first_vertex && v < vertex;
        for (int c = 0; good && c < 3; c++) {
          at[k][c] = m.positions[3 * v + c];
        }
      }
      if (!good) {
        return false;
      }
      for (int k = 0; k < 3; k++) {
        add_corner(at[k], at[(k + 1) % 3], own);
        add_corner(at[k], at[(k + 1) % 3], whole);
      }
      const double area = std::sqrt(own[0] * own[0] + own[1] * own[1] + own[2] * own[2]);
      const auto fits = [&](const float *n) { return own[0] * n[0] + own[1] * n[1] + own[2] * n[2] > least * area; };
      good = area > 0 && (bent || fits(p.normal));
      for (int k = 0; k < 3; k++) {
        good = good && fits(m.normals.data() + 3 * size_t(m.indices[t + k]));
      }
    }
    good = good && whole[0] * p.normal[0] + whole[1] * p.normal[1] + whole[2] * p.normal[2] > 0;
    const PlacedMesh::Face f = m.face(p.face);
    good = good && f.placement >= 0 && f.placement_id == m.placements[f.placement].id;
    const auto &k = static_cast<const Body &>(*m.placements[f.placement].body).k;
    good = good && m.placements[f.placement].first_face + f.row == p.face;
    good = good && k.face_id(topo::FaceRef(f.row)) == f.face_id && m.number(f.placement, f.row) == p.face;
  }
  for (size_t i = 0; i < m.positions.size(); i++) {
    lo[i % 3] = std::min(lo[i % 3], double(m.positions[i]));
    hi[i % 3] = std::max(hi[i % 3], double(m.positions[i]));
  }
  for (int c = 0; c < 3 && m.positions.size() > 0; c++) {
    /* far away the floats themselves are farther apart than 1 mm */
    const double within = std::max(1e-3, std::max(std::fabs(m.lo[c]), std::fabs(m.hi[c])) / (1 << 23));
    good = good && m.lo[c] <= lo[c] && m.hi[c] >= hi[c] && lo[c] - m.lo[c] < within && m.hi[c] - hi[c] < within;
  }
  for (size_t i = 0; i < used.size(); i++) {
    good = good && used[i] && (i == 0 || std::string(m.materials[i - 1].c_str()) < m.materials[i].c_str());
  }
  const int count = int(m.placements.size());
  good = good && m.number(-1, 0) == PlacedMesh::kNoFace && m.number(count, 0) == PlacedMesh::kNoFace;
  const uint32_t after = count > 0 ? m.faces - m.placements[count - 1].first_face : 0;
  good = good && (count == 0 || m.number(count - 1, after) == PlacedMesh::kNoFace);
  return good && vertex == m.vertex_count() && index == m.indices.size() && m.face(m.faces).placement == -1;
}

/** Whether a point is inside the drawn faces of one placement: a ray from there meets them an odd number of times. The
 * fronts aren't asked, as they are what is tested. */
inline bool is_inside(const PlacedMesh &m, int placement, const double at[3])
{
  /* a direction in which no edge of these graphs lies */
  const double dir[3] = {0.3183, 0.5772, 0.7521};
  bool inside = false;
  for (size_t p = 0; p < m.parts.size(); p++) {
    if (m.face(m.parts[p].face).placement != placement) {
      continue;
    }
    for (uint32_t i = m.parts[p].first_index; i < m.index_end(p); i += 3) {
      double e[2][3], s[3], h[3], q[3];
      const float *a = &m.positions[3 * size_t(m.indices[i])];
      for (int c = 0; c < 3; c++) {
        e[0][c] = double(m.positions[3 * size_t(m.indices[i + 1]) + c]) - a[c];
        e[1][c] = double(m.positions[3 * size_t(m.indices[i + 2]) + c]) - a[c];
        s[c] = at[c] - a[c];
      }
      const auto cross = [](const double *x, const double *y, double *out) {
        for (int c = 0; c < 3; c++) {
          out[c] = x[(c + 1) % 3] * y[(c + 2) % 3] - x[(c + 2) % 3] * y[(c + 1) % 3];
        }
      };
      const auto dot = [](const double *x, const double *y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
      cross(dir, e[1], h);
      cross(s, e[0], q);
      const double det = dot(e[0], h), u = dot(s, h) / det, v = dot(dir, q) / det;
      if (det != 0 && u >= 0 && v >= 0 && u + v <= 1 && dot(e[1], q) / det > 0) {
        inside = !inside;
      }
    }
  }
  return inside;
}

/** The mesh in dump_shape()'s format (shape_dump.h), with a face for each triangle. */
inline std::string mesh_json(const PlacedMesh &m)
{
  std::string points, faces;
  char text[160];
  for (size_t i = 0; i < m.positions.size(); i += 3) {
    snprintf(text, sizeof(text), "%s[%.7g, %.7g, %.7g]", i > 0 ? ",\n" : "", m.positions[i], m.positions[i + 1],
             m.positions[i + 2]);
    points += text;
  }
  for (size_t p = 0; p < m.parts.size(); p++) {
    for (uint32_t t = m.parts[p].first_index; t < m.index_end(p); t += 3) {
      snprintf(text, sizeof(text), "%s{\"loops\": [[%u, %u, %u]], ", t > 0 ? ",\n" : "", m.indices[t], m.indices[t + 1],
               m.indices[t + 2]);
      faces += text;
      snprintf(text, sizeof(text), "\"class\": \"\", \"material\": \"%s\", \"number\": 0}",
               m.materials[m.parts[p].material].c_str());
      faces += text;
    }
  }
  return "{\"points\": [\n" + points + "],\n\"faces\": [\n" + faces + "]}\n";
}

} // namespace ubertopo::test