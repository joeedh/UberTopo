#include "ubertopo/shape/implicit/implicit_ops.h"

#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/implicit/implicit_body.h"
#include "ubertopo/shape/implicit/implicit_partial.h"
#include "ubertopo/shape/implicit/implicit_report.h"

#include <algorithm>
#include <cmath>
#include <thread>

namespace ubertopo::shape {

using namespace proc;
using implicit::MeshFault;

/* In the order of their definitions in the table. */
enum Input { kLow, kHigh, kDetail };
enum Param { kText, kUnit };
enum Output { kBody, kReport };

constexpr double kMetersPerUnit[] = {1, 0.01, 0.001};
constexpr int64_t kMostTriangles = 1'000'000;
/* More threads make the mesher hardly faster, and several graphs can run at once. */
constexpr int kMostThreads = 8;

static double cell_of(double detail)
{
  return detail / 3;
}

static bool read_text(std::string_view text, double detail, implicit::ModelText &out, string &why)
{
  implicit::ReadFault fault;
  if (implicit::read_model(text, {.overlap = cell_of(detail) * 1e-6}, out, fault)) {
    return true;
  }
  why = string();
  if (fault.line > 0) {
    append(why, "line ");
    append_int(why, fault.line);
    if (fault.column > 0) {
      append(why, ", column ");
      append_int(why, fault.column);
    }
    append(why, ": ");
  }
  append(why, view(fault.text));
  return false;
}

constexpr const char *kBadDetail = "detail has to be a number above 0";

static bool good_detail(double detail)
{
  return detail > 0 && std::isfinite(detail);
}

bool check_implicit(const ImplicitSettings &settings, string &why)
{
  for (int a = 0; a < 3; a++) {
    const double low = settings.low[a], high = settings.high[a];
    if (!std::isfinite(low) || !std::isfinite(high) || !(low < high)) {
      why = "low has to be below high on each axis, and both have to be numbers";
      return false;
    }
  }
  if (!good_detail(settings.detail)) {
    why = kBadDetail;
    return false;
  }
  implicit::ModelText model;
  return read_text(settings.text, settings.detail, model, why);
}

/* The mesher speaks of cells, and the user can only choose the detail. */
static string mesh_fault_text(const MeshFault &fault, const implicit::Model &model, const implicit::ModelText &text)
{
  using Kind = MeshFault::Kind;
  string out;
  if (const int line = fault.kind == Kind::not_a_number ? implicit::line_of_bad_value(model, text, fault.at) : 0) {
    append(out, "line ");
    append_int(out, line);
    append(out, ": ");
  }
  append(out, fault.message());
  const bool has_place = fault.kind > Kind::nothing_there || (fault.kind == Kind::nothing_there && fault.count > 0);
  if (has_place) {
    append(out, ". The place is ");
    append_place(out, fault.at);
  }
  switch (fault.kind) {
  case Kind::too_many_triangles:
    append(out, ". A detail of about ");
    append_short(out, 3 * fault.cell);
    append(out, " would fit");
    break;
  case Kind::cell_too_small:
  case Kind::cell_too_large:
  case Kind::grid_too_large:
    append(out, ". A cell is a third of the detail");
    break;
  case Kind::nothing_there:
  case Kind::cant_be_repaired:
  case Kind::solid_in_solid:
  case Kind::hollow_in_hollow:
  case Kind::hollow_in_nothing:
    if (has_place) {
      append(out, ". A cell is a third of the detail");
    }
    break;
  default:
    break;
  }
  return out;
}

static void body_implicit(OpCall &call)
{
  const double detail = call.number(kDetail);
  if (!good_detail(detail)) {
    call.fail(kBadDetail, kDetail);
    return;
  }
  implicit::ModelText text;
  string why;
  if (!read_text(view(call.param(kText).s), detail, text, why)) {
    call.fail(std::move(why));
    return;
  }
  implicit::Model model;
  if (const implicit::FormulaError error = model.build(text.formula)) {
    call.fail(string("the program can't be used: ") + error.message);
    return;
  }

  const int unit = int(call.param(kUnit).i);
  implicit::MeshOptions options;
  for (int a = 0; a < 3; a++) {
    options.lo[a] = call.input(kLow).value().f[a];
    options.hi[a] = call.input(kHigh).value().f[a];
  }
  options.cell = cell_of(detail);
  options.meters_per_unit = kMetersPerUnit[unit];
  options.threads = std::clamp(int(std::thread::hardware_concurrency()), 1, kMostThreads);
  /* a body has an id for each triangle and each vertex, and half as many vertices as triangles */
  options.most_triangles = std::min(kMostTriangles, call.max_ids() / 2);

  implicit::TriangleMesh mesh;
  implicit::Pieces pieces;
  implicit::MeshReport report;
  MeshFault fault;
  Vector<uint8_t> faulty;
  const bool made = make_mesh(model, options, mesh, pieces, report, fault, call.wants_partial() ? &faulty : nullptr);

  Vector<PartNames> parts;
  for (const implicit::PartText &part : text.parts) {
    parts.append({part.name, part.material});
  }
  const litestl::util::span<const PartNames> names(parts.data(), parts.size());
  if (!made) {
    call.fail(mesh_fault_text(fault, model, text));
    if (has_partial(fault)) {
      call.show_partial([&](PartialMesh &out) {
        return show_mesh_fault(model, options, fault, std::move(mesh), std::move(faulty), names, kImplicitUnits[unit],
                               out);
      });
    }
    return;
  }
  Body body;
  ImplicitBodyFault refused;
  const ImplicitBodyNames body_names{
      {}, {}, names, [&](std::string_view what, uint64_t key) { return call.make_id(what, key); }};
  if (!body_of_mesh(mesh, pieces, body_names, false, options.meters_per_unit, body, refused)) {
    append(refused.text, ". The place is ");
    append_place(refused.text, refused.at);
    call.fail(std::move(refused.text));
    call.show_partial([&](PartialMesh &out) {
      show_refused_mesh(mesh, refused, names, out);
      return true;
    });
    return;
  }
  Value said;
  said.type = kString;
  said.s = implicit_report(
      {mesh, pieces, report, names, kImplicitUnits[unit], options.meters_per_unit, detail, options.cell});
  call.give(kReport, std::move(said));
  call.give(kBody, make_object(std::move(body)));
}

bool add_implicit_ops(OpTable &table, string &why)
{
  const TypeId body = table.find_type(kBodyType);
  if (body == kNoType) {
    why = "body.implicit needs the type body in the table first";
    return false;
  }
  TypeDef units;
  units.name = kImplicitUnitType;
  units.kind = TypeKind::Enum;
  for (const char *unit : kImplicitUnits) {
    units.items.append(unit);
  }
  const TypeId unit = table.add_type(std::move(units), why);
  if (unit < 0) {
    return false;
  }
  Value low, high, detail;
  low.type = high.type = kVec3;
  detail.type = kFloat;
  const ImplicitSettings defaults;
  for (int a = 0; a < 3; a++) {
    low.f[a] = defaults.low[a];
    high.f[a] = defaults.high[a];
  }
  detail.f[0] = defaults.detail;
  OpDef op;
  op.name = kImplicitOp;
  op.inputs = Vector<InputDef>{InputDef{"low", kVec3, false, low}, InputDef{"high", kVec3, false, high},
                               InputDef{"detail", kFloat, false, detail}};
  op.outputs = Vector<OutputDef>{OutputDef{"body", body}, OutputDef{"report", kString}};
  op.params = Vector<ParamDef>{ParamDef{"text", kString, false, Value()}, ParamDef{"unit", unit, false, Value()}};
  op.tier = OpTier::Exact;
  op.fn = body_implicit;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::shape
