#pragma once

/** \file
 * What the operators of ops/ share (extrude.cc, hole.cc): the validation mode
 * they run in, the attribute values a moved element keeps, and a refusal named
 * by id. Included by their .cc files only. */

#include <cstdint>
#include <vector>

#include "litestl/attr/column_base.h"
#include "ubertopo/ops/issue.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/edit/journal.h"
#include "ubertopo/topo/edit/report_element.h"

namespace ubertopo::ops {

/** ValidateMode::OnCommit for the scope's lifetime: an operator passes
 * through states that aren't valid. */
template <geom::CoordType C> struct OnCommitScope {
  topo::Editor<C> &ed;
  topo::ValidateMode before;
  explicit OnCommitScope(topo::Editor<C> &e) : ed(e), before(e.options().validate)
  {
    ed.options().validate = topo::ValidateMode::OnCommit;
  }
  ~OnCommitScope()
  {
    ed.options().validate = before;
  }
  OnCommitScope(const OnCommitScope &) = delete;
  OnCommitScope &operator=(const OnCommitScope &) = delete;
};

/** Runs @p cut, which cuts faces many times in one transaction, with
 * EditorOptions::cycles_at_commit. When all cuts are made or one is refused,
 * @p cut calls Editor::sort_cycles(). If that fails, it rolls back and sets its
 * argument: then it runs again and sorts after each cut, so that the refusal
 * is the one of the first cut that can't be sorted, and names its face. */
template <geom::CoordType C, typename Fn> topo::EditCode cut_sorting_once(topo::Editor<C> &ed, Fn &&cut)
{
  bool &later = ed.options().cycles_at_commit;
  const bool before = later;
  bool again = false;
  later = true;
  topo::EditCode c = cut(again);
  if (again) {
    later = false;
    c = cut(again);
  }
  later = before;
  return c;
}

/** Whether an operator carries a dynamic column's values over to elements made in place of others. It leaves columns
 * alone that hold refs or that UberTopo flags for itself. */
inline bool copies_values(const litestl::attr::ColumnBase &c)
{
  return !c.holds_refs() && c.flags() == litestl::attr::ColumnFlags::None;
}

/** The values of a group's dynamic columns on some rows, read before an edit
 * frees them, and written onto the rows that replace them (`to`, parallel;
 * NONE skips one), for the columns of copies_values(). */
template <geom::CoordType C> struct ValueCopy {
  topo::Grp g;
  std::vector<uint32_t> cols, sizes;
  std::vector<std::vector<uint8_t>> bytes;
  std::vector<uint32_t> to;

  ValueCopy(const topo::Complex<C> &k, topo::Grp grp, const std::vector<uint32_t> &from) : g(grp)
  {
    const litestl::attr::AttrGroup &gr = topo::group_of(k, g);
    for (uint32_t i = gr.builtin_count(); i < gr.column_count(); i++) {
      const litestl::attr::ColumnBase &c = gr.column(i);
      if (!copies_values(c)) {
        continue;
      }
      const uint32_t e = c.elem_size();
      std::vector<uint8_t> b(from.size() * e);
      for (size_t j = 0; j < from.size(); j++) {
        c.get_bytes(from[j], b.data() + j * e);
      }
      cols.push_back(i);
      sizes.push_back(e);
      bytes.push_back(std::move(b));
    }
  }

  topo::EditCode write(topo::Editor<C> &ed) const
  {
    for (size_t ci = 0; ci < cols.size(); ci++) {
      const uint32_t e = sizes[ci];
      std::vector<uint32_t> rows;
      std::vector<uint8_t> b;
      for (size_t j = 0; j < to.size() && (j + 1) * e <= bytes[ci].size(); j++) {
        if (to[j] != topo::NONE) {
          rows.push_back(to[j]);
          b.insert(b.end(), bytes[ci].begin() + j * e, bytes[ci].begin() + (j + 1) * e);
        }
      }
      if (rows.empty()) {
        continue;
      }
      const topo::EditCode c = ed.set_attr_bulk(g, cols[ci], std::span<const uint32_t>(rows.data(), rows.size()),
                                                std::span<const uint8_t>(b.data(), b.size()));
      if (c != topo::EditCode::Ok) {
        return c;
      }
    }
    return topo::EditCode::Ok;
  }
};

/** @p rep as an OpIssue, its element named by id when it is live in @p k. */
template <geom::CoordType C>
OpIssue issue_of(const topo::Complex<C> &k, topo::EditCode c, const topo::EditReport &rep)
{
  const topo::ReportElement e = topo::report_element(k, rep);
  return {c, e.kind, e.id, rep.detail, rep.off};
}

} // namespace ubertopo::ops
