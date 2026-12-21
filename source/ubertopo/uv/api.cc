/* The UV API (api.h). */

#include "ubertopo/uv/api.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ubertopo/uv/layout.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::float2;

/* The entry points turn an exception into Internal (api.h's guarantees).
 * A host that builds with exceptions off (forgedcc: /EHs-c-) can't throw
 * one, so the try and catch compile to a plain block there. */
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
#  define UT_UNWRAP_TRY try
#  define UT_UNWRAP_CATCH_ALL catch (...)
#else
#  define UT_UNWRAP_TRY if (true)
#  define UT_UNWRAP_CATCH_ALL else
#endif

const char *unwrap_code_name(UnwrapCode c)
{
  switch (c) {
    case UnwrapCode::Ok: return "Ok";
    case UnwrapCode::NoLayout: return "NoLayout";
    case UnwrapCode::TooLarge: return "TooLarge";
    case UnwrapCode::BadFace: return "BadFace";
    case UnwrapCode::EditRefused: return "EditRefused";
    case UnwrapCode::Internal: return "Internal";
  }
  return "?";
}

namespace {

/** @p faces sorted and de-duplicated into @p out; false (with @p bad) if a
 * row isn't a live face. */
bool scope_of(const topo::ComplexBase &k, std::span<const uint32_t> faces, util::Vector<uint32_t> &out,
              uint32_t &bad)
{
  out.clear();
  for (const uint32_t f : faces) {
    if (f >= k.faces.capacity() || !k.faces.live(f)) {
      bad = f;
      return false;
    }
    out.append(f);
  }
  out.sort();
  int n = 0;
  for (int i = 0; i < out.size(); i++) {
    if (n == 0 || out[i] != out[n - 1]) {
      out[n++] = out[i];
    }
  }
  out.resize(n);
  return true;
}

/** The checks both paths make before anything else: the layout and the
 * scope. */
UnwrapCode precheck(const topo::ComplexBase &k, const UnwrapOptions &opt, std::span<const uint32_t> faces,
                    util::Vector<uint32_t> &scope, UnwrapReport &rep)
{
  if (!has_layout(k, opt.layout)) {
    return UnwrapCode::NoLayout;
  }
  if (!scope_of(k, faces, scope, rep.bad_face)) {
    return UnwrapCode::BadFace;
  }
  return UnwrapCode::Ok;
}

void debug_check(const UnwrapPlan &p)
{
#ifndef NDEBUG
  for (const float2 &v : p.coord) {
    if (!finite_uv(v) && !is_unset_uv(v)) {
      fprintf(stderr, "ubertopo::uv::unwrap: a non-finite UV in the write set\n");
      abort();
    }
  }
#else
  (void)p;
#endif
}

/** The bulk applier: direct column writes. */
void apply_bulk(topo::ComplexBase &k, std::string_view layout, const UnwrapPlan &p)
{
  debug_check(p);
  auto *coord = find<"coord">(k, layout);
  for (int i = 0; i < p.coord_rows.size(); i++) {
    coord->set(p.coord_rows[i], p.coord[i]);
  }
  auto *seam = p.need_seam ? ensure<"seam">(k, layout) : nullptr;
  auto *chart = p.need_chart ? ensure<"chart">(k, layout) : nullptr;
  auto *page = p.need_page ? ensure<"page">(k, layout) : find<"page">(k, layout);
  if (seam) {
    for (int i = 0; i < p.seam_rows.size(); i++) {
      seam->set(p.seam_rows[i], p.seam[i]);
    }
  }
  if (chart) {
    for (int i = 0; i < p.chart_rows.size(); i++) {
      chart->set(p.chart_rows[i], p.chart[i]);
    }
  }
  if (page) {
    for (int i = 0; i < p.page_rows.size(); i++) {
      page->set(p.page_rows[i], p.page[i]);
    }
  }
}

template <util::StrLiteral R, geom::CoordType C>
topo::EditCode add_column(topo::Editor<C> &ed, std::string_view layout, util::Vector<uint64_t> &ids)
{
  using D = RoleDef<R>;
  const util::string name = UvFamily::column_name<R>(layout);
  uint64_t id = 0;
  const topo::EditCode c = ed.template ensure_column<typename D::column_type>(
      role_grp<R>(), std::string_view(name), D::default_value(), D::flags, &id);
  if (id) {
    ids.append(id);
  }
  return c;
}

template <util::StrLiteral R, geom::CoordType C, typename T>
topo::EditCode bulk_write(topo::Editor<C> &ed, std::string_view layout, const util::Vector<uint32_t> &rows,
                          const util::Vector<T> &vals)
{
  if (rows.size() == 0) {
    return topo::EditCode::Ok;
  }
  const util::string name = UvFamily::column_name<R>(layout);
  const int col = role_group<R>(ed.complex()).index_of(std::string_view(name));
  if (col < 0) {
    return topo::EditCode::BadArgument;
  }
  return ed.set_attr_bulk(role_grp<R>(), uint32_t(col), std::span<const uint32_t>(rows.data(), rows.size()),
                          std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(vals.data()),
                                                   size_t(vals.size()) * sizeof(T)));
}

/** Undoes the barrier transactions @p ids, newest first. */
template <geom::CoordType C> void undo_barriers(topo::Editor<C> &ed, const util::Vector<uint64_t> &ids)
{
  for (int i = ids.size() - 1; i >= 0; i--) {
    ed.undo_expect(ids[i]);
  }
}

} // namespace

template <geom::CoordType C>
UnwrapCode plan_unwrap(const topo::Complex<C> &k, const UnwrapOptions &opt, const topo::TessCache<C> &cache,
                       std::span<const uint32_t> faces, UnwrapResult &out, UnwrapReport &rep)
{
  out = UnwrapResult();
  AutoOptions ao = opt.charting;
  ao.seam.include_apertures = opt.include_apertures;
  const ChartBuildCode bc = unwrap_auto(k, opt.layout, cache, ao, out.seam, &rep.charting, faces);
  if (bc == ChartBuildCode::NoLayout) {
    return UnwrapCode::NoLayout;
  }
  if (bc != ChartBuildCode::Ok) {
    return UnwrapCode::TooLarge;
  }
  const SeamResult &sr = out.seam;
  const ChartSet &fs = sr.charts;
  rep.seam = sr.report;
  rep.flips = sr.flips;
  rep.excluded = fs.excluded;
  rep.charts = fs.chart_count();
  pack(fs, std::span<const float2>(sr.uv.data(), sr.uv.size()), opt.pack, out.pack);
  rep.pack = out.pack.report;
  const util::Vector<float2> &uv = out.pack.uv;

  const uint32_t F = k.faces.capacity();
  util::Vector<uint8_t> in_scope;
  in_scope.resize(int(F));
  if (faces.empty()) {
    k.faces.for_each_live([&](uint32_t f) { in_scope[int(f)] = 1; });
  }
  else {
    for (const uint32_t f : faces) {
      in_scope[int(f)] = 1;
    }
  }
  auto charted = [&](uint32_t f) { return f < uint32_t(fs.chart_of_face.size()) && fs.chart_of_face[int(f)] != topo::NONE; };

  /* charts with a non-finite UV write nothing of their own */
  util::Vector<uint8_t> bad;
  bad.resize(int(fs.chart_count()));
  for (uint32_t c = 0; c < fs.chart_count(); c++) {
    for (uint32_t u = fs.uv_off[int(c)]; u < fs.uv_off[int(c) + 1]; u++) {
      if (!finite_uv(uv[int(u)])) {
        bad[int(c)] = 1;
      }
    }
    rep.nonfinite_charts += bad[int(c)];
  }

  UnwrapPlan &p = out.plan;
  /* coord */
  auto unplaced = [&](uint32_t c) {
    return opt.clear_unplaced && opt.pack.mode != PackMode::None &&
           (c >= uint32_t(out.pack.chart_page.size()) || out.pack.chart_page[int(c)] == topo::NONE);
  };
  for (uint32_t c = 0; c < fs.chart_count(); c++) {
    if (bad[int(c)] || unplaced(c)) {
      continue;
    }
    const ChartView v = fs.chart(c);
    for (uint32_t i = v.corner_begin; i < v.corner_end; i++) {
      p.coord_rows.append(fs.corner_coedge[int(i)]);
      p.coord.append(uv[int(fs.corner_uv[int(i)])]);
    }
  }
  rep.corners_written = uint32_t(p.coord_rows.size());
  if (opt.clear_unplaced) {
    const LayoutView view = LayoutView::of(k, opt.layout);
    for (uint32_t f = 0; f < F; f++) {
      if (!in_scope[int(f)] || (charted(f) && !unplaced(fs.chart_of_face[int(f)]))) {
        continue;
      }
      k.for_each_loop(topo::FaceRef(f), [&](topo::LoopRef l) {
        k.for_each_coedge(l, [&](topo::CoedgeRef co) {
          if (!is_unset_uv(view.uv(co.i)) && !view.is_pinned(co.i)) {
            p.coord_rows.append(co.i);
            p.coord.append(unset_uv());
            rep.corners_cleared++;
          }
        });
      });
    }
  }

  /* chart ids and pages: the scope's faces in row order */
  p.need_chart = opt.write_chart_ids;
  p.need_page = opt.pack.mode != PackMode::None;
  const bool page_out = p.need_page || find<"page">(k, opt.layout) != nullptr;
  if (p.need_chart) {
    const auto *col = find<"chart">(k, opt.layout);
    uint32_t mx = 0;
    bool any = false;
    if (col) {
      k.faces.for_each_live([&](uint32_t f) {
        const uint32_t id = (*col)[f];
        if (!in_scope[int(f)] && id != topo::NONE && (!any || id > mx)) {
          mx = id;
          any = true;
        }
      });
    }
    rep.chart_offset = any ? mx + 1 : 0;
  }
  for (uint32_t f = 0; f < F; f++) {
    if (!in_scope[int(f)]) {
      continue;
    }
    const uint32_t c = charted(f) ? fs.chart_of_face[int(f)] : topo::NONE;
    if (c != topo::NONE && bad[int(c)]) {
      continue;
    }
    rep.faces_written++;
    if (p.need_chart) {
      p.chart_rows.append(f);
      p.chart.append(c == topo::NONE ? topo::NONE : rep.chart_offset + c);
    }
    if (page_out) {
      uint32_t pg = topo::NONE;
      if (c != topo::NONE && c < uint32_t(out.pack.chart_page.size())) {
        const uint32_t pi = out.pack.chart_page[int(c)];
        if (pi != topo::NONE && pi < uint32_t(out.pack.report.page.size())) {
          pg = out.pack.report.page[int(pi)].number;
        }
      }
      p.page_rows.append(f);
      p.page.append(pg);
    }
  }

  /* seams */
  p.need_seam = opt.write_added_seams;
  if (p.need_seam) {
    const LayoutView view = LayoutView::of(k, opt.layout);
    const bool clear = opt.charting.mode == ChartingMode::Auto;
    util::Vector<uint8_t> added;
    added.resize(int(k.edges.capacity()));
    for (const uint32_t e : sr.added_seams()) {
      added[int(e)] = 1;
    }
    util::Vector<uint8_t> seen;
    seen.resize(int(k.edges.capacity()));
    util::Vector<uint32_t> cand;
    for (uint32_t i = 0; i < fs.corner_count(); i++) {
      const uint32_t e = k.edge_of(topo::CoedgeRef(fs.corner_coedge[int(i)])).i;
      if (!seen[int(e)]) {
        seen[int(e)] = 1;
        cand.append(e);
      }
    }
    cand.sort();
    for (const uint32_t e : cand) {
      bool all_in = true, boundary = false;
      k.for_each_radial(topo::EdgeRef(e), [&](topo::CoedgeRef co) {
        const uint32_t f = k.face_of(co).i;
        all_in = all_in && charted(f);
        boundary = boundary || (!in_scope[int(f)] && k.faces.live(f));
        return true;
      });
      const bool cur = view.is_seam(e);
      bool now = cur;
      if (clear && all_in) {
        now = false;
      }
      if (added[int(e)] || boundary) {
        now = true;
      }
      if (now != cur) {
        p.seam_rows.append(e);
        p.seam.append(uint8_t(now));
        (now ? rep.seams_set : rep.seams_cleared)++;
      }
    }
  }
  return UnwrapCode::Ok;
}

template <geom::CoordType C>
UnwrapCode unwrap(topo::Complex<C> &k, const UnwrapOptions &opt, UnwrapReport &rep, std::span<const uint32_t> faces,
                  const std::type_identity_t<topo::TessCache<C>> *cache, UnwrapResult *keep)
{
  rep = UnwrapReport();
  UT_UNWRAP_TRY {
    util::Vector<uint32_t> scope;
    rep.code = precheck(k, opt, faces, scope, rep);
    if (rep.code != UnwrapCode::Ok) {
      return rep.code;
    }
    topo::TessCache<C> own;
    const topo::TessCache<C> *tc = cache;
    if (!tc || !tc->current(k)) {
      own.build(k);
      tc = &own;
      rep.private_cache = true;
    }
    UnwrapResult local;
    UnwrapResult &r = keep ? *keep : local;
    rep.code = plan_unwrap(k, opt, *tc, std::span<const uint32_t>(scope.data(), scope.size()), r, rep);
    if (rep.code != UnwrapCode::Ok) {
      return rep.code;
    }
    apply_bulk(k, opt.layout, r.plan);
  }
  UT_UNWRAP_CATCH_ALL {
    rep.code = UnwrapCode::Internal;
  }
  return rep.code;
}

template <geom::CoordType C>
UnwrapCode unwrap(topo::Editor<C> &ed, const UnwrapOptions &opt, UnwrapReport &rep, std::span<const uint32_t> faces,
                  UnwrapResult *keep)
{
  rep = UnwrapReport();
  util::Vector<uint64_t> barriers;
  const auto depth0 = ed.depth();
  UT_UNWRAP_TRY {
    topo::Complex<C> &k = ed.complex();
    util::Vector<uint32_t> scope;
    rep.code = precheck(k, opt, faces, scope, rep);
    if (rep.code != UnwrapCode::Ok) {
      return rep.code;
    }
    if (k.frozen()) {
      rep.edit.code = topo::EditCode::Frozen;
      rep.code = UnwrapCode::EditRefused;
      return rep.code;
    }
    /* the columns first, as barriers: a refusal here (OpenTransaction)
     * writes nothing; the plan reads them as the bulk path reads them
     * missing (all default) */
    auto refused = [&](topo::EditCode c) {
      if (c == topo::EditCode::Ok) {
        return false;
      }
      rep.edit = ed.report();
      rep.edit.code = c;
      undo_barriers(ed, barriers);
      rep.code = UnwrapCode::EditRefused;
      return true;
    };
    if ((opt.write_added_seams && refused(add_column<"seam">(ed, opt.layout, barriers))) ||
        (opt.write_chart_ids && refused(add_column<"chart">(ed, opt.layout, barriers))) ||
        (opt.pack.mode != PackMode::None && refused(add_column<"page">(ed, opt.layout, barriers))))
    {
      return rep.code;
    }
    rep.columns_added = uint32_t(barriers.size());
    UnwrapResult local;
    UnwrapResult &r = keep ? *keep : local;
    const UnwrapCode pc = plan_unwrap(k, opt, ed.tess(), std::span<const uint32_t>(scope.data(), scope.size()), r,
                                      rep);
    if (pc != UnwrapCode::Ok) {
      undo_barriers(ed, barriers);
      rep.columns_added = 0;
      rep.code = pc;
      return pc;
    }
    const UnwrapPlan &p = r.plan;
    debug_check(p);
    topo::EditCode c = ed.begin("unwrap");
    if (c == topo::EditCode::Ok) {
      c = bulk_write<"coord">(ed, opt.layout, p.coord_rows, p.coord);
      if (c == topo::EditCode::Ok) {
        c = bulk_write<"seam">(ed, opt.layout, p.seam_rows, p.seam);
      }
      if (c == topo::EditCode::Ok) {
        c = bulk_write<"chart">(ed, opt.layout, p.chart_rows, p.chart);
      }
      if (c == topo::EditCode::Ok) {
        c = bulk_write<"page">(ed, opt.layout, p.page_rows, p.page);
      }
      if (c == topo::EditCode::Ok) {
        c = ed.commit(&rep.txn_id);
      }
      else {
        const topo::EditReport keep_rep = ed.report();
        ed.rollback();
        rep.edit = keep_rep;
      }
    }
    if (c != topo::EditCode::Ok) {
      if (rep.edit.code == topo::EditCode::Ok) {
        rep.edit = ed.report();
      }
      rep.edit.code = c;
      undo_barriers(ed, barriers);
      rep.columns_added = 0;
      rep.code = UnwrapCode::EditRefused;
      return rep.code;
    }
    rep.undo_steps = rep.columns_added + (rep.txn_id != 0 ? 1 : 0);
    rep.txns = barriers;
    if (rep.txn_id != 0) {
      rep.txns.append(rep.txn_id);
    }
  }
  UT_UNWRAP_CATCH_ALL {
    while (ed.depth() > depth0) {
      ed.rollback();
    }
    if (rep.txn_id != 0) {
      ed.undo_expect(rep.txn_id);
    }
    undo_barriers(ed, barriers);
    rep = UnwrapReport();
    rep.code = UnwrapCode::Internal;
  }
  return rep.code;
}

#define UT_API_INST(C)                                                                                             \
  template UnwrapCode plan_unwrap<C>(const topo::Complex<C> &, const UnwrapOptions &, const topo::TessCache<C> &, \
                                     std::span<const uint32_t>, UnwrapResult &, UnwrapReport &);                  \
  template UnwrapCode unwrap<C>(topo::Complex<C> &, const UnwrapOptions &, UnwrapReport &,                        \
                                std::span<const uint32_t>, const std::type_identity_t<topo::TessCache<C>> *, UnwrapResult *);           \
  template UnwrapCode unwrap<C>(topo::Editor<C> &, const UnwrapOptions &, UnwrapReport &,                         \
                                std::span<const uint32_t>, UnwrapResult *);
UT_API_INST(double)
UT_API_INST(float)
UT_API_INST(geom::Lattice)
#undef UT_API_INST

} // namespace ubertopo::uv
