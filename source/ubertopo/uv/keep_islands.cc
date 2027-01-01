#include "ubertopo/uv/keep_islands.h"

#include <algorithm>
#include <utility>

#include "ubertopo/uv/layout.h"

namespace ubertopo::uv {

using ident::PersistentId;
using litestl::util::Map;
using litestl::util::Vector;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::NONE;
using topo::VertRef;

namespace {

/* Groups of indices. The smallest one stands for its group. */
class Groups {
public:
  explicit Groups(uint32_t n)
  {
    parent_.resize(n);
    for (uint32_t i = 0; i < n; i++) {
      parent_[i] = i;
    }
  }
  uint32_t find(uint32_t x)
  {
    while (parent_[x] != x) {
      x = parent_[x] = parent_[parent_[x]];
    }
    return x;
  }
  void join(uint32_t a, uint32_t b)
  {
    a = find(a), b = find(b);
    parent_[std::max(a, b)] = std::min(a, b);
  }

private:
  Vector<uint32_t> parent_;
};

template <typename T> Vector<T> filled(uint32_t n, T value)
{
  Vector<T> out;
  out.resize(n);
  for (T &x : out) {
    x = value;
  }
  return out;
}

/* An edge with two faces. */
struct Link {
  uint32_t edge, a, b;
};

/* False unless exactly two different faces meet in the edge. */
bool read_link(const topo::ComplexBase &k, uint32_t e, Link &out)
{
  const CoedgeRef a = k.edge_coedge(EdgeRef(e));
  if (!a) {
    return false;
  }
  const CoedgeRef b = k.radial_next(a);
  if (b == a || !(k.radial_next(b) == a)) {
    return false;
  }
  out = {e, k.face_of(a).i, k.face_of(b).i};
  return out.a != out.b;
}

bool curved(const topo::ComplexBase &k, EdgeRef e)
{
  return !k.edges.get<".e.curve">()[e.i].none();
}

/* Whether an unwrap can use the face, apart from its edges. */
bool usable(const topo::ComplexBase &k, FaceRef f)
{
  return !(k.face_flags(f) & (topo::face_flags::Virtual | topo::face_flags::Aperture)) &&
         k.faces.get<".f.surface">()[f.i].none();
}

bool has_curved_edge(const topo::ComplexBase &k, FaceRef f)
{
  bool out = false;
  k.for_each_loop(f, [&](topo::LoopRef l) {
    k.for_each_coedge(l, [&](CoedgeRef c) { out = out || curved(k, k.edge_of(c)); });
  });
  return out;
}

/* All faces that are in an island, and the edges that join two of them unless they are seams. */
struct Mesh {
  Vector<bool> in; /* by face row */
  Vector<Link> links;

  explicit Mesh(const topo::ComplexBase &k)
  {
    in = filled(k.faces.capacity(), false);
    k.faces.for_each_live([&](uint32_t f) { in[f] = usable(k, FaceRef(f)); });
    k.edges.for_each_live([&](uint32_t e) {
      if (curved(k, EdgeRef(e))) {
        k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { in[k.face_of(c).i] = false; });
      }
    });
    k.edges.for_each_live([&](uint32_t e) {
      if (Link l; read_link(k, e, l) && in[l.a] && in[l.b]) {
        links.append(l);
      }
    });
  }
};

Islands islands_in(const topo::ComplexBase &k, const Mesh &mesh, std::string_view layout, std::span<const FaceRef> faces)
{
  Islands out;
  out.layout = layout;
  const LayoutView view = LayoutView::of(k, layout);
  if (!view) {
    return out;
  }
  Groups groups(k.faces.capacity());
  for (const Link &l : mesh.links) {
    if (!view.is_seam(l.edge)) {
      groups.join(l.a, l.b);
    }
  }
  const auto add = [&](uint32_t f) {
    if (mesh.in[f]) {
      out.of.add_overwrite(k.face_id(FaceRef(f)), groups.find(f));
    }
  };
  if (faces.empty()) {
    k.faces.for_each_live(add);
  }
  for (const FaceRef f : faces) {
    add(f.i);
  }
  return out;
}

/* The edges that can need a mark, and their faces. The same for all layouts. */
struct Place {
  struct Face {
    PersistentId id;
    PersistentId follows; /* of a new face */
    bool made;
    bool in; /* in an island */
  };
  struct Edge {
    uint32_t row;
    uint32_t face[2]; /* indices of faces */
    double length;    /* squared */
    PersistentId id;
  };
  Vector<Face> faces;
  Vector<Edge> edges; /* ascending rows */
};

template <geom::CoordType C>
EditCode read_place(const topo::Editor<C> &ed, std::span<const NewFace> made, std::span<const PersistentId> verts, Place &out)
{
  const topo::Complex<C> &k = ed.complex();
  Map<PersistentId, PersistentId> follows;
  for (const NewFace &f : made) {
    follows.add_overwrite(f.face, f.follows);
  }
  Vector<uint32_t> rows;
  for (const PersistentId &v : verts) {
    const topo::IdLookup at = ed.find_id(topo::Grp::Verts, v);
    if (at.count != 1) {
      return EditCode::DeadElement;
    }
    k.for_each_edge_at(VertRef(at.row), [&](EdgeRef e) { rows.append(e.i); });
  }
  rows.sort();
  Map<uint32_t, uint32_t> index; /* by face row */
  const auto face = [&](uint32_t row) {
    if (const uint32_t *i = index.lookup_ptr(row)) {
      return *i;
    }
    const uint32_t i = uint32_t(out.faces.size());
    index.add(row, i);
    const PersistentId id = k.face_id(FaceRef(row));
    const PersistentId *followed = follows.lookup_ptr(id);
    out.faces.append({id, followed ? *followed : ident::kNoId, followed != nullptr,
                      usable(k, FaceRef(row)) && !has_curved_edge(k, FaceRef(row))});
    return i;
  };
  for (size_t i = 0; i < rows.size(); i++) {
    Link l;
    if ((i > 0 && rows[i] == rows[i - 1]) || !read_link(k, rows[i], l)) {
      continue;
    }
    const uint32_t a = face(l.a), b = face(l.b);
    if (!out.faces[a].in || !out.faces[b].in) {
      continue;
    }
    const auto ends = k.edge_verts(EdgeRef(l.edge));
    const auto d = geom::to_double3<C>(k.pos(ends[1])) - geom::to_double3<C>(k.pos(ends[0]));
    out.edges.append({l.edge, {a, b}, d[0] * d[0] + d[1] * d[1] + d[2] * d[2], k.edge_id(EdgeRef(l.edge))});
  }
  return EditCode::Ok;
}

/* The edges of one layout that change, and what they become. */
struct Change {
  Vector<uint32_t> rows;
  Vector<uint8_t> seam;
};

Change plan_change(const Place &p, const LayoutView &view, const Islands &before, KeptIslands &sum)
{
  const uint32_t n = uint32_t(p.faces.size()), edges = uint32_t(p.edges.size());
  Vector<uint32_t> island;
  for (const Place::Face &f : p.faces) {
    island.append(before.find(f.made ? f.follows : f.id));
  }
  Groups groups(n);
  for (const Place::Edge &e : p.edges) {
    const uint32_t a = e.face[0], b = e.face[1];
    const bool made = p.faces[a].made && p.faces[b].made;
    if (!view.is_seam(e.row) && island[a] == island[b] && (made || island[a] != NONE)) {
      groups.join(a, b);
    }
  }
  /* Whether a group has an old face, and so reaches the island that it belongs to. */
  Vector<bool> reaches = filled(n, false);
  for (uint32_t i = 0; i < n; i++) {
    if (!p.faces[i].made && island[i] != NONE) {
      reaches[groups.find(i)] = true;
    }
  }
  /* The others join the island across their longest edge. Those that are only beside each other come in a later round. */
  Vector<bool> opened = filled(edges, false);
  for (bool again = true; again;) {
    again = false;
    Vector<uint32_t> best = filled(n, NONE); /* an edge, by group */
    for (uint32_t i = 0; i < edges; i++) {
      const Place::Edge &e = p.edges[i];
      for (int side = 0; side < 2; side++) {
        const uint32_t g = groups.find(e.face[side]);
        if (!p.faces[e.face[side]].made || reaches[g] || !reaches[groups.find(e.face[1 - side])]) {
          continue;
        }
        if (best[g] == NONE || e.length > p.edges[best[g]].length ||
            (e.length == p.edges[best[g]].length && e.id < p.edges[best[g]].id))
        {
          best[g] = i;
        }
      }
    }
    Vector<uint32_t> joins = filled(n, NONE); /* the new island, by group */
    for (uint32_t g = 0; g < n; g++) {
      if (best[g] != NONE) {
        const Place::Edge &e = p.edges[best[g]];
        joins[g] = island[e.face[groups.find(e.face[0]) == g ? 1 : 0]];
        opened[best[g]] = true;
        again = true;
      }
    }
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t g = groups.find(i);
      if (joins[g] != NONE) {
        island[i] = joins[g];
        reaches[g] = true;
      }
    }
  }
  Change out;
  for (uint32_t i = 0; i < edges; i++) {
    const Place::Edge &e = p.edges[i];
    const uint32_t a = island[e.face[0]], b = island[e.face[1]];
    const bool is = view.is_seam(e.row);
    const bool want = !opened[i] && (is || (a != b && a != NONE && b != NONE));
    if (is == want) {
      continue;
    }
    if (!view.seam) {
      sum.missing++;
      continue;
    }
    out.rows.append(e.row);
    out.seam.append(want);
    (want ? sum.marked : sum.cleared)++;
  }
  return out;
}

template <geom::CoordType C> EditCode write(topo::Editor<C> &ed, std::string_view layout, const Change &c)
{
  const litestl::util::string name = UvFamily::column_name<"seam">(layout);
  const int column = role_group<"seam">(ed.complex()).index_of(std::string_view(name));
  return ed.set_attr_bulk(role_grp<"seam">(), uint32_t(column), {c.rows.data(), c.rows.size()}, {c.seam.data(), c.seam.size()});
}

} // namespace

Vector<Islands> islands_of(const topo::ComplexBase &k, std::span<const FaceRef> faces)
{
  Vector<Islands> out;
  const Vector<litestl::util::string> names = layouts(k);
  if (names.size() == 0) {
    return out;
  }
  const Mesh mesh(k);
  for (const litestl::util::string &name : names) {
    out.append(islands_in(k, mesh, name, faces));
  }
  return out;
}

Islands islands_of(const topo::ComplexBase &k, std::string_view layout, std::span<const FaceRef> faces)
{
  if (!has_layout(k, layout)) {
    Islands out;
    out.layout = layout;
    return out;
  }
  return islands_in(k, Mesh(k), layout, faces);
}

template <geom::CoordType C> Vector<FaceRef> faces_around(const topo::Complex<C> &k, std::span<const VertRef> verts)
{
  Vector<uint32_t> rows;
  for (const VertRef v : verts) {
    k.for_each_edge_at(v, [&](EdgeRef e) {
      k.for_each_radial(e, [&](CoedgeRef c) { rows.append(k.face_of(c).i); });
    });
  }
  rows.sort();
  Vector<FaceRef> out;
  for (const uint32_t f : rows) {
    if (out.size() == 0 || out[out.size() - 1].i != f) {
      out.append(FaceRef(f));
    }
  }
  return out;
}

template <geom::CoordType C>
EditCode keep_islands(topo::Editor<C> &ed, std::span<const Islands> before, std::span<const NewFace> faces,
                      std::span<const PersistentId> verts, KeptIslands &out)
{
  out = {};
  if (before.empty()) {
    return EditCode::Ok;
  }
  Place place;
  if (const EditCode c = read_place<C>(std::as_const(ed), faces, verts, place); c != EditCode::Ok) {
    return c;
  }
  KeptIslands sum;
  Vector<Change> changes;
  for (const Islands &b : before) {
    const LayoutView view = LayoutView::of(ed.complex(), b.layout);
    changes.append(view ? plan_change(place, view, b, sum) : Change());
  }
  if (sum.marked + sum.cleared > 0) {
    if (const EditCode c = ed.begin("keep islands"); c != EditCode::Ok) {
      return c;
    }
    for (size_t i = 0; i < before.size(); i++) {
      if (changes[i].rows.size() == 0) {
        continue;
      }
      if (const EditCode c = write<C>(ed, before[i].layout, changes[i]); c != EditCode::Ok) {
        ed.rollback();
        return c;
      }
    }
    if (const EditCode c = ed.commit(); c != EditCode::Ok) {
      return c;
    }
  }
  out = sum;
  return EditCode::Ok;
}

#define UT_KEEP_ISLANDS(C)                                                                                                       \
  template Vector<FaceRef> faces_around<C>(const topo::Complex<C> &, std::span<const VertRef>);                                  \
  template EditCode keep_islands<C>(topo::Editor<C> &, std::span<const Islands>, std::span<const NewFace>,                       \
                                    std::span<const PersistentId>, KeptIslands &);
UT_KEEP_ISLANDS(double)
UT_KEEP_ISLANDS(float)
UT_KEEP_ISLANDS(geom::Lattice)
#undef UT_KEEP_ISLANDS

} // namespace ubertopo::uv
