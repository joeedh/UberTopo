#include "ubertopo/proc/nodes/columns/join_equal.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include "litestl/util/map.h"

#include <algorithm>

namespace ubertopo::proc {

constexpr int kItems = 0, kFrom = 1, kBefore = 2, kOneToOne = 3;
constexpr int kColumns = 0, kPrefix = 1, kRef = 2;

static bool can_compare(CellType type)
{
  return type == CellType::Ref || type == CellType::String || type == CellType::Int || type == CellType::Bool;
}

/* The columns that are compared, by entry of the list. */
struct ColumnPairs {
  struct Pair {
    std::string_view column, other;
    const Cells *in_items, *in_from;
  };
  Vector<Pair> pairs;

  bool read(OpCall &call, const Records &records);
  void append_names(string &out) const;
};

/* The call fails, as the column @p name of the input @p input has values that can't be compared. */
static void fail_comparing(OpCall &call, int input, std::string_view name, CellType type)
{
  string message = op_says(call);
  append(message, "the column ");
  append_excerpt(message, name);
  append(message, " of ");
  append(message, view(call.op().inputs[input].name));
  append(message, " has values of the type ");
  append(message, cell_type_name(type));
  append(message, ", but only refs, texts, whole numbers and flags can be compared");
  if (type == CellType::Float) {
    append(message, "; column.floor makes whole numbers of floats");
  }
  call.fail(std::move(message), input);
}

/* False if the call has failed. */
bool ColumnPairs::read(OpCall &call, const Records &records)
{
  if (records.size() == 0) {
    call.fail(op_says(call) + "the list of columns is empty");
    return false;
  }
  for (int i = 0; i < records.size(); i++) {
    Pair p;
    p.column = view(records.list->text(i, 0));
    p.other = view(records.list->text(i, 1));
    p.other = p.other.empty() ? p.column : p.other;
    p.in_items = call.object<Collection>(kItems).find(p.column);
    p.in_from = call.object<Collection>(kFrom).find(p.other);
    if (!p.in_items || !p.in_from) {
      fail_no_column(call, p.in_items ? kFrom : kItems, p.in_items ? p.other : p.column);
      return false;
    }
    const CellType a = p.in_items->type(), b = p.in_from->type();
    if (!can_compare(a) || !can_compare(b)) {
      can_compare(a) ? fail_comparing(call, kFrom, p.other, b) : fail_comparing(call, kItems, p.column, a);
      return false;
    }
    if (a != b) {
      string message = op_says(call);
      append(message, "the column ");
      append_excerpt(message, p.column);
      append(message, " of items has values of the type ");
      append(message, cell_type_name(a));
      append(message, ", but ");
      append_excerpt(message, p.other);
      append(message, " of from has values of the type ");
      append(message, cell_type_name(b));
      call.fail(std::move(message), kFrom);
      return false;
    }
    pairs.append(p);
  }
  return true;
}

/* `, by "mast_next" = "copy_of", "slot" = "slot"` */
void ColumnPairs::append_names(string &out) const
{
  constexpr int kMostNames = 8;
  const int count = int(pairs.size());
  append(out, ", by ");
  for (int i = 0; i < std::min(count, kMostNames); i++) {
    append(out, i == 0 ? "" : ", ");
    append_excerpt(out, pairs[i].column);
    append(out, " = ");
    append_excerpt(out, pairs[i].other);
  }
  if (count > kMostNames) {
    append(out, " and ");
    append_int(out, count - kMostNames);
    append(out, " more");
  }
}

/* What the row @p row has in the columns @p side of all pairs, as one key. False if one of them is an empty ref or an
 * empty text. */
static bool key_of(const ColumnPairs &columns, const Cells *ColumnPairs::Pair::*side, int row, Hash128 &out)
{
  Hasher128 h(ident::tag::ProcColumn);
  for (const ColumnPairs::Pair &p : columns.pairs) {
    const Cells &cells = *(p.*side);
    switch (cells.type()) {
    case CellType::Ref: {
      const PersistentId id = (*cells.refs())[row];
      if (id == ident::kNoId) {
        return false;
      }
      h.h128(id);
      break;
    }
    case CellType::String:
      if (cells.text(row).empty()) {
        return false;
      }
      h.str(cells.text(row));
      break;
    case CellType::Int:
      h.i64(cells.whole(row));
      break;
    default:
      h.boolean(cells.boolean(row));
    }
  }
  out = h.finish();
  return true;
}

/* The rows of `from` by their keys. */
struct RowsByKey {
  /* the first row with the key, and by row the next one that has the same, or -1 */
  litestl::util::Map<Hash128, int> first;
  Vector<int, 1> next;

  explicit RowsByKey(const ColumnPairs &columns, int rows)
  {
    first.reserve(size_t(rows));
    next.resize(size_t(rows));
    for (int row = rows - 1; row >= 0; row--) {
      next[row] = -1;
      Hash128 key;
      if (!key_of(columns, &ColumnPairs::Pair::in_from, row, key)) {
        continue;
      }
      if (int *later = first.lookup_ptr(key)) {
        next[row] = *later;
        *later = row;
      }
      else {
        first.insert(key, row);
      }
    }
  }
};

/* Which rows of `items` have a partner, and which. */
struct Partners {
  Vector<int, 1> match, rest;
  /* by place in `match` */
  RowMap partner;

  bool find(OpCall &call, const ColumnPairs &columns, bool one_to_one);
};

/* False if the call has failed. */
bool Partners::find(OpCall &call, const ColumnPairs &columns, bool one_to_one)
{
  const Collection &items = call.object<Collection>(kItems), &from = call.object<Collection>(kFrom);
  const RowsByKey rows(columns, from.size());
  Vector<int, 1> taken; /* by row of `from`: whose partner it is, or -1 */
  taken.resize(one_to_one ? size_t(from.size()) : 0);
  for (int &row : taken) {
    row = -1;
  }
  for (int row = 0; row < items.size(); row++) {
    Hash128 key;
    const int *found = key_of(columns, &ColumnPairs::Pair::in_items, row, key) ? rows.first.lookup_ptr(key) : nullptr;
    if (!found) {
      rest.append(row);
      continue;
    }
    if (rows.next[*found] >= 0) {
      string message = op_says(call);
      append_row(message, *items.ids(), row);
      append(message, " of items has two partners, ");
      append_row(message, *from.ids(), *found);
      append(message, " and ");
      append_row(message, *from.ids(), rows.next[*found]);
      append(message, " of from");
      columns.append_names(message);
      call.fail(std::move(message), kFrom);
      return false;
    }
    if (one_to_one && taken[*found] >= 0) {
      string message = op_says(call);
      append_row(message, *items.ids(), taken[*found]);
      append(message, " and ");
      append_row(message, *items.ids(), row);
      append(message, " of items have the same partner, ");
      append_row(message, *from.ids(), *found);
      append(message, " of from");
      columns.append_names(message);
      append(message, "; one_to_one allows each partner once");
      call.fail(std::move(message), kItems);
      return false;
    }
    if (one_to_one) {
      taken[*found] = row;
    }
    match.append(row);
    partner.at.append(*found);
  }
  return true;
}

static void join_equal(OpCall &call)
{
  const Records records = call.records(kColumns, kBefore);
  ColumnPairs columns;
  if (!records || !columns.read(call, records)) {
    return;
  }
  const Collection &items = call.object<Collection>(kItems), &from = call.object<Collection>(kFrom);
  const std::string_view ref = view(call.param(kRef).s);
  Vector<string> names;
  if (!joined_names(call, items, kItems, from, view(call.param(kPrefix).s), names)) {
    return;
  }
  if (!ref.empty()) {
    const bool joined = std::any_of(names.begin(), names.end(), [&](const string &name) { return view(name) == ref; });
    if (joined || items.find(ref)) {
      string message = op_says(call);
      append(message, "the ref to the partner can't have the name ");
      append_excerpt(message, ref);
      append(message, joined ? ", because a column of from gets it" : ", because items has such a column");
      return call.fail(std::move(message), joined ? kFrom : kItems);
    }
  }
  Partners partners;
  if (!partners.find(call, columns, call.input(kOneToOne).value().b)) {
    return;
  }
  Collection out = items.some_rows(partners.match);
  if (!join_columns(call, kFrom, partners.partner, names, out)) {
    return;
  }
  if (!ref.empty()) {
    CellsBuilder refs(CellType::Ref, out.size());
    for (int row = 0; row < out.size(); row++) {
      refs.add_ref((*from.ids())[partners.partner[row]]);
    }
    string why;
    out.set(ref, refs.finish(why));
  }
  call.give(0, make_object(std::move(out)));
  call.give(1, make_object(items.some_rows(partners.rest)));
}

bool add_join_equal(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType) {
    why = "attr.join_equal needs the type coll in the table first";
    return false;
  }
  ListDef list;
  list.name = kColumnPairType;
  list.key = "column";
  list.fields.append(FieldDef{"column", kString, Value()});
  list.fields.append(FieldDef{"other", kString, Value()});
  const TypeId pair = table.add_list(std::move(list), why);
  if (pair < 0) {
    return false;
  }
  Value off;
  off.type = kBool;
  OpDef op;
  op.name = "attr.join_equal";
  op.inputs.append(InputDef{"items", coll, false, Value()});
  op.inputs.append(InputDef{"from", coll, false, Value()});
  op.inputs.append(InputDef{"before", pair, true, Value()});
  op.inputs.append(InputDef{"one_to_one", kBool, false, off});
  op.outputs.append(OutputDef{"match", coll});
  op.outputs.append(OutputDef{"rest", coll});
  op.params.append(ParamDef{"columns", pair, false, Value()});
  op.params.append(ParamDef{"prefix", kString, true, Value()});
  op.params.append(ParamDef{"ref", kString, true, Value()});
  op.fn = join_equal;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
