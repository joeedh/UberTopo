#include "ubertopo/uv/layout.h"

#include <cstring>
#include <string>

namespace ubertopo::uv {

using litestl::attr::MixPolicy;
using litestl::util::string;
using litestl::util::Vector;
using topo::ColumnRule;
using topo::Grp;

Vector<string> layouts(const topo::ComplexBase &k)
{
  return UvFamily::instances(role_group<"coord">(k));
}

bool has_layout(const topo::ComplexBase &k, std::string_view name)
{
  return find<"coord">(k, name) != nullptr;
}

namespace {

/* ensure<R>, remembering in @p added whether it made the column */
template <StrLiteral R> bool ensure_noting(topo::ComplexBase &k, std::string_view name, bool &added)
{
  const string col = UvFamily::column_name<R>(name);
  added = role_group<R>(k).find_any(std::string_view(col)) == nullptr;
  return ensure<R>(k, name) != nullptr;
}

/* as Editor::add_column compares */
template <StrLiteral R> bool column_ok(const topo::ComplexBase &k, std::string_view name)
{
  using D = RoleDef<R>;
  const string col = UvFamily::column_name<R>(name);
  if (!role_group<R>(k).find_any(std::string_view(col))) {
    return true;
  }
  const auto *c = find<R>(k, name);
  if (!c || c->flags() != D::flags) {
    return false;
  }
  typename D::column_type::value_type have{};
  const typename D::column_type::value_type want = D::default_value();
  c->default_bytes(reinterpret_cast<uint8_t *>(&have));
  return std::memcmp(&have, &want, sizeof(want)) == 0;
}

template <StrLiteral R> void remove_role(topo::ComplexBase &k, std::string_view name)
{
  role_group<R>(k).remove(std::string_view(UvFamily::column_name<R>(name)));
}

template <StrLiteral R> std::string rule_name(std::string_view name)
{
  return std::string(std::string_view(UvFamily::column_name<R>(name)));
}

/* The seam's Merge: a target is true if any of its sources is. All sources
 * are read before any target is written (the batch is simultaneous). */
bool mix_or(litestl::attr::ColumnBase &col, const litestl::attr::MixBatch &b, const topo::PropEventInfo &)
{
  using litestl::attr::BoolColumn;
  if (&col.type() != &BoolColumn::static_type()) {
    return false;
  }
  BoolColumn &c = static_cast<BoolColumn &>(col);
  Vector<uint8_t, 16> out;
  out.resize(int(b.targets.size()));
  for (size_t k = 0; k < b.targets.size(); k++) {
    uint8_t any = 0;
    for (uint32_t s = b.offsets[k]; s < b.offsets[k + 1]; s++) {
      any |= uint8_t(c.get(b.sources[s]) != 0);
    }
    out[int(k)] = any;
  }
  for (size_t k = 0; k < b.targets.size(); k++) {
    c.set(b.targets[k], out[int(k)]);
  }
  return true;
}

} // namespace

bool create_layout(topo::ComplexBase &k, std::string_view name)
{
  if (name.empty()) {
    return false;
  }
  bool added[3] = {false, false, false};
  if (ensure_noting<"coord">(k, name, added[0]) && ensure_noting<"seam">(k, name, added[1]) &&
      ensure_noting<"pin">(k, name, added[2]))
  {
    return true;
  }
  /* a conflict: take back what this call added */
  if (added[0]) {
    remove_role<"coord">(k, name);
  }
  if (added[1]) {
    remove_role<"seam">(k, name);
  }
  return false;
}

bool layout_columns_ok(const topo::ComplexBase &k, std::string_view name)
{
  return column_ok<"coord">(k, name) && column_ok<"seam">(k, name) && column_ok<"pin">(k, name) &&
         column_ok<"chart">(k, name) && column_ok<"page">(k, name);
}

uint32_t remove_layout(topo::ComplexBase &k, std::string_view name)
{
  return UvFamily::remove_instance(k.coedges.group(), name) + UvFamily::remove_instance(k.edges.group(), name) +
         UvFamily::remove_instance(k.faces.group(), name);
}

void add_propagation_rules(topo::PropagationRules &rules, std::string_view name)
{
  if (name.empty()) {
    return;
  }
  constexpr MixPolicy copy = MixPolicy::CopyFirst;
  rules.add(ColumnRule{Grp::Coedges, rule_name<"coord">(name), copy, {}, MixPolicy::Interpolate, copy});
  rules.add(ColumnRule{Grp::Edges, rule_name<"seam">(name), copy, MixPolicy::Custom, {}, {}, mix_or});
  rules.add(ColumnRule{Grp::Coedges, rule_name<"pin">(name), copy, copy, MixPolicy::SetDefault, copy});
  rules.add(ColumnRule{Grp::Faces, rule_name<"chart">(name), copy, copy, {}, {}});
  rules.add(ColumnRule{Grp::Faces, rule_name<"page">(name), copy, copy, {}, {}});
}

topo::PropagationRules propagation_rules(std::string_view name)
{
  topo::PropagationRules rules;
  add_propagation_rules(rules, name);
  return rules;
}

LayoutView LayoutView::of(const topo::ComplexBase &k, std::string_view name)
{
  LayoutView v;
  v.coord = find<"coord">(k, name);
  if (v.coord) {
    v.seam = find<"seam">(k, name);
    v.pin = find<"pin">(k, name);
  }
  return v;
}

PinTarget resolve_pin(const LayoutView &v, std::span<const uint32_t> coedges)
{
  PinTarget out;
  if (!v) {
    return out;
  }
  bool agree = true;
  float2 first(0.0f, 0.0f);
  double2 sum(0.0, 0.0);
  for (const uint32_t c : coedges) {
    switch (v.pin_state(c)) {
      case PinState::Unpinned:
        break;
      case PinState::Unset:
      case PinState::Fault:
        out.ignored++;
        break;
      case PinState::Pinned: {
        const float2 &t = v.uv(c);
        if (out.pinned == 0) {
          first = t;
        }
        else if (!(t[0] == first[0] && t[1] == first[1])) {
          agree = false;
        }
        sum[0] += double(t[0]);
        sum[1] += double(t[1]);
        out.pinned++;
        break;
      }
    }
  }
  if (out.pinned == 0) {
    return out;
  }
  if (agree) {
    out.kind = PinTarget::Kind::Hard;
    out.target = double2(double(first[0]), double(first[1]));
  }
  else {
    out.kind = PinTarget::Kind::Soft;
    out.target = double2(sum[0] / double(out.pinned), sum[1] / double(out.pinned));
  }
  return out;
}

} // namespace ubertopo::uv
