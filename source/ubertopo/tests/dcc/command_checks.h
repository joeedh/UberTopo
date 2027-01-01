#pragma once

/* What tests of single commands share (plan 2026-12-23-complex-feedback-
 * commands): that a command describes its inputs and outputs, and moving the
 * vertices of a block as a script does. Include it after dcc_rig.h. */

#include "ubertopo/dcc/complex_positions.h"
#include "ubertopo/dcc/complex_views.h"

#include <cstdio>
#include <span>
#include <vector>

namespace {

/** True if the command @p id and each of its inputs and outputs has a
 * description; names those that don't. With @p fields, also each field of an
 * input or output that is a list of structs. */
[[maybe_unused]] bool described(cd::Runtime &rt, const char *id, bool fields = false)
{
  const cd::CommandDef *d = rt.ext<cd::CommandRegistry>().find(id);
  if (!d) {
    fprintf(stderr, "  %s: no such command\n", id);
    return false;
  }
  bool ok = d->descriptionText().size() > 0;
  const auto check = [&](const cd::PropertyDef &p, const char *what) {
    if (p.description().size() == 0) {
      fprintf(stderr, "  %s: %s %s has no description\n", id, what, p.apiName().c_str());
      ok = false;
    }
  };
  const auto check_fields = [&](const cd::PropertyDef &p, const char *what) {
    const cd::ListMeta *list = p.listMeta();
    const cd::StructMeta *item = list && fields ? list->item->structMeta() : nullptr;
    for (int j = 0; item && j < item->count(); j++) {
      check(item->at(j), what);
    }
  };
  for (int i = 0; i < d->inputCount(); i++) {
    check(d->inputDef(i), "input");
    check_fields(d->inputDef(i), "input field");
  }
  for (int i = 0; i < d->outputCount(); i++) {
    check(d->outputDef(i), "output");
    check_fields(d->outputDef(i), "output field");
  }
  return ok;
}

/** Whether output @p name has a value. */
[[maybe_unused]] bool given(const cd::PropertyBag &out, const char *name)
{
  const cd::PropValue *v = out.get(name);
  return v && !v->isUndefined();
}

/** Moves each vertex of @p h at p to fn(p), with ubertopo.complex.setPositions.
 * The regions are out of date afterwards. */
template <class Fn> void move_vertices(Rig &r, cd::BlockHandle h, Fn &&fn)
{
  using d3 = litestl::math::double3;
  const Complex<C> &k = r.data(h).complex();
  std::vector<uint8_t> ids;
  std::vector<double> ps;
  k.verts.for_each_live([&](uint32_t v) {
    const d3 p = k.pos(VertRef(v)), q = fn(p);
    if (q[0] == p[0] && q[1] == p[1] && q[2] == p[2]) {
      return;
    }
    ids.resize(ids.size() + 16);
    dcc::views_detail::put_id(ids.data() + ids.size() - 16, k.vert_id(VertRef(v)));
    for (int i = 0; i < 3; i++) {
      ps.push_back(q[i]);
    }
  });
  const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetPositionsCommand);
  UT_CHECK(def != nullptr);
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
  UT_CHECK(in.set("ids", cd::PropValue::ofBytes(std::span<const uint8_t>(ids.data(), ids.size()))).ok());
  UT_CHECK(in.set("positions", cd::PropValue::ofBytes(std::span<const uint8_t>(
                                   reinterpret_cast<const uint8_t *>(ps.data()), ps.size() * sizeof(double))))
               .ok());
  const cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  setPositions: %s\n", out.status().message());
  }
  UT_CHECK(k.regions_dirty);
}

} // namespace
