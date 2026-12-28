/* random.value and random.turn: a random number and a random turn for each row.
 *
 * Exact: SipHash and Philox work on integers, a draw is 53 of the bits as a double, and the rest is + - *, powers of
 * two and detmath's sincos, which gives the same bits on every machine. */

#include "ubertopo/proc/nodes/scatter/scatter_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"

#include "litestl/math/detmath.h"
#include "litestl/util/rng.h"

#include <cmath>

namespace ubertopo::proc {

using litestl::rng::Stream;

constexpr int kItems = 0, kSeed = 1; /* the inputs that both have */
constexpr int kName = 0;             /* the parameter */

/* The numbers of one op. @p kind keeps them apart from those of every other random op. */
static Stream stream_of(const OpCall &call, const char *kind)
{
  return Stream(
      ident::derive(ident::tag::ProcDraw, kind, call.input(kSeed).value().i, view(call.param(kName).s)));
}

static void random_value(OpCall &call)
{
  constexpr int kFrom = 2, kTo = 3;
  const double from = call.number(kFrom), to = call.number(kTo), range = to - from;
  const char *wrong = !(from <= to)          ? "from is greater than to" :
                      !std::isfinite(range) ? "to - from isn't finite" :
                                              nullptr;
  if (wrong) {
    return call.fail(op_says(call) + wrong, kTo);
  }
  const Collection &items = call.object<Collection>(kItems);
  const Stream stream = stream_of(call, "value");
  CellsBuilder values(CellType::Float, items.size());
  for (const Hash128 &key : items.draw_keys()->all()) {
    double v = from + stream.uniform(Stream::element_of(key)) * range;
    if (v >= to) {
      v = std::nextafter(to, from); /* the sum was rounded up, or the two are equal */
    }
    values.add_float(v + 0.0); /* no -0 */
  }
  string why;
  give_column(call, 0, items.ids(), values.finish(why));
}

static void random_turn(OpCall &call)
{
  constexpr double kHalfTurn = 3.141592653589793;
  const Collection &items = call.object<Collection>(kItems);
  const Stream stream = stream_of(call, "turn");
  CellsBuilder values(CellType::Frame, items.size());
  for (const Hash128 &key : items.draw_keys()->all()) {
    /* half of an angle from 0 up to a full turn */
    double s, c;
    litestl::math::detmath::sincos(stream.uniform(Stream::element_of(key)) * kHalfTurn, &s, &c);
    add_frame(values, level_turn(c, s));
  }
  string why;
  give_column(call, 0, items.ids(), values.finish(why));
}

/* The two inputs, the parameter and the output that both have. */
static bool add_random_op(OpTable &table, const char *name, Vector<InputDef> more, OpFn fn, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  if (coll == kNoType || column == kNoType) {
    why = string(name) + " needs the types coll and column in the table first";
    return false;
  }
  OpDef op;
  op.name = name;
  op.inputs = Vector<InputDef>{InputDef{"items", coll, false, Value()}, InputDef{"seed", kInt, false, Value()}};
  for (InputDef &input : more) {
    op.inputs.append(std::move(input));
  }
  op.outputs.append(OutputDef{"values", column});
  op.params.append(ParamDef{"name", kString, true, Value()});
  op.fn = fn;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

bool add_random_value(OpTable &table, string &why)
{
  Value zero, one;
  zero.type = one.type = kFloat;
  one.f[0] = 1;
  return add_random_op(table, "random.value",
                       {InputDef{"from", kFloat, false, zero}, InputDef{"to", kFloat, false, one}}, random_value, why);
}

bool add_random_turn(OpTable &table, string &why)
{
  return add_random_op(table, "random.turn", {}, random_turn, why);
}

} // namespace ubertopo::proc
