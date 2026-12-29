#pragma once

/* RegionBuilder: nesting. Included only by regions.cc. */

#include <algorithm>

#include "ubertopo/topo/regions/region_builder.h"

namespace ubertopo::topo::region_detail {

template <geom::CoordType C>
int RegionBuilder<C>::test_point(uint32_t a,
                                 std::span<const uint32_t> va,
                                 std::span<const uint32_t> vb,
                                 Point &p)
{
  for (uint32_t v : va) {
    if (!std::binary_search(vb.begin(), vb.end(), v)) {
      p = k_.pos(VertRef(v));
      return 0;
    }
  }
  FaceTess<C> tess;
  for (uint32_t s : shell_sides_[a]) {
    /* a face without T(f) has no triangles here and is skipped. Not a face of
     * B: candidates share none */
    tess.build(k_, FaceRef(s / 2), sk_);
    const bool found = face_interior_points<C>(tess, [&](const Point &x) {
      p = x;
      return true;
    });
    if (found) {
      return 2;
    }
  }
  return -1;
}

/* Innermost containing outer shell of each cavity and sheet shell A. */
template <geom::CoordType C> bool RegionBuilder<C>::nest()
{
  const uint32_t S = uint32_t(shell_.size());
  util::Vector<uint32_t> outers, inner;
  for (uint32_t sh = 0; sh < S; sh++) {
    (shell_[sh].kind == Outer ? outers : inner).append(sh);
  }
  const int n = int(inner.size());
  /* the outer shells each A is tested against, in shell order */
  util::Vector<util::Vector<uint32_t>> cand;
  cand.resize(size_t(n));
  task::parallel_for_chunks(util::IndexRange(0, n), 16, [&](int, util::IndexRange r) {
    for (int i : r) {
      const uint32_t a = inner[i];
      for (uint32_t b : outers) {
        if (!shell_[b].box.contains(shell_[a].box)) {
          continue;
        }
        /* (a) sharing a face on opposite sides: not inside */
        bool shared = false;
        for (uint32_t s : shell_sides_[a]) {
          if (side_shell_[s ^ 1u] == b) {
            shared = true;
            break;
          }
        }
        if (!shared) {
          cand[i].append(b);
        }
      }
    }
  });
  /* what the tests read of each outer shell, once per shell */
  struct Prep {
    util::Vector<uint32_t> verts;
    SideWinding<C> winding; /* 1 in its enclosed volume; without its fins */
  };
  util::Vector<uint32_t> needed, prep_of;
  prep_of.resize(S);
  for (uint32_t sh = 0; sh < S; sh++) {
    prep_of[sh] = NONE;
  }
  for (int i = 0; i < n; i++) {
    for (uint32_t b : cand[i]) {
      if (prep_of[b] == NONE) {
        prep_of[b] = uint32_t(needed.size());
        needed.append(b);
      }
    }
  }
  util::Vector<Prep> prep;
  prep.resize(needed.size());
  task::parallel_for_chunks(util::IndexRange(0, int(needed.size())), 1, [&](int, util::IndexRange r) {
    FaceTess<C> tess;
    for (int i : r) {
      shell_verts(needed[i], prep[i].verts);
      for (uint32_t s : shell_sides_[needed[i]]) {
        /* A fin has both sides in the shell. They cancel, so no winding needs them, and a point on a fin is as good as
         * any other. An outer shell always has other faces: with fins alone it encloses nothing. */
        if (side_shell_[s ^ 1u] != needed[i]) {
          prep[i].winding.add(k_, s, sk_, tess);
        }
      }
      prep[i].winding.finish();
    }
  });
  struct Result {
    int32_t err = -1;
    uint32_t tests = 0;
  };
  util::Vector<Result> result;
  result.resize(size_t(n));
  task::parallel_for_chunks(util::IndexRange(0, n), 16, [&](int, util::IndexRange r) {
    util::Vector<uint32_t> va;
    for (int i : r) {
      const uint32_t a = inner[i];
      uint32_t &parent = shell_[a].parent;
      parent = NONE;
      if (cand[i].size() == 0) {
        continue;
      }
      shell_verts(a, va);
      for (uint32_t b : cand[i]) {
        const Prep &pb = prep[prep_of[b]];
        /* (b) a test point of A off B */
        Point p;
        const int scale = test_point(a, std::span<const uint32_t>(va.data(), va.size()),
                                     std::span<const uint32_t>(pb.verts.data(), pb.verts.size()), p);
        if (scale < 0) {
          result[i].err = int32_t(RegionCode::NoTestPoint);
          break;
        }
        const WindingResult rr = pb.winding.winding(p, scale);
        result[i].tests++;
        if (rr.status == WindingStatus::Boundary) {
          result[i].err = int32_t(RegionCode::TouchingShell);
          break;
        }
        if (rr.status != WindingStatus::Ok) {
          result[i].err = int32_t(RegionCode::NestingDegenerate);
          break;
        }
        if (rr.winding != 0 && (parent == NONE || shell_[b].vol.smaller_than(shell_[parent].vol))) {
          parent = b;
        }
      }
    }
  });
  for (int i = 0; i < n; i++) {
    report_.ray_tests += result[i].tests;
    if (result[i].err >= 0) {
      report_.add(RegionCode(result[i].err), inner[i]);
    }
  }
  return report_.ok();
}

} // namespace ubertopo::topo::region_detail
