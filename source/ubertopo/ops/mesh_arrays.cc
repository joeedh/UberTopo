#include "ubertopo/ops/mesh_arrays.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ubertopo::ops {

namespace util = litestl::util;

const char *arrays_code_name(ArraysCode c)
{
  switch (c) {
    case ArraysCode::Ok:
      return "Ok";
    case ArraysCode::NoVertices:
      return "NoVertices";
    case ArraysCode::NoFaces:
      return "NoFaces";
    case ArraysCode::PositionCount:
      return "PositionCount";
    case ArraysCode::NonFinite:
      return "NonFinite";
    case ArraysCode::TooLarge:
      return "TooLarge";
    case ArraysCode::LoopSizes:
      return "LoopSizes";
    case ArraysCode::FaceLoops:
      return "FaceLoops";
    case ArraysCode::IndexOutOfRange:
      return "IndexOutOfRange";
    case ArraysCode::VertIdCount:
      return "VertIdCount";
    case ArraysCode::FaceIdCount:
      return "FaceIdCount";
    case ArraysCode::ZeroVertId:
      return "ZeroVertId";
    case ArraysCode::ZeroFaceId:
      return "ZeroFaceId";
  }
  return "?";
}

ArraysIssue check_arrays(const MeshArrays &a,
                         std::span<const ident::PersistentId> vert_ids,
                         std::span<const ident::PersistentId> face_ids)
{
  ArraysIssue r;
  auto fail = [&](ArraysCode c, uint64_t index = 0, uint64_t count = 0, uint64_t expected = 0) {
    r = {c, index, count, expected};
    return r;
  };
  if (a.positions.size() % 3 != 0) {
    return fail(ArraysCode::PositionCount, 0, a.positions.size());
  }
  const size_t nv = a.vertex_count();
  if (nv == 0) {
    return fail(ArraysCode::NoVertices);
  }
  if (a.face_count() == 0) {
    return fail(ArraysCode::NoFaces);
  }
  for (size_t i = 0; i < a.positions.size(); i++) {
    if (!std::isfinite(a.positions[int(i)])) {
      return fail(ArraysCode::NonFinite, i / 3);
    }
    if (double x = a.positions[int(i)]; !geom::CoordTraits<double>::to_input(x)) {
      return fail(ArraysCode::TooLarge, i / 3);
    }
  }
  uint64_t corners = 0;
  for (uint32_t s : a.loop_sizes) {
    corners += s;
  }
  if (corners != a.loops.size()) {
    return fail(ArraysCode::LoopSizes, 0, corners, a.loops.size());
  }
  if (!a.face_loops.isEmpty()) {
    uint64_t loops = 0;
    for (uint32_t s : a.face_loops) {
      loops += s;
    }
    if (loops != a.loop_sizes.size()) {
      return fail(ArraysCode::FaceLoops, 0, loops, a.loop_sizes.size());
    }
  }
  for (size_t i = 0; i < a.loops.size(); i++) {
    if (a.loops[int(i)] >= nv) {
      return fail(ArraysCode::IndexOutOfRange, i, a.loops[int(i)], nv);
    }
  }
  if (!vert_ids.empty() && vert_ids.size() != nv) {
    return fail(ArraysCode::VertIdCount, 0, vert_ids.size(), nv);
  }
  if (!face_ids.empty() && face_ids.size() != a.face_count()) {
    return fail(ArraysCode::FaceIdCount, 0, face_ids.size(), a.face_count());
  }
  for (size_t i = 0; i < vert_ids.size(); i++) {
    if (vert_ids[i] == ident::kNoId) {
      return fail(ArraysCode::ZeroVertId, i);
    }
  }
  for (size_t i = 0; i < face_ids.size(); i++) {
    if (face_ids[i] == ident::kNoId) {
      return fail(ArraysCode::ZeroFaceId, i);
    }
  }
  return r;
}

void derive_ids(ident::PersistentId root, std::string_view tag, size_t n, util::Vector<ident::PersistentId> &out)
{
  out.clear();
  out.reserve_exact(n);
  for (size_t i = 0; i < n; i++) {
    out.append(ident::derive_generator(root, tag, uint32_t(i)));
  }
}

template <geom::CoordType C>
bool build_from_arrays(const MeshArrays &a,
                       std::span<const ident::PersistentId> vert_ids,
                       std::span<const ident::PersistentId> face_ids,
                       const topo::BuildPolicy &policy,
                       topo::Complex<C> &out,
                       topo::BuildReport &report)
{
  topo::Builder<C> b;
  const size_t nv = a.vertex_count();
  util::Vector<uint32_t> key;
  key.resize(nv);
  for (size_t i = 0; i < nv; i++) {
    const double *p = &a.positions[int(3 * i)];
    key[int(i)] = b.vertex(vert_ids[i], {C(p[0]), C(p[1]), C(p[2])});
  }
  /* Face f's loops start at loop `l` and corner `c`; the Builder takes vertex keys. */
  util::Vector<uint32_t> keys;
  size_t l = 0, c = 0;
  const size_t nf = a.face_count();
  for (size_t f = 0; f < nf; f++) {
    const size_t nl = a.face_loops.isEmpty() ? 1 : a.face_loops[int(f)];
    size_t corners = 0;
    for (size_t j = 0; j < nl; j++) {
      corners += a.loop_sizes[int(l + j)];
    }
    keys.clear();
    for (size_t j = 0; j < corners; j++) {
      keys.append(key[int(a.loops[int(c + j)])]);
    }
    b.face(face_ids[f], std::span<const uint32_t>(keys.data(), keys.size()),
           std::span<const uint32_t>(a.loop_sizes.data() + l, nl));
    l += nl;
    c += corners;
  }
  return b.build(out, report, policy);
}

void welded_ids(const MeshArrays &a,
                std::span<const ident::PersistentId> vert_ids,
                bool weld_equal_positions,
                util::Vector<ident::PersistentId> &out)
{
  const size_t nv = a.vertex_count();
  out.clear();
  out.reserve_exact(nv);
  for (size_t i = 0; i < nv; i++) {
    out.append(vert_ids[i]);
  }
  if (!weld_equal_positions || nv < 2) {
    return;
  }
  /* Sort by the positions' bytes, as the Builder groups them, and give each run its smallest id. */
  auto pos = [&](size_t i) { return &a.positions[int(3 * i)]; };
  util::Vector<uint32_t> order;
  order.resize(nv);
  for (size_t i = 0; i < nv; i++) {
    order[int(i)] = uint32_t(i);
  }
  std::sort(order.data(), order.data() + nv,
            [&](uint32_t x, uint32_t y) { return std::memcmp(pos(x), pos(y), 3 * sizeof(double)) < 0; });
  for (size_t r = 0; r < nv;) {
    size_t e = r + 1;
    while (e < nv && std::memcmp(pos(order[int(r)]), pos(order[int(e)]), 3 * sizeof(double)) == 0) {
      e++;
    }
    ident::PersistentId least = vert_ids[order[int(r)]];
    for (size_t j = r + 1; j < e; j++) {
      least = std::min(least, vert_ids[order[int(j)]]);
    }
    for (size_t j = r; j < e; j++) {
      out[int(order[int(j)])] = least;
    }
    r = e;
  }
}

template bool build_from_arrays<double>(const MeshArrays &,
                                        std::span<const ident::PersistentId>,
                                        std::span<const ident::PersistentId>,
                                        const topo::BuildPolicy &,
                                        topo::Complex<double> &,
                                        topo::BuildReport &);

} // namespace ubertopo::ops
