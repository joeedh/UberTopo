/* random.pick: one of some strings for each row, by weight. */

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include "litestl/util/rng.h"

#include <cmath>

namespace ubertopo::proc {

constexpr int kItems = 0, kSeed = 1, kBefore = 2; /* inputs */
constexpr int kName = 0, kChoices = 1;            /* parameters */
constexpr int kItem = 0, kWeight = 1;             /* fields of a choice */

/* The sums of the weights up to and with each choice. */
static bool add_weights(OpCall &call, const List &choices, Vector<double> &sums)
{
  const int blamed = call.given(kBefore) ? kBefore : -1;
  double sum = 0;
  for (int i = 0; i < choices.size(); i++) {
    const double weight = choices.number(i, kWeight);
    if (weight < 0) {
      string message = op_says(call);
      append(message, "choice ");
      append_int(message, i);
      append(message, ", ");
      append_excerpt(message, view(choices.text(i, kItem)));
      append(message, ", has the negative weight ");
      append_float(message, weight);
      call.fail(std::move(message), blamed);
      return false;
    }
    sum += weight;
    sums.append(sum);
  }
  const char *wrong = choices.size() == 0  ? "there are no choices" :
                      sum == 0             ? "the weights of the choices add up to 0" :
                      !std::isfinite(sum) ? "the weights of the choices add up to a number that isn't finite" :
                                            nullptr;
  if (wrong) {
    call.fail(op_says(call) + wrong, blamed);
  }
  return !wrong;
}

/* The first choice whose sum is above @p at, which is less than the last sum. Its weight isn't 0, as its sum
 * would then be that of the choice before it. */
static int choice_at(const Vector<double> &sums, double at)
{
  int from = 0, to = int(sums.size()) - 1;
  while (from < to) {
    const int middle = (from + to) / 2;
    if (sums[middle] > at) {
      to = middle;
    }
    else {
      from = middle + 1;
    }
  }
  return from;
}

/* Exact: SipHash and Philox work on integers, a draw is 53 of the bits as a double, and the rest is sums,
 * one multiplication and comparisons. */
static void random_pick(OpCall &call)
{
  const Records choices = call.records(kChoices, kBefore);
  Vector<double> sums;
  if (!choices || !add_weights(call, *choices.list, sums)) {
    return;
  }
  const Collection &items = call.object<Collection>(kItems);
  const litestl::rng::Stream stream(ident::derive(ident::tag::ProcDraw, "pick", call.input(kSeed).value().i,
                                                  view(call.param(kName).s)));
  const double sum = sums.last();
  CellsBuilder values(CellType::String, items.size());
  for (const Hash128 &key : items.draw_keys()->all()) {
    double at = stream.uniform(litestl::rng::Stream::element_of(key)) * sum;
    if (at >= sum) {
      at = std::nextafter(sum, 0.0); /* the product was rounded up */
    }
    values.add_text(view(choices.list->text(choice_at(sums, at), kItem)));
  }
  string why;
  CellsPtr cells = values.finish(why);
  if (!cells) {
    return call.fail(op_says(call) + why);
  }
  give_column(call, 0, items.ids(), std::move(cells));
}

bool add_random_pick(OpTable &table, string &why)
{
  ListDef def;
  def.name = kChoiceType;
  def.fields.append(FieldDef{"item", kString, Value()});
  def.fields.append(FieldDef{"weight", kFloat, Value()});
  const TypeId choice = table.add_list(std::move(def), why);
  if (choice < 0) {
    return false;
  }
  OpDef op;
  op.name = "random.pick";
  op.inputs.append(InputDef{"items", table.find_type(kCollType), false, Value()});
  op.inputs.append(InputDef{"seed", kInt, false, Value()});
  op.inputs.append(InputDef{"before", choice, true, Value()});
  op.outputs.append(OutputDef{"values", table.find_type(kColumnType)});
  op.params.append(ParamDef{"name", kString, true, Value()});
  op.params.append(ParamDef{"choices", choice, false, Value()});
  op.fn = random_pick;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
