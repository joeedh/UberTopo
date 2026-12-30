#include "ubertopo/ops/chamfer/chamfer_follow.h"

#include <cstring>

#include "ubertopo/ops/op_support.h"

namespace ubertopo::ops::chamfer_detail {

using ident::ElemKind;
using topo::EditCode;
using topo::Grp;
using From = ChamferMaterial::From;

namespace {

/** Whether @p a is larger by more than rounding explains. */
bool larger(double a, double b)
{
  return a > b && a - b > 1e-9 * a;
}

} // namespace

template <geom::CoordType C>
EditCode Follow<C>::check(const std::map<uint32_t, uint32_t> &corners, ChamferResult &out)
{
  const std::string_view name = in_.material_column;
  const auto no = [&](ChamferRefusal r, ElemKind kind, PersistentId id, std::string text) {
    refuse(out, r, EditCode::BadArgument, kind, id, "a setting for the material can't be used");
    out.message = std::move(text);
    return EditCode::BadArgument;
  };
  uint32_t size = 0;
  if (!name.empty()) {
    const std::string quoted = "\"" + std::string(name) + "\"";
    const litestl::attr::AttrGroup &g = topo::group_of(k_, Grp::Faces);
    const litestl::attr::ColumnBase *column = nullptr;
    for (uint32_t i = 0; i < g.column_count(); i++) {
      if (std::string_view(g.name(i)) == name) {
        column = &g.column(i);
        column_ = i;
      }
    }
    if (!column) {
      for (const Grp other : {Grp::Verts, Grp::Edges, Grp::Loops, Grp::Coedges, Grp::Sides}) {
        if (topo::group_of(k_, other).find_any(name)) {
          return no(ChamferRefusal::ColumnGroup, ElemKind::Face, ident::kNoId,
                    "the column " + quoted + " belongs to another kind of element, not to faces");
        }
      }
      return no(ChamferRefusal::NoColumn, ElemKind::Face, ident::kNoId, "faces have no column " + quoted);
    }
    if (column_ < g.builtin_count() || !copies_values(*column)) {
      return no(ChamferRefusal::BadColumn, ElemKind::Face, ident::kNoId,
                "the column " + quoted + " is UberTopo's own or refers to other data, so it can't be set");
    }
    size = column->elem_size();
  }

  const auto check_one = [&](const ChamferMaterial &m, ElemKind kind, PersistentId id) {
    if (m.from != From::Custom) {
      return EditCode::Ok;
    }
    if (column_ == NONE) {
      return no(ChamferRefusal::CustomWithoutColumn, kind, id, "a custom value is given, but no column to write it to");
    }
    if (m.value.size() != size) {
      return no(ChamferRefusal::ValueSize, kind, id,
                "a custom value has " + std::to_string(m.value.size()) + " bytes, but the column's values have " +
                    std::to_string(size));
    }
    return EditCode::Ok;
  };
  if (const EditCode c = check_one(in_.material, ElemKind::Edge, ident::kNoId); c != EditCode::Ok) {
    return c;
  }
  for (const ChamferEdge &e : in_.edges) {
    if (e.material) {
      if (const EditCode c = check_one(*e.material, ElemKind::Edge, k_.edge_id(e.edge)); c != EditCode::Ok) {
        return c;
      }
    }
  }
  for (const ChamferCornerMaterial &m : in_.corner_materials) {
    const uint32_t v = m.vertex.i;
    if (!corners.count(v)) {
      const bool live = v < k_.verts.capacity() && k_.verts.live(v);
      return no(ChamferRefusal::BadOverride, ElemKind::Vertex, live ? k_.vert_id(m.vertex) : ident::kNoId,
                "a material is set for a vertex where no chamfer ends");
    }
    if (!at_corner_.emplace(v, &m.material).second) {
      return no(ChamferRefusal::BadOverride, ElemKind::Vertex, k_.vert_id(m.vertex), "two materials are set for a corner");
    }
    if (const EditCode c = check_one(m.material, ElemKind::Vertex, k_.vert_id(m.vertex)); c != EditCode::Ok) {
      return c;
    }
  }
  return EditCode::Ok;
}

template <geom::CoordType C> void Follow<C>::set(PlanChamfer &c, const std::vector<PlanFace> &faces) const
{
  const ChamferEdge &e = in_.edges[c.input];
  const ChamferMaterial &m = e.material ? *e.material : in_.material;
  if (m.from == From::SideA || m.from == From::SideB) {
    c.follow = m.from == From::SideB;
    return;
  }
  /* If both sides have the same material, either gives it. The larger one still decides which face the other columns
   * come from, so the material needs no comparison here. */
  const PlanFace &a = faces[c.face[0]], &b = faces[c.face[1]];
  c.follow = larger(b.area, a.area) || (!larger(a.area, b.area) && b.id < a.id);
  if (m.from == From::Custom) {
    c.value = m.value;
  }
}

template <geom::CoordType C>
std::vector<uint8_t> Follow<C>::value_of(const PlanChamfer &c, uint32_t side, const std::vector<PlanFace> &faces) const
{
  std::vector<uint8_t> out(c.value.begin(), c.value.end());
  if (!out.empty()) {
    return out;
  }
  const uint32_t row = faces[c.face[side]].face.i;
  if (column_ == NONE) {
    out.resize(sizeof row);
    std::memcpy(out.data(), &row, sizeof row);
    return out;
  }
  const litestl::attr::ColumnBase &column = topo::group_of(k_, Grp::Faces).column(column_);
  out.resize(column.elem_size());
  column.get_bytes(row, out.data());
  return out;
}

template <geom::CoordType C>
void Follow<C>::set(PlanEnd &e, const Plan<C> &p, std::vector<uint32_t> beside) const
{
  const PlanCornerRing &r = p.corners[e.corner];
  if (beside.empty()) {
    for (const int c : r.chamfer) {
      if (c >= 0) {
        beside.push_back(uint32_t(c));
      }
    }
  }
  std::sort(beside.begin(), beside.end());
  beside.erase(std::unique(beside.begin(), beside.end()), beside.end());

  const auto it = at_corner_.find(r.vert.i);
  const From from = it == at_corner_.end() ? From::Automatic : it->second->from;
  struct Group {
    std::vector<uint8_t> value;
    uint32_t count = 0;
    double area = 0;
    uint32_t largest = NONE; /* its largest chamfer */
    double largest_area = 0;
  };
  const auto side_of = [&](const PlanChamfer &c) {
    return from == From::SideA ? 0u : from == From::SideB ? 1u : c.follow;
  };
  std::vector<Group> groups;
  for (const uint32_t i : beside) { /* by the ids of the edges, so the first one wins a tie */
    PlanChamfer c = p.chamfers[i];
    if (from == From::SideA || from == From::SideB) {
      c.value = {}; /* the faces count, not what the edge was given */
    }
    std::vector<uint8_t> value = value_of(c, side_of(c), p.faces);
    auto g = std::find_if(groups.begin(), groups.end(), [&](const Group &x) { return x.value == value; });
    if (g == groups.end()) {
      groups.emplace_back();
      g = groups.end() - 1;
      g->value = std::move(value);
    }
    /* before the corners cut it, so that equal chamfers have equal areas on every kind of coordinates */
    const double area = c.length * length(sub(c.off[1], c.off[0]));
    g->count++;
    g->area += area;
    if (g->largest == NONE || larger(area, g->largest_area)) {
      g->largest = i;
      g->largest_area = area;
    }
  }
  const Group *best = &groups[0];
  for (const Group &g : groups) {
    if (g.count > best->count || (g.count == best->count && larger(g.area, best->area))) {
      best = &g;
    }
  }
  const PlanChamfer &c = p.chamfers[best->largest];
  e.chamfer = best->largest;
  e.side = side_of(c);
  e.like = c.face[e.side];
  e.value = from == From::Custom ? it->second->value : from == From::Automatic ? c.value : std::span<const uint8_t>();
}

template class Follow<double>;
template class Follow<float>;
template class Follow<geom::Lattice>;

} // namespace ubertopo::ops::chamfer_detail
