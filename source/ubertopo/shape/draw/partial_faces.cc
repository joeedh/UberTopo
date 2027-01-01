#include "ubertopo/shape/draw/partial_faces.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

/* Of length 1. A triangle without an area can't be seen, so any normal will do. */
static void normal_of(const double *const (&p)[3], float (&out)[3])
{
  double u[3], v[3];
  for (int a = 0; a < 3; a++) {
    u[a] = p[1][a] - p[0][a];
    v[a] = p[2][a] - p[0][a];
  }
  const double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
  const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  for (int a = 0; a < 3; a++) {
    out[a] = length > 0 ? float(n[a] / length) : float(a == 2);
  }
}

bool build_partial_mesh(const proc::PartialMesh &from, const MeshLimits &limits, PlacedMesh &out, string &why)
{
  const size_t triangles = from.triangle_count();
  const auto material_of = [&](size_t t) {
    return from.faulty[t] ? std::string_view(kFaultMaterial) : proc::view(from.parts[from.part[t]].material);
  };
  Vector<std::string_view> names;
  Vector<uint8_t> used;
  used.resize(from.parts.size());
  std::fill(used.begin(), used.end(), uint8_t(0));
  bool any_faulty = false;
  for (size_t t = 0; t < triangles; t++) {
    any_faulty = any_faulty || from.faulty[t];
    used[from.part[t]] |= !from.faulty[t];
  }
  if (any_faulty) {
    names.append(kFaultMaterial);
  }
  for (size_t p = 0; p < size_t(from.parts.size()); p++) {
    if (used[p]) {
      names.append(proc::view(from.parts[p].material));
    }
  }
  std::sort(names.begin(), names.end());
  names.resize(size_t(std::unique(names.begin(), names.end()) - names.begin()));
  if (3 * triangles > limits.vertices || 3 * triangles > limits.indices || names.size() > limits.materials) {
    why = "the partial result is too large to be drawn";
    return false;
  }

  /* The triangles of each material follow each other, in their order. */
  const auto number_of = [&](size_t t) {
    return uint32_t(std::lower_bound(names.begin(), names.end(), material_of(t)) - names.begin());
  };
  Vector<uint32_t> number, next;
  number.resize(triangles);
  next.resize(names.size() + 1);
  std::fill(next.begin(), next.end(), 0u);
  for (size_t t = 0; t < triangles; t++) {
    number[t] = number_of(t);
    next[number[t] + 1]++;
  }
  for (size_t m = 0; m < size_t(names.size()); m++) {
    next[m + 1] += next[m];
    out.materials.append(proc::make_string(names[m]));
    DrawnFaces::Part part;
    part.first_vertex = part.first_index = 3 * next[m];
    part.face = PlacedMesh::kNoFace;
    part.material = uint32_t(m);
    out.parts.append(part);
  }
  out.positions.resize(9 * triangles);
  out.normals.resize(9 * triangles);
  out.indices.resize(3 * triangles);
  for (int a = 0; a < 3; a++) {
    out.lo[a] = HUGE_VAL;
    out.hi[a] = -HUGE_VAL;
  }
  for (size_t t = 0; t < triangles; t++) {
    const uint32_t first = 3 * next[number[t]]++;
    const double *p[3];
    for (int i = 0; i < 3; i++) {
      p[i] = from.vertices[from.corners[3 * t + i]].at;
    }
    float normal[3];
    normal_of(p, normal);
    for (int i = 0; i < 3; i++) {
      out.indices[first + i] = first + uint32_t(i);
      for (int a = 0; a < 3; a++) {
        const float stored = float(p[i][a]);
        if (!std::isfinite(stored)) {
          why = "the partial result has a point that is too far away to be drawn";
          return false;
        }
        out.positions[3 * size_t(first + i) + a] = stored;
        out.normals[3 * size_t(first + i) + a] = normal[a];
        out.lo[a] = std::min({out.lo[a], p[i][a], double(stored)});
        out.hi[a] = std::max({out.hi[a], p[i][a], double(stored)});
      }
    }
  }
  return true;
}

} // namespace ubertopo::shape
