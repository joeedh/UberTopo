#include "ubertopo/shape/wire/wire_list.h"

#include "ubertopo/curves/catenary.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace ubertopo::shape {

using ident::PersistentId;
using litestl::util::Map;

int64_t WireList::bytes() const
{
  int64_t sum = int64_t(sizeof(*this)) + int64_t(tubes.size() * sizeof(Tube)) +
                int64_t(transforms.size() * sizeof(float)) + int64_t(tube.size() * sizeof(uint32_t)) +
                int64_t(keys.size() * sizeof(PersistentId)) + int64_t(material.size() * sizeof(int32_t));
  for (const string &name : materials) {
    sum += int64_t(sizeof(string) + name.size());
  }
  return sum;
}

namespace {

std::string_view text_of(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}

/* The wires of a body: the edges that belong to no face (BodyParts::Wire). */
class BodyWires {
public:
  explicit BodyWires(const Body &body)
      : body_(body), radius_(topo::attr::find<WireRadius>(body.k.edges.group())),
        material_(topo::attr::find<WireMaterialName>(body.k.edges.group()))
  {
  }
  /* Calls fn(uint32_t edge) for each. */
  template <typename Fn> void for_each(Fn &&fn) const
  {
    if (!radius_) {
      return;
    }
    body_.k.edges.for_each_live([&](uint32_t e) {
      if (body_.k.edge_coedge(topo::EdgeRef(e)).is_none()) {
        fn(e);
      }
    });
  }
  PersistentId id(uint32_t e) const
  {
    return body_.k.edge_id(topo::EdgeRef(e));
  }
  /* False if the edge has no catenary, which build_body() never gives. @p from is the start, in the body's metres. */
  bool read(uint32_t e, TubeShape &shape, double from[3]) const
  {
    const auto *curve = body_.k.geom.try_get<curves::Catenary3Pool>(body_.k.edges.get<".e.curve">()[e]);
    if (!curve) {
      return false;
    }
    for (int c = 0; c < 3; c++) {
      shape.to[c] = curve->B[c] - curve->A[c];
      from[c] = curve->A[c] * kStep;
    }
    shape.a = curve->a;
    shape.radius = (*radius_)[e];
    return true;
  }
  /* The empty name if nobody stated one. */
  std::string_view material(uint32_t e) const
  {
    const uint32_t name = material_ ? (*material_)[e] : 0;
    return name < body_.materials.size() ? text_of(body_.materials[name]) : std::string_view();
  }

private:
  const Body &body_;
  const WireRadius::column_type *radius_;
  const WireMaterialName::column_type *material_;
};

class Maker {
public:
  explicit Maker(WireList &out) : out_(out)
  {
  }
  /* False if the wire has no tube. */
  bool add(const PlacedMesh::Placement &p, const BodyWires &wires, uint32_t edge)
  {
    TubeShape shape;
    Start start;
    double from[3];
    if (!wires.read(edge, shape, from) || !find_tube(shape, start.tube)) {
      return false;
    }
    start.placement = &p;
    p.matrix.point(from, start.at);
    starts_.append(start);
    out_.tube.append(start.tube);
    out_.keys.append(new_key(p.id, wires.id(edge)));
    const std::string_view own = wires.material(edge);
    out_.material.append(number_of(own.empty() ? text_of(p.material) : own));
    return true;
  }
  /* The origin, the transforms and the box. False if one of them doesn't fit into its numbers. */
  bool place()
  {
    spatial::Box ends;
    for (const Start &s : starts_) {
      ends.add(s.at);
    }
    for (int c = 0; c < 3 && !ends.empty(); c++) {
      out_.origin[c] = std::floor(ends.lo[c] / 2 + ends.hi[c] / 2) + 0.0; /* no -0 */
    }
    out_.transforms.reserve_exact(12 * starts_.size());
    bool finite = true;
    for (const Start &s : starts_) {
      const spatial::Box &tube = out_.tubes[s.tube].box;
      for (int row = 0; row < 3; row++) {
        const float at = float(s.at[row] - out_.origin[row]);
        double lo = out_.origin[row] + at, hi = lo;
        for (int c = 0; c < 3; c++) {
          const float m = float(s.placement->matrix.m[row][c]);
          out_.transforms.append(m);
          lo += std::min(m * tube.lo[c], m * tube.hi[c]);
          hi += std::max(m * tube.lo[c], m * tube.hi[c]);
        }
        out_.transforms.append(at);
        finite = finite && std::isfinite(at) && std::isfinite(lo) && std::isfinite(hi);
        out_.box.lo[row] = std::min(out_.box.lo[row], lo);
        out_.box.hi[row] = std::max(out_.box.hi[row], hi);
      }
    }
    return finite;
  }
  PersistentId content() const
  {
    ident::Hasher128 h(ident::tag::ProcValue);
    h.str("wire list").u64(out_.tubes.size()).u64(out_.materials.size()).u64(out_.count());
    for (const double v : out_.origin) {
      h.f64_canonical(v);
    }
    for (const WireList::Tube &t : out_.tubes) {
      h.h128(t.key);
    }
    for (const string &name : out_.materials) {
      h.str(text_of(name));
    }
    for (size_t i = 0; i < out_.count(); i++) {
      h.h128(out_.keys[i]).u32(out_.tube[i]).i32(out_.material[i]);
    }
    for (const float v : out_.transforms) {
      h.f64_canonical(v);
    }
    return h.finish();
  }

private:
  struct Start {
    const PlacedMesh::Placement *placement = nullptr;
    uint32_t tube = 0;
    /* in the metres of the mesh */
    double at[3];
  };

  bool find_tube(const TubeShape &shape, uint32_t &tube)
  {
    const PersistentId key = tube_key(shape);
    if (const uint32_t *found = tubes_.lookup_ptr(key)) {
      tube = *found;
      return true;
    }
    WireList::Tube fresh{shape, key, {}};
    if (!tube_box(shape, fresh.box)) {
      return false;
    }
    tube = uint32_t(out_.tubes.size());
    tubes_.add(key, tube);
    out_.tubes.append(fresh);
    return true;
  }
  PersistentId new_key(const PersistentId &placement, const PersistentId &wire)
  {
    const PersistentId both = ident::derive(ident::tag::ProcValue, "wire", placement, wire);
    uint32_t before = 0;
    if (uint32_t *found = seen_.lookup_ptr(both)) {
      before = ++*found;
    }
    else {
      seen_.add(both, 0);
    }
    return ident::derive(ident::tag::ProcValue, "wire copy", both, before);
  }
  int32_t number_of(std::string_view name)
  {
    if (name.empty()) {
      return -1;
    }
    for (size_t i = out_.materials.size(); i > 0; i--) { /* there are few, and mostly the last one is meant */
      if (text_of(out_.materials[i - 1]) == name) {
        return int32_t(i - 1);
      }
    }
    out_.materials.append(string(std::string(name).c_str()));
    return int32_t(out_.materials.size() - 1);
  }

  WireList &out_;
  Vector<Start> starts_;
  Map<PersistentId, uint32_t> tubes_, seen_;
};

} // namespace

bool build_wire_list(std::span<const PlacedMesh::Placement> placements, uint64_t most, WireList &out, string &why)
{
  out = WireList();
  const auto fail = [&](const std::string &text) {
    out = WireList();
    why = text.c_str();
    return false;
  };
  uint64_t count = 0;
  for (const PlacedMesh::Placement &p : placements) {
    BodyWires(static_cast<const Body &>(*p.body)).for_each([&](uint32_t) { count++; });
  }
  if (count > most) {
    return fail("there are too many wires: " + std::to_string(count) + ", and at most " + std::to_string(most) +
                " can be drawn");
  }
  out.tube.reserve_exact(size_t(count));
  out.keys.reserve_exact(size_t(count));
  out.material.reserve_exact(size_t(count));
  Maker maker(out);
  bool good = true;
  for (const PlacedMesh::Placement &p : placements) {
    const BodyWires wires(static_cast<const Body &>(*p.body));
    wires.for_each([&](uint32_t edge) { good = good && maker.add(p, wires, edge); });
  }
  if (!good || !maker.place()) {
    return fail("a wire is too far away or too thick: its coordinates don't fit into a float");
  }
  out.content = maker.content();
  return true;
}

} // namespace ubertopo::shape
