#include "ubertopo/csg/attributes.h"

#include <cstring>

namespace ubertopo::csg {

namespace {

using litestl::attr::AttrGroup;
using litestl::attr::ColumnBase;
using litestl::attr::ColumnFlags;
using litestl::attr::MixContext;
using litestl::attr::MixPolicy;
using litestl::attr::ValidatedMixBatch;
using litestl::util::Vector;
using LComplex = topo::Complex<geom::Lattice>;
using topo::Grp;
using topo::PropEvent;

/* the batches of one leaf: a group and the event its elements come by */
struct Slot {
  Grp group;
  PropEvent event;
};
constexpr int kSlots = 7;
constexpr Slot kSlot[kSlots] = {{Grp::Verts, PropEvent::Split},   {Grp::Edges, PropEvent::Split},
                                {Grp::Faces, PropEvent::Split},   {Grp::Sides, PropEvent::Split},
                                {Grp::Regions, PropEvent::Split}, {Grp::Coedges, PropEvent::Split},
                                {Grp::Coedges, PropEvent::Interp}};
enum : int { kVerts, kEdges, kFaces, kSides, kRegions, kCorners, kOnEdges };

template <typename K> auto &group_of(K &k, Grp g)
{
  switch (g) {
    case Grp::Verts:
      return k.verts.group();
    case Grp::Edges:
      return k.edges.group();
    case Grp::Coedges:
      return k.coedges.group();
    case Grp::Faces:
      return k.faces.group();
    case Grp::Sides:
      return k.faces.sides().group();
    default:
      return k.regions.group();
  }
}

bool validated(const litestl::attr::MixBatch &b, uint32_t targets, uint32_t sources, ValidatedMixBatch &out)
{
  return ValidatedMixBatch::validate(b, targets, sources, out, nullptr);
}

/* Mixes m into rows of @p dst whose sources are rows of a scratch column:
 * @p gather fills its rows [0, rows), the mix runs there (fn, or policy p),
 * and the results are copied back. For what one mix_from can't do: sources in
 * several operands (a merge), or a CustomMixFn, which mixes within a column. */
template <typename Gather>
bool mix_through(ColumnBase &dst, uint32_t rows, const topo::MixBuild &m, Gather &&gather, MixPolicy p,
                 topo::CustomMixFn fn, const topo::PropEventInfo &info)
{
  const uint32_t n = uint32_t(m.targets.size());
  litestl::util::UniquePtr<ColumnBase> s = dst.new_like(rows + n);
  if (!gather(*s)) {
    return false;
  }
  topo::MixBuild inner = m, back;
  for (uint32_t i = 0; i < n; i++) {
    inner.targets[int(i)] = rows + i;
    back.add(m.targets[int(i)], {{rows + i, 1.0}});
  }
  const MixContext ctx{nullptr, nullptr, &info, 0};
  ValidatedMixBatch vb;
  if (fn) {
    if (!fn(*s, inner.batch(), info)) {
      return false;
    }
  }
  else if (!validated(inner.batch(), s->size(), s->size(), vb) || !s->mix(vb, p, ctx, nullptr)) {
    return false;
  }
  return validated(back.batch(), dst.size(), s->size(), vb) && dst.mix_from(*s, vb, MixPolicy::CopyFirst, ctx, nullptr);
}

/* all sources of every target hold the same bytes */
bool sources_equal(const ColumnBase &col, const topo::MixBuild &m)
{
  const uint32_t n = col.elem_size();
  Vector<uint8_t, 64> a, b;
  a.resize(int(n));
  b.resize(int(n));
  for (uint32_t k = 0; k + 1 < uint32_t(m.offsets.size()); k++) {
    for (uint32_t j = m.offsets[int(k)] + 1; j < m.offsets[int(k + 1)]; j++) {
      col.get_bytes(m.sources[int(m.offsets[int(k)])], a.data());
      col.get_bytes(m.sources[int(j)], b.data());
      if (memcmp(a.data(), b.data(), n) != 0) {
        return false;
      }
    }
  }
  return true;
}

struct Copier {
  const Provenance &from;
  const NameSource &src;
  const ElementMap &map;
  const topo::PropagationRules *rules;
  LComplex &k;

  Vector<topo::MixBuild> mixes; /* by leaf and slot */
  Vector<litestl::attr::PoolStore::ImportMemo> memo;
  uint32_t bad = kNone;

  topo::MixBuild &mix(uint32_t leaf, int slot)
  {
    return mixes[int(leaf * kSlots) + slot];
  }

  const topo::ColumnRule *rule(Grp g, std::string_view name) const
  {
    return rules ? rules->find(g, name) : nullptr;
  }

  void vertices()
  {
    for (uint32_t p = 0; p < from.verts.size(); p++) {
      const Provenance::Vertex &v = from.verts[int(p)];
      if (v.leaf != kNone && map.vert_of[p] != kNone) {
        mix(v.leaf, kVerts).add(map.vert_of[p], {{v.vert, 1.0}});
      }
    }
  }

  void edges()
  {
    for (uint32_t x = 0; x < from.edges.size(); x++) {
      const Provenance::Edge &e = from.edges[int(x)];
      if (e.leaf != kNone) {
        mix(e.leaf, kEdges).add(map.edge_of[x], {{e.edge, e.part}});
      }
    }
  }

  void faces()
  {
    for (uint32_t f = 0; f < from.faces.size(); f++) {
      const Provenance::Face &r = from.faces[int(f)];
      mix(r.leaf, kFaces).add(map.face_of[f], {{r.face, r.part}});
      for (uint32_t side = 0; side < 2; side++) {
        const uint32_t s = r.reversed ? 1 - side : side;
        mix(r.leaf, kSides).add(2 * map.face_of[f] + side, {{2 * r.face + s, r.part}});
      }
    }
  }

  /* a corner: from the corner of the source face that it is, or between two */
  void corners()
  {
    if (from.corner_off.size() != from.faces.size() + 1 || map.coedge_of.size() != from.corners.size()) {
      return;
    }
    for (uint32_t f = 0; f < from.faces.size(); f++) {
      const uint32_t leaf = from.faces[int(f)].leaf;
      for (uint32_t i = from.corner_off[int(f)]; i < from.corner_off[int(f + 1)]; i++) {
        const CornerSource &c = from.corners[int(i)];
        const uint32_t to = map.coedge_of[i];
        if (to == kNone || c.from == kNone) {
          continue; /* (the default) */
        }
        if (c.t == 0) {
          mix(leaf, kCorners).add(to, {{c.from, 1.0}});
        }
        else {
          mix(leaf, kOnEdges).add(to, {{c.from, 1.0 - c.t}, {c.next, c.t}});
        }
      }
    }
  }

  void regions()
  {
    for (uint32_t i = 1; i < map.regions.size(); i++) {
      const uint32_t label = map.regions[i].solid != kVoid ? map.regions[i].solid : map.regions[i].air;
      if (label != kVoid) {
        mix(src.label_source[label].leaf, kRegions).add(i, {{src.label_source[label].region, 1.0}});
      }
    }
  }

  /* what the editor's event takes for a column (propagate.h) */
  MixPolicy policy(Grp g, PropEvent ev, std::string_view name, const ColumnBase &col) const
  {
    if (g == Grp::Verts && name == "pos") {
      return MixPolicy::Skip;
    }
    if (has_flag(col.flags(), ColumnFlags::Temp) || has_flag(col.flags(), ColumnFlags::Derived)) {
      return MixPolicy::SetDefault;
    }
    const topo::ColumnRule *r = rule(g, name);
    if (ev == PropEvent::Interp) {
      return r && r->interp ? *r->interp : col.default_policy();
    }
    return r && r->split ? *r->split : MixPolicy::CopyFirst;
  }

  bool copy(uint32_t leaf, int slot)
  {
    const topo::MixBuild &m = mix(leaf, slot);
    if (m.empty()) {
      return true;
    }
    const Grp g = kSlot[slot].group;
    const LComplex &op = *src.operands[leaf].k;
    const AttrGroup &sg = group_of(op, g);
    AttrGroup &dg = group_of(k, g);
    /* columns whose rule has a CustomMixFn: the group mix skips them */
    struct Deferred {
      uint32_t column;
      topo::CustomMixFn fn;
    };
    Vector<Deferred, 4> deferred;
    auto pick = [&](std::string_view name, uint32_t column, const ColumnBase &col) {
      const MixPolicy p = policy(g, kSlot[slot].event, name, col);
      const topo::ColumnRule *r = rule(g, name);
      if (p == MixPolicy::Custom && r && r->custom && !col.holds_refs()) {
        deferred.append({column, r->custom});
        return MixPolicy::Skip;
      }
      return p;
    };
    const AttrGroup::PolicyFn pf(pick);
    const topo::PropEventInfo info{kSlot[slot].event, g};
    /* (false: a column of the same name has another type) */
    if (!dg.mix_from(sg, m.batch(), &pf, &info)) {
      return false;
    }
    for (const Deferred &d : deferred) {
      ColumnBase &dc = dg.column(d.column);
      const ColumnBase *sc = sg.find_any(dg.name(d.column));
      if (!sc) {
        continue; /* (nothing to mix from) */
      }
      /* the sources, one row each */
      const uint32_t rows = uint32_t(m.sources.size());
      topo::MixBuild inner = m;
      for (uint32_t j = 0; j < rows; j++) {
        inner.sources[int(j)] = j;
      }
      auto gather = [&](ColumnBase &s) {
        topo::MixBuild rows_of;
        for (uint32_t j = 0; j < rows; j++) {
          rows_of.add(j, {{m.sources[int(j)], 1.0}});
        }
        ValidatedMixBatch vb;
        const MixContext ctx{nullptr, &sg, &info, 0};
        return validated(rows_of.batch(), s.size(), sc->size(), vb) &&
               s.mix_from(*sc, vb, MixPolicy::CopyFirst, ctx, nullptr);
      };
      if (!mix_through(dc, rows, inner, gather, MixPolicy::Custom, d.fn, info)) {
        return false;
      }
    }
    /* geometry refs are the operand's: take them over */
    for (uint32_t i = 0; i < dg.column_count(); i++) {
      ColumnBase &c = dg.column(i);
      if (!has_flag(c.flags(), ColumnFlags::Topo) && c.holds_refs() && sg.find_any(dg.name(i)) &&
          !k.geom.import_rows(c, m.batch().targets, op.geom, memo[int(leaf)]))
      {
        return false;
      }
    }
    return true;
  }

  /* the merge policy of an edge column, and its CustomMixFn */
  MixPolicy merge_policy(std::string_view name, const ColumnBase &col, topo::CustomMixFn &fn) const
  {
    fn = nullptr;
    const topo::ColumnRule *r = rule(Grp::Edges, name);
    if (r && r->merge) {
      fn = *r->merge == MixPolicy::Custom ? r->custom : nullptr;
      /* (a Custom of the column's own needs the target group: not here) */
      return *r->merge == MixPolicy::Custom && !fn ? MixPolicy::CopyFirst : *r->merge;
    }
    return col.default_policy() == MixPolicy::Interpolate ? MixPolicy::WeightedMean : MixPolicy::CopyFirst;
  }

  /* edges on several operand edges: a Merge of their parts, over the
   * operands' columns together */
  bool merge_edges()
  {
    if (from.also_off.size() != from.edges.size() + 1 || from.also.size() == 0) {
      return true;
    }
    topo::MixBuild m;              /* targets: result edges; sources: rows */
    Vector<topo::MixBuild> gather; /* by leaf: rows <- the leaf's edges, as parts */
    gather.resize(int(src.operands.size()));
    uint32_t rows = 0, first_leaf = kNone;
    for (uint32_t x = 0; x < from.edges.size(); x++) {
      if (from.also_off[int(x)] == from.also_off[int(x + 1)] || from.edges[int(x)].leaf == kNone) {
        continue;
      }
      first_leaf = first_leaf == kNone ? from.edges[int(x)].leaf : first_leaf;
      m.targets.append(map.edge_of[x]);
      auto add = [&](const Provenance::Edge &e) {
        gather[int(e.leaf)].add(rows, {{e.edge, e.part}});
        m.sources.append(rows++);
        m.weights.append(1.0);
      };
      add(from.edges[int(x)]);
      for (uint32_t i = from.also_off[int(x)]; i < from.also_off[int(x + 1)]; i++) {
        add(from.also[int(i)]);
      }
      m.offsets.append(uint32_t(m.sources.size()));
    }
    if (m.empty()) {
      return true;
    }
    AttrGroup &dg = group_of(k, Grp::Edges);
    const topo::PropEventInfo split{PropEvent::Split, Grp::Edges}, merge{PropEvent::Merge, Grp::Edges};
    /* the columns of a leaf that is only ever a merge's other source: an
     * empty mix creates them (and finds a name with two types) */
    auto skip = [](std::string_view, uint32_t, const ColumnBase &) { return MixPolicy::Skip; };
    const AttrGroup::PolicyFn none(skip);
    const topo::MixBuild empty;
    for (uint32_t leaf = 0; leaf < src.operands.size(); leaf++) {
      const AttrGroup &sg = group_of(*src.operands[leaf].k, Grp::Edges);
      if (!gather[int(leaf)].empty() && !dg.mix_from(sg, empty.batch(), &none)) {
        bad = leaf;
        return false;
      }
    }
    for (uint32_t i = 0; i < dg.column_count(); i++) {
      ColumnBase &dc = dg.column(i);
      const std::string_view name = dg.name(i);
      if (has_flag(dc.flags(), ColumnFlags::Topo) || has_flag(dc.flags(), ColumnFlags::Temp) ||
          has_flag(dc.flags(), ColumnFlags::Derived) || dc.holds_refs())
      {
        continue;
      }
      /* each part as its edge splits (a Custom split copies here) */
      MixPolicy part = policy(Grp::Edges, PropEvent::Split, name, dc);
      part = part == MixPolicy::Custom ? MixPolicy::CopyFirst : part;
      auto fill = [&](ColumnBase &s) {
        for (uint32_t leaf = 0; leaf < src.operands.size(); leaf++) {
          const topo::MixBuild &b = gather[int(leaf)];
          const AttrGroup &sg = group_of(*src.operands[leaf].k, Grp::Edges);
          const ColumnBase *sc = b.empty() ? nullptr : sg.find_any(name);
          if (!sc) {
            continue; /* (its rows keep the default) */
          }
          ValidatedMixBatch vb;
          const MixContext ctx{nullptr, &sg, &split, 0};
          if (&sc->type() != &dc.type() || !validated(b.batch(), s.size(), sc->size(), vb) ||
              !s.mix_from(*sc, vb, part, ctx, nullptr))
          {
            bad = leaf;
            return false;
          }
        }
        return true;
      };
      topo::CustomMixFn fn = nullptr;
      MixPolicy p = merge_policy(name, dc, fn);
      const topo::ColumnRule *r = rule(Grp::Edges, name);
      if (p == MixPolicy::WeightedMean && !(r && r->merge)) {
        /* the editor's default: CopyFirst when all sources are the same */
        litestl::util::UniquePtr<ColumnBase> s = dc.new_like(rows);
        if (!fill(*s)) {
          return false;
        }
        p = sources_equal(*s, m) ? MixPolicy::CopyFirst : p;
      }
      if (!mix_through(dc, rows, m, fill, p, fn, merge)) {
        bad = bad == kNone ? first_leaf : bad;
        return false;
      }
    }
    return true;
  }

  CsgCode run(uint32_t *bad_leaf)
  {
    for (uint32_t i = 0; i < src.operands.size(); i++) {
      for (int s = 0; s < kSlots; s++) {
        mixes.append({});
      }
      memo.append({});
    }
    vertices();
    edges();
    faces();
    corners();
    regions();
    auto fail = [&](uint32_t leaf) {
      if (bad_leaf) {
        *bad_leaf = leaf;
      }
      return CsgCode::BadOperand;
    };
    for (uint32_t leaf = 0; leaf < src.operands.size(); leaf++) {
      for (int s = 0; s < kSlots; s++) {
        if (!copy(leaf, s)) {
          return fail(leaf);
        }
      }
    }
    return merge_edges() ? CsgCode::Ok : fail(bad);
  }
};

} // namespace

CsgCode copy_attributes(const Provenance &from, const NameSource &source, const ElementMap &map,
                        const topo::PropagationRules *rules, LComplex &k, uint32_t *bad_leaf)
{
  Copier c{from, source, map, rules, k, {}, {}, kNone};
  return c.run(bad_leaf);
}

} // namespace ubertopo::csg
