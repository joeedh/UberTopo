#pragma once

/* merge_spans: span lists of several complexes on one segment, combined where
 * their bodies overlap (plan 2026-11-24-bvh W8, §4.8, §4.9;
 * docs/design/spatial-queries.md §5).
 *
 * Each list is one complex's spans along the same segment, with t on that
 * segment: for an instance, its spans mapped by its transform. The client
 * ranks each (list, region); in every stretch the covering span of the
 * highest rank wins, equal ranks by the smaller list index. That is the
 * owner's precedence rule, and it needs no instances. A prototype's region 0
 * (the region around the instance) usually ranks lowest, so the host shows
 * through it.
 *
 * Exact on t: boundaries of different lists that are only nearly equal leave
 * a short stretch between them. Stretches no list covers are left out. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/topo/query/span.h"

namespace ubertopo::topo {

/** A stretch of the segment won by one list's span. */
struct MergedSpan {
  uint32_t list = 0; /* the winning list */
  uint32_t span = 0; /* its span, in that list */
  RegionRef region;  /* in that list's complex */
  ident::PersistentId region_id;
  double t0 = 0, t1 = 0;
  /** The face side the stretch is entered through, in list entry_list's
   * complex: the winning span's own entry if it begins here, else the entry
   * of the span that took over in the list that lost. None (entry_list =
   * kNoList) where neither has one: at the start of a list, after a gap. */
  uint32_t entry_list = kNoList;
  FaceRef entry;
  int8_t entry_side = -1;

  static constexpr uint32_t kNoList = 0xffffffffu;
};

enum class MergeStatus : uint8_t {
  Ok,
  BadList, /* a list's spans aren't ordered: t0 <= t1 <= the next t0, finite */
};

struct MergeResult {
  MergeStatus status = MergeStatus::Ok;
  uint32_t list = 0; /* BadList: the first such list */
};

/** Merges @p lists into @p out, by @p rank (uint32_t list, RegionRef region)
 * -> int64_t: higher wins. */
template <typename Rank>
MergeResult merge_spans(std::span<const std::span<const Span>> lists, Rank &&rank, litestl::util::Vector<MergedSpan, 8> &out)
{
  namespace util = litestl::util;
  out.clear();
  MergeResult res;
  util::Vector<double, 32> cuts;
  for (uint32_t l = 0; l < uint32_t(lists.size()); l++) {
    const std::span<const Span> s = lists[l];
    for (size_t i = 0; i < s.size(); i++) {
      const bool ok = std::isfinite(s[i].t0) && std::isfinite(s[i].t1) && s[i].t0 <= s[i].t1 &&
                      (i + 1 == s.size() || s[i].t1 <= s[i + 1].t0);
      if (!ok) {
        res.status = MergeStatus::BadList;
        res.list = l;
        return res;
      }
      cuts.append(s[i].t0);
      cuts.append(s[i].t1);
    }
  }
  std::sort(cuts.begin(), cuts.end());
  cuts.resize(size_t(std::unique(cuts.begin(), cuts.end()) - cuts.begin()));
  util::Vector<size_t, 8> at; /* per list: the first span that may cover the stretch */
  for (size_t l = 0; l < lists.size(); l++) {
    at.append(0);
  }
  /* the span of list l covering [a, next cut], or the list's size: every
   * boundary is a cut, so a span that covers a past it covers the stretch */
  const auto covering = [&](uint32_t l, double a) {
    const std::span<const Span> s = lists[l];
    size_t &i = at[int(l)];
    while (i < s.size() && s[i].t1 <= a) {
      i++;
    }
    return i < s.size() && s[i].t0 <= a ? i : s.size();
  };
  uint32_t prev_list = MergedSpan::kNoList; /* the winner of the stretch before */
  for (int c = 0; c + 1 < int(cuts.size()); c++) {
    const double a = cuts[c], b = cuts[c + 1];
    uint32_t win = MergedSpan::kNoList;
    size_t win_span = 0;
    int64_t best = 0;
    for (uint32_t l = 0; l < uint32_t(lists.size()); l++) {
      const size_t i = covering(l, a);
      if (i == lists[l].size()) {
        continue;
      }
      const int64_t r = int64_t(rank(l, lists[l][i].region));
      if (win == MergedSpan::kNoList || r > best) {
        win = l;
        win_span = i;
        best = r;
      }
    }
    if (win == MergedSpan::kNoList) {
      continue; /* a gap */
    }
    /* a span is contiguous, so if it won the last stretch, that one ends at a */
    if (out.size() && out[int(out.size()) - 1].list == win && out[int(out.size()) - 1].span == uint32_t(win_span)) {
      out[int(out.size()) - 1].t1 = b; /* prev_list is win already */
      continue;
    }
    const Span &w = lists[win][win_span];
    MergedSpan m;
    m.list = win;
    m.span = uint32_t(win_span);
    m.region = w.region;
    m.region_id = w.region_id;
    m.t0 = a;
    m.t1 = b;
    if (w.t0 == a) {
      if (w.entry_side >= 0) {
        m.entry_list = win;
        m.entry = w.entry;
        m.entry_side = w.entry_side;
      }
    }
    else {
      /* the winner covered the stretch before too, so that stretch had a
       * winner, which lost because its list moved on at a */
      const size_t i = covering(prev_list, a);
      if (i < lists[prev_list].size() && lists[prev_list][i].t0 == a && lists[prev_list][i].entry_side >= 0) {
        m.entry_list = prev_list;
        m.entry = lists[prev_list][i].entry;
        m.entry_side = lists[prev_list][i].entry_side;
      }
    }
    out.append(m);
    prev_list = win;
  }
  return res;
}

} // namespace ubertopo::topo
