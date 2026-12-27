/* The table with all ops of the product (gen/all_ops.h): its types and ops are those of data/proc/all_ops.txt, in
 * that order. Saved graphs name them, so a line that is there may only change if no kept text and no document uses the
 * op (PD-017). A new op or type gets a new line, written with --write.
 *
 *   test_shape_all_ops              all tests
 *   test_shape_all_ops --write DIR  writes DIR/all_ops.txt */

#include "support/proc_building_proof.h"

#include "ubertopo/gen/all_ops.h"
#include "ubertopo/proc/value/list.h"
#include "ubertopo/shape/body/body.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

const char *kind_name(TypeKind kind)
{
  constexpr const char *kNames[] = {"bool", "int",    "float", "string",   "vec2", "vec3", "vec4",
                                    "enum", "opaque", "ref",   "snapshot", "list", "grid", "pair"};
  return kNames[int(kind)];
}

/* A default. @p items are an enum's. */
void add_value(string &out, TypeKind kind, const Vector<string> &items, const Value &v)
{
  if (v.is_none()) {
    return;
  }
  append(out, "=");
  switch (kind) {
  case TypeKind::Bool:
    append(out, v.b ? "true" : "false");
    break;
  case TypeKind::Int:
    append_int(out, v.i);
    break;
  case TypeKind::Enum:
    append(out, view(items[size_t(v.i)]));
    break;
  case TypeKind::String:
    append_quoted(out, view(v.s));
    break;
  case TypeKind::List:
    append_int(out, as_list(v.object.get()) ? as_list(v.object.get())->size() : 0);
    append(out, " entries");
    break;
  default:
    for (int c = 0; c < components(kind); c++) {
      append(out, c ? "," : "");
      append_float(out, v.f[c]);
    }
  }
}
void add_socket(string &out, const OpTable &table, const string &name, TypeId type, const Value &value = Value())
{
  const TypeDef &def = *table.type(type);
  append(out, " ");
  append(out, view(name));
  append(out, ":");
  append(out, view(def.name));
  add_value(out, def.kind, def.items, value);
}

/* A line for each type and each op, in the table's order. */
std::string describe(const OpTable &table)
{
  string out;
  for (TypeId t = 0; t < table.type_count(); t++) {
    const TypeDef &def = *table.type(t);
    append(out, "type ");
    append(out, view(def.name));
    append(out, " ");
    append(out, kind_name(def.kind));
    for (const string &item : def.items) {
      append(out, " ");
      append(out, view(item));
    }
    if (def.list) {
      for (size_t i = 0; i < def.list->fields.size(); i++) {
        const ListType::Field &f = def.list->fields[i];
        add_socket(out, table, f.name, f.type, f.default_value);
        append(out, int(i) == def.list->key ? " (key)" : "");
      }
    }
    append(out, "\n");
  }
  for (int i = 0; i < table.op_count(); i++) {
    const OpDef &op = *table.op(i);
    append(out, "op ");
    append(out, view(op.name));
    append(out, " ");
    append_int(out, op.version);
    append(out, op.tier == OpTier::Exact ? " exact" : " fast");
    append(out, op.role == OpRole::Switch ? " switch" : op.role == OpRole::Plain ? "" : " feedback");
    for (const InputDef &in : op.inputs) {
      append(out, in.optional ? " optional" : " in");
      add_socket(out, table, in.name, in.type, in.default_value);
    }
    for (const ParamDef &param : op.params) {
      append(out, param.structural ? " structural" : " param");
      add_socket(out, table, param.name, param.type, param.default_value);
    }
    for (const OutputDef &o : op.outputs) {
      append(out, " out");
      add_socket(out, table, o.name, o.type);
    }
    append(out, "\n");
  }
  return out.c_str();
}

void test_same_ops()
{
  const OpTable &table = product_table();
  const std::string got = describe(table), want = read_file("all_ops.txt");
  if (got != want) {
    size_t at = 0;
    while (at < got.size() && at < want.size() && got[at] == want[at]) {
      at++;
    }
    const auto line = [&](const std::string &text) {
      const size_t start = at ? text.rfind('\n', at - 1) + 1 : 0;
      return text.substr(start, text.find('\n', start) - start);
    };
    fprintf(stderr, "the first line that differs from all_ops.txt:\n  %s\nit has:\n  %s\n", line(got).c_str(),
            line(want).c_str());
    UT_CHECK(false);
  }
  for (int i = 0; i < table.op_count(); i++) {
    const OpDef &op = *table.op(i);
    UT_CHECK(op.role != OpRole::Plain || op.fn != nullptr);
    UT_CHECK(op.tier == OpTier::Exact);
  }
}

void test_refused()
{
  /* twice: the first op that it adds is there already, so nothing is added */
  OpTable table;
  string why;
  UT_CHECK(generators::add_all_ops(table, why) && why.size() == 0);
  const std::string before = describe(table);
  UT_CHECK(!generators::add_all_ops(table, why));
  UT_CHECK(std::string(why.c_str()).find("math.") != std::string::npos);
  UT_CHECK(describe(table) == before);
  /* a type of the same name, which another part of a program added */
  OpTable other;
  TypeDef body;
  body.name = shape::kBodyType;
  UT_CHECK(other.add_type(body, why) >= 0);
  why = string();
  UT_CHECK(!generators::add_all_ops(other, why));
  UT_CHECK(std::string(why.c_str()).find("body") != std::string::npos);
  /* other names are no problem */
  OpTable more;
  body.name = "crane";
  UT_CHECK(more.add_type(body, why) >= 0 && generators::add_all_ops(more, why));
  UT_CHECK(more.op_count() == table.op_count() && more.type_count() == table.type_count() + 1);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    const std::string text = describe(product_table());
    FILE *f = fopen((std::string(argv[2]) + "/all_ops.txt").c_str(), "wb");
    UT_CHECK(f != nullptr);
    if (f) {
      fwrite(text.data(), 1, text.size(), f);
      fclose(f);
    }
    return ut_test_end();
  }
  test_same_ops();
  test_refused();
  return ut_test_end();
}
