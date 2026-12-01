#pragma once

/* Checks Editor::find_id against a scan of the complex (plan
 * 2026-11-30-datapath-undo §3.3.1, D1): for every ID held by a live vertex,
 * edge or face, the count of holders, and the row when there is one. Stale
 * entries for IDs no live element holds are caught by index_consistent(),
 * which compares the maintained index with a rebuilt one. */

#include <cstdio>
#include <map>

#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::test {

template <geom::CoordType C> bool id_lookup_matches(const topo::Editor<C> &ed, const topo::Complex<C> &k)
{
  using topo::Grp;
  struct Seen {
    uint32_t count = 0;
    uint32_t row = 0;
  };
  bool ok = true;
  auto check = [&](Grp g, const auto &elems, const auto &ids) {
    std::map<ident::PersistentId, Seen> scan;
    elems.for_each_live([&](uint32_t i) {
      if (ids[i] == ident::kNoId) {
        return;
      }
      Seen &s = scan[ids[i]];
      s.count++;
      s.row = i;
    });
    for (const auto &[id, s] : scan) {
      const topo::IdLookup got = ed.find_id(g, id);
      if (got.count != s.count || (s.count == 1 && got.row != s.row)) {
        fprintf(stderr, "  find_id(group %u): count %u row %u, expected count %u row %u\n", unsigned(g),
                got.count, got.row, s.count, s.row);
        ok = false;
      }
    }
  };
  check(Grp::Verts, k.verts, k.verts.template get<".id">());
  check(Grp::Edges, k.edges, k.edges.template get<".id">());
  check(Grp::Faces, k.faces, k.faces.template get<".id">());
  return ok;
}

} // namespace ubertopo::test
