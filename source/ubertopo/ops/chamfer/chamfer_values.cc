#include "ubertopo/ops/chamfer/chamfer_values.h"

#include <limits>
#include <optional>
#include <span>

#include "litestl/attr/mix.h"
#include "ubertopo/topo/edit/propagate.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::ops::chamfer_detail {

using litestl::attr::ColumnBase;
using litestl::attr::MixPolicy;
using topo::Grp;

namespace {

double3 plus(const double3 &a, const double3 &b)
{
  return double3(a[0] + b[0], a[1] + b[1], a[2] + b[2]);
}

/** The distance from @p q to the segment from @p a to @p b. */
double from_segment(const double3 &q, const double3 &a, const double3 &b)
{
  const double3 d = sub(b, a);
  const double t = std::clamp(dot(sub(q, a), d) / dot(d, d), 0.0, 1.0);
  return length(sub(q, plus(a, scaled(d, t))));
}

/** The weights of a triangle's corners at @p q, moved into its plane. False if the triangle has no area. */
bool weights_at(const double3 &q, const double3 (&p)[3], double (&w)[3])
{
  const double3 n = cross(sub(p[1], p[0]), sub(p[2], p[0]));
  const double nn = dot(n, n);
  if (!(nn > 0)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    w[i] = dot(cross(sub(p[(i + 1) % 3], q), sub(p[(i + 2) % 3], q)), n) / nn;
  }
  return true;
}

/** An old face: its corners, and its triangles with what their points are made of. */
struct OldFace {
  struct Corner {
    CoedgeRef corner;
    double3 at;
    PersistentId vert;
  };
  std::vector<Corner> corners;

  std::vector<double3> points;
  /* A point on a curved edge lies between the edge's two corners. */
  std::vector<std::vector<CornerMix::Source>> made_of;
  std::vector<uint32_t> tris;
};

template <geom::CoordType C> class Mixer {
public:
  Mixer(topo::Editor<C> &ed, const Plan<C> &plan)
      : ed_(ed), k_(ed.complex()), p_(plan), old_(plan.faces.size()), mix_at_(plan.faces.size())
  {
    for (uint32_t i = 0; i < p_.edges.size(); i++) {
      edge_at_[p_.edges[i].edge.i] = i;
    }
  }

  std::vector<CornerMix> run()
  {
    for (uint32_t f = 0; f < p_.faces.size(); f++) {
      for (const PlanCorner &c : p_.faces[f].outline) {
        if (c.vert.made) {
          mix_at_[f][c.vert.i] = uint32_t(out_.size());
        }
        out_.push_back(of_face(f, c));
      }
    }
    for (const PlanChamfer &c : p_.chamfers) {
      for (const PlanVert v : c.outline) {
        out_.push_back(of_chamfer(c, c.follow, v));
      }
    }
    for (size_t i = 0, end = 0; i < p_.ends.size(); i = end) { /* a corner has one end face, or the faces of one patch */
      while (end < p_.ends.size() && p_.ends[end].corner == p_.ends[i].corner) {
        end++;
      }
      if (p_.ends[i].patch) {
        of_patch({p_.ends.data() + i, end - i});
      }
      else {
        of_end(p_.ends[i]);
      }
    }
    return std::move(out_);
  }

private:
  topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
  const Plan<C> &p_;
  std::vector<CornerMix> out_;
  std::vector<std::optional<OldFace>> old_;            /* parallel to Plan::faces */
  std::vector<std::map<uint32_t, uint32_t>> mix_at_;   /* by face: from a new vertex to its index in out_ */
  std::map<uint32_t, uint32_t> edge_at_;               /* from an edge's row to its index in Plan::edges */

  double3 at(VertRef v) const
  {
    return geom::to_double3<C>(k_.pos(v));
  }

  const OldFace &old_face(uint32_t f)
  {
    std::optional<OldFace> &o = old_[f];
    if (o) {
      return *o;
    }
    o.emplace();
    const FaceRef face = p_.faces[f].face;
    k_.for_each_loop(face, [&](LoopRef l) {
      k_.for_each_coedge(l, [&](CoedgeRef c) {
        const VertRef v = k_.start_vert(c);
        o->corners.push_back({c, at(v), k_.vert_id(v)});
      });
    });
    const topo::TessFace<C> t = ed_.tess().face(face.i);
    for (const geom::Point<C> &p : t.pts) {
      o->points.push_back(geom::to_double3<C>(p));
    }
    o->made_of.resize(o->points.size());
    for (uint32_t l = 0; l < t.loop_count(); l++) {
      for (uint32_t i = t.loop_off[l], end = i; i < t.loop_off[l + 1]; i = end) {
        double total = 0;
        std::vector<double> length_to;
        while (end < t.loop_off[l + 1] && t.coedges[end] == t.coedges[i]) {
          const uint32_t next = end + 1 < t.loop_off[l + 1] ? end + 1 : t.loop_off[l];
          length_to.push_back(total);
          total += length(sub(o->points[next], o->points[end]));
          end++;
        }
        const CoedgeRef c(t.coedges[i]);
        o->made_of[i] = {{c, 1}};
        for (uint32_t j = i + 1; j < end; j++) {
          const double s = length_to[j - i] / total;
          o->made_of[j] = {{c, 1 - s}, {k_.next(c), s}};
        }
      }
    }
    for (const geom::Triangle &tri : t.tris) {
      if (!o->made_of[tri[0]].empty() && !o->made_of[tri[1]].empty() && !o->made_of[tri[2]].empty()) {
        o->tris.insert(o->tris.end(), {tri[0], tri[1], tri[2]});
      }
    }
    return *o;
  }

  /* Joins equal sources, leaves out those that don't count, and sorts. The order and the weights depend only on where the
   * corners and @p q are, so two faces that share an edge get the same values on it, to the last bit, if their corners at
   * its ends have the same values. */
  CornerMix finish(const std::vector<CornerMix::Source> &list, const double3 &q)
  {
    CornerMix out;
    for (const CornerMix::Source &s : list) {
      const auto same = std::find_if(out.from.begin(), out.from.end(),
                                     [&](const CornerMix::Source &x) { return x.corner == s.corner; });
      if (same == out.from.end()) {
        out.from.push_back(s);
      }
      else {
        same->weight += s.weight;
      }
    }
    std::erase_if(out.from, [](const CornerMix::Source &s) { return std::fabs(s.weight) < 1e-9; });
    double sum = 0;
    const auto far = [&](const CornerMix::Source &s) { return length(sub(at(k_.start_vert(s.corner)), q)); };
    std::sort(out.from.begin(), out.from.end(), [&](const CornerMix::Source &a, const CornerMix::Source &b) {
      const double da = far(a), db = far(b);
      return da != db ? da < db : k_.vert_id(k_.start_vert(a.corner)) < k_.vert_id(k_.start_vert(b.corner));
    });
    for (const CornerMix::Source &s : out.from) {
      sum += s.weight;
    }
    for (CornerMix::Source &s : out.from) {
      s.weight /= sum;
    }
    out.nearest = out.from[0].corner;
    return out;
  }

  static CoedgeRef nearest_corner(const OldFace &o, const double3 &q)
  {
    const OldFace::Corner *best = nullptr;
    double least = 0;
    for (const OldFace::Corner &c : o.corners) {
      const double d = length(sub(c.at, q));
      if (!best || d < least || (d == least && c.vert < best->vert)) {
        best = &c;
        least = d;
      }
    }
    return best->corner;
  }

  /* A corner of an old face's new outline. */
  CornerMix of_face(uint32_t f, const PlanCorner &pc)
  {
    const VertRef old = k_.start_vert(pc.from);
    if (!pc.vert.made || p_.verts[pc.vert.i].pos == k_.pos(old)) {
      return {{{pc.from, 1}}, pc.from};
    }
    const double3 q = place_of(k_, p_, pc.vert);
    /* on one of the face's two old edges at the corner */
    CoedgeRef on;
    for (const CoedgeRef c : {pc.from, k_.prev(pc.from)}) {
      const auto it = edge_at_.find(k_.edge_of(c).i);
      if (it == edge_at_.end()) {
        continue;
      }
      const PlanEdge &e = p_.edges[it->second];
      if (e.now[e.ends[0] == old ? 0 : 1] == pc.vert && (!on || e.id < k_.edge_id(k_.edge_of(on)))) {
        on = c;
      }
    }
    if (!on) {
      return inside(f, q);
    }
    const auto ends = k_.edge_verts(k_.edge_of(on));
    const double3 a = at(ends[0]), d = sub(at(ends[1]), a);
    const double t = dot(sub(q, a), d) / dot(d, d);
    const bool forward = k_.start_vert(on) == ends[0];
    return finish({{forward ? on : k_.next(on), 1 - t}, {forward ? k_.next(on) : on, t}}, q);
  }

  /* In the triangle that holds the point, or the nearest one. */
  CornerMix inside(uint32_t f, const double3 &q)
  {
    const OldFace &o = old_face(f);
    size_t best = o.tris.size();
    double least = std::numeric_limits<double>::infinity(), depth = 0, best_weights[3] = {0, 0, 0};
    for (size_t i = 0; i < o.tris.size(); i += 3) {
      const double3 p[3] = {o.points[o.tris[i]], o.points[o.tris[i + 1]], o.points[o.tris[i + 2]]};
      double w[3];
      if (!weights_at(q, p, w)) {
        continue;
      }
      const double smallest = std::min({w[0], w[1], w[2]});
      const double d = smallest >= 0 ? 0
                                     : std::min({from_segment(q, p[0], p[1]), from_segment(q, p[1], p[2]),
                                                 from_segment(q, p[2], p[0])});
      /* of several that are as near, the one that the point is least far out of by its own measure */
      if (d < least || (d == least && smallest > depth)) {
        best = i;
        least = d;
        depth = smallest;
        std::copy(w, w + 3, best_weights);
      }
    }
    if (best == o.tris.size()) { /* no triangles */
      const CoedgeRef c = nearest_corner(o, q);
      return {{{c, 1}}, c};
    }
    std::vector<CornerMix::Source> list;
    for (int i = 0; i < 3; i++) {
      for (const CornerMix::Source &s : o.made_of[o.tris[best + i]]) {
        list.push_back({s.corner, s.weight * best_weights[i]});
      }
    }
    CornerMix out = finish(list, q);
    if (out.from.size() > 1) {
      out.nearest = nearest_corner(o, q);
    }
    return out;
  }

  /* The point of the plane of face @p side where @p q lies after the chamfer is unfolded about its contact line. */
  double3 unfolded(const PlanChamfer &c, uint32_t side, const double3 &q) const
  {
    const double3 line = plus(at(c.ends[0]), c.off[side]);
    const double3 across = unit(sub(c.off[1 - side], c.off[side])), d = sub(q, line);
    return plus(line, plus(scaled(c.dir, dot(d, c.dir)), scaled(unit(c.off[side]), -dot(d, across))));
  }

  /* A point of a face's plane near a chamfered edge. All such points use the same three corners, so that lengths and angles
   * on the chamfer stay as they are at the edge. */
  CornerMix beside(const PlanChamfer &c, uint32_t side, const double3 &q)
  {
    const uint32_t f = c.face[side];
    const OldFace &o = old_face(f);
    const double3 a = at(c.ends[0]);
    const auto height = [&](const double3 &p) { return length(cross(sub(p, a), c.dir)); };
    const OldFace::Corner *ends[2] = {nullptr, nullptr}, *third = nullptr;
    const PersistentId ids[2] = {k_.vert_id(c.ends[0]), k_.vert_id(c.ends[1])};
    for (const OldFace::Corner &x : o.corners) {
      if (x.vert == ids[0] || x.vert == ids[1]) {
        ends[x.vert == ids[1]] = &x;
      }
      else if (!third || height(x.at) > height(third->at) ||
               (height(x.at) == height(third->at) && x.vert < third->vert))
      {
        third = &x;
      }
    }
    /* The face's own triangle at the edge is better, unless it is very thin. */
    for (size_t i = 0; i < o.tris.size(); i += 3) {
      int on_edge = 0;
      CoedgeRef apex;
      for (size_t j = i; j < i + 3; j++) {
        const auto &m = o.made_of[o.tris[j]];
        if (m.size() == 1) {
          const bool end = m[0].corner == ends[0]->corner || m[0].corner == ends[1]->corner;
          on_edge += end;
          apex = end ? apex : m[0].corner;
        }
      }
      if (on_edge == 2 && apex) {
        const auto it = std::find_if(o.corners.begin(), o.corners.end(),
                                     [&](const OldFace::Corner &x) { return x.corner == apex; });
        if (height(it->at) > 0.01 * height(third->at)) {
          third = &*it;
        }
        break;
      }
    }
    const double3 p[3] = {ends[0]->at, ends[1]->at, third->at};
    double w[3];
    if (!weights_at(q, p, w)) {
      return {{{ends[0]->corner, 1}}, ends[0]->corner};
    }
    CornerMix out = finish({{ends[0]->corner, w[0]}, {ends[1]->corner, w[1]}, {third->corner, w[2]}}, q);
    out.nearest = nearest_corner(o, q);
    return out;
  }

  /* A corner of a chamfer, as if it followed side @p side. */
  CornerMix of_chamfer(const PlanChamfer &c, uint32_t side, PlanVert v)
  {
    const auto &mixes = mix_at_[c.face[side]];
    if (const auto it = mixes.find(v.i); it != mixes.end()) {
      return out_[it->second];
    }
    return beside(c, side, unfolded(c, side, place_of(k_, p_, v)));
  }

  void of_end(const PlanEnd &e)
  {
    const PlanChamfer &c = p_.chamfers[e.chamfer];
    const auto on_chamfer = [&](PlanVert v) {
      return size_t(std::find(c.outline.begin(), c.outline.end(), v) - c.outline.begin());
    };
    /* the edge that both have, the longest if there are several */
    const size_t n = e.outline.size(), m = c.outline.size();
    double longest = 0;
    double3 hinge(0, 0, 0), along(0, 0, 0), inward(0, 0, 0), outward(0, 0, 0);
    for (size_t i = 0; i < n; i++) {
      const PlanVert v = e.outline[i], w = e.outline[(i + 1) % n];
      const size_t x = on_chamfer(v), y = on_chamfer(w);
      if (x == m || y == m || ((x + 1) % m != y && (y + 1) % m != x)) {
        continue;
      }
      const double3 a = place_of(k_, p_, v), d = sub(place_of(k_, p_, w), a);
      if (length(d) > longest) {
        longest = length(d);
        hinge = a;
        along = unit(d);
        inward = unit(cross(normal_of(k_, p_, e.outline), along));
        outward = unit(cross(normal_of(k_, p_, c.outline), scaled(along, (x + 1) % m == y ? -1 : 1)));
      }
    }
    for (const PlanVert v : e.outline) {
      if (on_chamfer(v) != m) {
        out_.push_back(of_chamfer(c, e.side, v));
        continue;
      }
      double3 q = place_of(k_, p_, v);
      if (longest > 0) {
        const double3 d = sub(q, hinge);
        q = plus(hinge, plus(scaled(along, dot(d, along)), scaled(outward, dot(d, inward))));
      }
      out_.push_back(beside(c, e.side, unfolded(c, e.side, q)));
    }
  }

  /* The corners of all faces of a patch. In the plane of the face that the patch follows, a chamfer unfolded about its
   * contact line lies beside that face, and the patch is laid beside the chamfer, face by face: first the one that has an
   * edge with the chamfer, then each about the edge that it shares with one that is there already. So lengths stay as they
   * are, however short that first edge is. A patch is a polygon divided by diagonals, so each point has only one place. */
  void of_patch(std::span<const PlanEnd> faces)
  {
    const uint32_t side = faces[0].side;
    const PlanChamfer &c = p_.chamfers[faces[0].chamfer];
    const double3 &up = p_.faces[c.face[side]].normal;
    struct Laid {
      double3 at;
      CornerMix mix;
    };
    std::map<uint32_t, Laid> laid; /* by the new vertex */
    /* from the ends of a side to its face and its place in the outline */
    std::map<std::pair<uint32_t, uint32_t>, std::pair<size_t, size_t>> sides;
    for (size_t f = 0; f < faces.size(); f++) {
      const std::vector<PlanVert> &outline = faces[f].outline;
      for (size_t i = 0; i < outline.size(); i++) {
        sides[{outline[i].i, outline[(i + 1) % outline.size()].i}] = {f, i};
      }
    }
    const auto on_chamfer = [&](PlanVert v) {
      return Laid{unfolded(c, side, place_of(k_, p_, v)), of_chamfer(c, side, v)};
    };

    /* the edge that the patch and the chamfer have, the longest if there are several */
    std::vector<std::pair<size_t, size_t>> todo;
    double longest = 0;
    for (size_t i = 0; i < c.outline.size(); i++) {
      const PlanVert v = c.outline[i], w = c.outline[(i + 1) % c.outline.size()];
      for (const auto &key : {std::pair(v.i, w.i), std::pair(w.i, v.i)}) {
        const auto it = sides.find(key);
        const double l = length(sub(unfolded(c, side, place_of(k_, p_, v)), unfolded(c, side, place_of(k_, p_, w))));
        if (it != sides.end() && l > longest) {
          longest = l;
          laid.clear();
          laid[v.i] = on_chamfer(v);
          laid[w.i] = on_chamfer(w);
          todo = {it->second};
        }
      }
    }
    std::vector<bool> done(faces.size());
    while (!todo.empty()) {
      const auto [f, first] = todo.back();
      todo.pop_back();
      done[f] = true;
      const std::vector<PlanVert> &outline = faces[f].outline;
      const PlanVert v = outline[first], w = outline[(first + 1) % outline.size()];
      const double3 a = place_of(k_, p_, v), from = laid.at(v.i).at, n = unit(normal_of(k_, p_, outline));
      /* both in the face's plane. A short edge can stand out of it a little, because its ends are rounded */
      const double3 inward = unit(cross(n, sub(place_of(k_, p_, w), a))), along = cross(inward, n);
      const double3 laid_along = unit(sub(laid.at(w.i).at, from)), laid_inward = cross(up, laid_along);
      for (size_t i = 0; i < outline.size(); i++) {
        if (!laid.count(outline[i].i)) {
          const double3 d = sub(place_of(k_, p_, outline[i]), a);
          const double3 q = plus(from, plus(scaled(laid_along, dot(d, along)), scaled(laid_inward, dot(d, inward))));
          laid[outline[i].i] = {q, beside(c, side, q)};
        }
        const auto next = sides.find({outline[(i + 1) % outline.size()].i, outline[i].i});
        if (next != sides.end() && !done[next->second.first]) {
          todo.push_back(next->second);
        }
      }
    }
    for (const PlanEnd &e : faces) {
      for (const PlanVert v : e.outline) {
        /* Without an edge to start from, rounding has made a point of the chamfer's end. The patch isn't turned then. */
        const auto it = laid.find(v.i);
        out_.push_back(it != laid.end() ? it->second.mix : on_chamfer(v).mix);
      }
    }
  }
};

} // namespace

template <geom::CoordType C> std::vector<CornerMix> corner_mixes(topo::Editor<C> &ed, const Plan<C> &plan)
{
  return Mixer<C>(ed, plan).run();
}

template <geom::CoordType C> bool corners_have_values(const topo::Complex<C> &k)
{
  const litestl::attr::AttrGroup &g = topo::group_of(k, Grp::Coedges);
  for (uint32_t i = g.builtin_count(); i < g.column_count(); i++) {
    if (copies_values(g.column(i))) {
      return true;
    }
  }
  return false;
}

template <geom::CoordType C>
bool mix_corners(topo::Editor<C> &ed, const std::vector<CornerMix> &mixes, ValueCopy<C> &copy)
{
  topo::MixBuild m; /* each source has a row of its own, and the targets come after them */
  std::vector<uint32_t> corners, targets;
  for (uint32_t i = 0; i < mixes.size(); i++) {
    if (mixes[i].from.size() < 2) {
      continue;
    }
    for (const CornerMix::Source &s : mixes[i].from) {
      m.sources.append(uint32_t(corners.size()));
      m.weights.append(s.weight);
      corners.push_back(s.corner.i);
    }
    m.offsets.append(uint32_t(corners.size()));
    targets.push_back(i);
  }
  const uint32_t rows = uint32_t(corners.size()), all = rows + uint32_t(targets.size());
  for (uint32_t i = rows; i < all; i++) {
    m.targets.append(i);
  }
  if (m.empty()) {
    return true;
  }
  const litestl::attr::AttrGroup &g = topo::group_of(ed.complex(), Grp::Coedges);
  const topo::PropEventInfo info{topo::PropEvent::Interp, Grp::Coedges};
  for (size_t ci = 0; ci < copy.cols.size(); ci++) {
    const ColumnBase &column = g.column(copy.cols[ci]);
    const topo::ColumnRule *rule = ed.rules() ? ed.rules()->find(Grp::Coedges, g.name(copy.cols[ci])) : nullptr;
    const MixPolicy policy = rule && rule->interp ? *rule->interp : column.default_policy();
    const topo::CustomMixFn fn = policy == MixPolicy::Custom ? rule ? rule->custom : nullptr : nullptr;
    /* A Custom mix of the column's own needs its whole group, which a scratch column doesn't have. */
    if (policy == MixPolicy::CopyFirst || (policy == MixPolicy::Custom && !fn)) {
      continue;
    }
    const auto scratch = column.new_like(all);
    std::vector<uint8_t> value(column.elem_size());
    for (uint32_t i = 0; i < rows; i++) {
      column.get_bytes(corners[i], value.data());
      scratch->set_bytes(i, value.data());
    }
    if (fn) {
      if (!fn(*scratch, m.batch(), info)) {
        return false;
      }
    }
    else {
      litestl::attr::ValidatedMixBatch batch;
      const litestl::attr::MixContext context{nullptr, nullptr, &info, 0};
      if (!litestl::attr::ValidatedMixBatch::validate(m.batch(), all, all, batch, nullptr) ||
          !scratch->mix(batch, policy, context, nullptr))
      {
        return false;
      }
    }
    for (uint32_t i = 0; i < targets.size(); i++) {
      scratch->get_bytes(rows + i, copy.bytes[ci].data() + size_t(targets[i]) * copy.sizes[ci]);
    }
  }
  return true;
}

#define UT_INSTANTIATE(C)                                                                                                 \
  template std::vector<CornerMix> corner_mixes<C>(topo::Editor<C> &, const Plan<C> &);                                    \
  template bool corners_have_values<C>(const topo::Complex<C> &);                                                         \
  template bool mix_corners<C>(topo::Editor<C> &, const std::vector<CornerMix> &, ValueCopy<C> &);
UT_INSTANTIATE(double)
UT_INSTANTIATE(float)
UT_INSTANTIATE(geom::Lattice)
#undef UT_INSTANTIATE

} // namespace ubertopo::ops::chamfer_detail
