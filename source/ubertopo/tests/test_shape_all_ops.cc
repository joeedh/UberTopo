/* The table with all ops of the product (gen/all_ops.h): its types and ops are those of data/proc/all_ops.txt, in
 * that order. Saved graphs name them, so a line that is there may only change if no kept text and no document uses the
 * op (PD-017), until old graphs are migrated (PD-052). A new op or type gets a new line, written with --write.
 *
 *   test_shape_all_ops              all tests
 *   test_shape_all_ops --write DIR  writes DIR/all_ops.txt */

#include "support/op_lines.h"
#include "support/proc_building_proof.h"

#include "ubertopo/gen/all_ops.h"
#include "ubertopo/shape/body/body.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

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
    /* coredcc has no node type with a socket or parameter of these names */
    const auto fits = [](const string &name) {
      const std::string_view n(name.c_str());
      return n != "length" && n != "active";
    };
    for (const InputDef &input : op.inputs) {
      UT_CHECK(fits(input.name));
    }
    for (const OutputDef &output : op.outputs) {
      UT_CHECK(fits(output.name));
    }
    for (const ParamDef &param : op.params) {
      UT_CHECK(fits(param.name));
    }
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
