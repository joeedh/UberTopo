/* Whether `test_shape_all_ops --write` and the lines in old_ops.txt stop a developer who changes an op the wrong way:
 * deliberate mistakes, on tables that are made for them (docs/design/procedural-migrations.md). */

#include "support/op_history.h"

using namespace ubertopo::test;

namespace {

bool same_text(const std::string &got, const std::string &want)
{
  if (got != want) {
    fprintf(stderr, "--- got\n%s--- expected\n%s---\n", got.c_str(), want.c_str());
  }
  return got == want;
}

/* all_ops.txt and old_ops.txt, and a developer who changes the table and runs --write. */
struct Files {
  std::string all, old;
  std::string says;

  /* Whether it was written. */
  bool write(const std::string &lines)
  {
    const OpTable table = table_of(lines);
    const NewLines made = write_history(all, old, table);
    says.clear();
    for (const std::string &w : made.wrong) {
      says += w + "\n";
    }
    if (!made.wrong.empty()) {
      return false;
    }
    all = made.all;
    old = made.old;
    UT_CHECK(check_history(OpHistory(all, old), table).empty());
    const NewLines again = write_history(all, old, table);
    UT_CHECK(again.wrong.empty() && again.all == all && again.old == old); /* a second --write changes nothing */
    return true;
  }
  bool refuses(const std::string &lines, const char *what)
  {
    const std::string before = all + old;
    const bool good = !write(lines) && says.find(what) != std::string::npos && all + old == before;
    if (!good) {
      fprintf(stderr, "expected: %s\nit says: %s\n", what, says.c_str());
    }
    return good;
  }
};

const std::string kTypes = "type mate enum fastened slider\ntype stop list key:string (key) at:float\n";
const std::string kStopAdd = "op stop.add 1 exact optional before:stop in key:string in at:float out items:stop\n";
const std::string kFirst = kTypes + kStopAdd + "op sweep 1 exact in curve:float out shape:float\n"
                                               "op mate 1 exact param type:mate=slider param stops:stop out x:float\n";

std::string with(std::string text, const char *from, const std::string &to)
{
  const size_t at = text.find(from);
  UT_CHECK(at != std::string::npos);
  return text.replace(at, std::string(from).size(), to);
}

Files first()
{
  Files f;
  f.all = describe(table_of(kFirst));
  return f;
}

void test_ops()
{
  Files f = first();
  /* any change needs a version, and exactly the next one */
  const std::pair<const char *, const char *> changes[] = {{"in curve:float", "in path:float"},
                                                           {"in curve:float", "in curve:int"},
                                                           {"in curve:float", "optional curve:float"},
                                                           {"in curve:float", "in curve:float=2"},
                                                           {"in curve:float", "in curve:float in more:float=1"},
                                                           {"in curve:float", ""},
                                                           {"out shape:float", "out body:float"},
                                                           {"param type:mate", "structural type:mate"},
                                                           {"param type:mate=slider", "param type:mate"},
                                                           {"sweep 1 exact", "sweep 1 fast"}};
  for (const auto &[from, to] : changes) {
    UT_CHECK(f.refuses(with(kFirst, from, to), "has changed, so its version has to go up by one (it was 1)"));
  }
  UT_CHECK(f.refuses(with(kFirst, "sweep 1", "sweep 3"), "sweep has to go up by one"));
  UT_CHECK(f.refuses(kFirst + "op more 2 exact out x:float", "the new op more has to start with version 1"));

  const std::string second = with(with(kFirst, "curve:", "path:"), "sweep 1", "sweep 2");
  UT_CHECK(f.write(second));
  UT_CHECK(same_text(f.old, "\nop sweep 1 exact in curve:float out shape:float\n"));
  UT_CHECK(f.refuses(kFirst, "sweep has to go up by one (it was 2)")); /* back again */
  /* the same line at a higher version, because the values have another meaning */
  UT_CHECK(f.write(with(second, "sweep 2", "sweep 3")));
  /* removed, and there again: not with a version that it had */
  const std::string without = with(second, "op sweep 2 exact in path:float out shape:float\n", "");
  UT_CHECK(f.write(without));
  UT_CHECK(f.refuses(kFirst, "the new op sweep has to start with version 4, because there was one of that name"));
  UT_CHECK(f.write(with(kFirst, "sweep 1", "sweep 4")));
  const OpHistory h(f.all, f.old);
  UT_CHECK(h.ops.at("sweep").size() == 4 && h.today == 5 && h.ops.at("sweep")[3].from == 4);
  UT_CHECK(h.ops.at("sweep")[1].from == 1 && h.ops.at("sweep")[1].to == 2);
}

void test_types()
{
  Files f = first();
  const auto items = [](const char *list) { return with(kFirst, "enum fastened slider", std::string("enum ") + list); };
  UT_CHECK(f.write(items("fastened hinge slider")));
  f = first();
  UT_CHECK(f.refuses(items("slider fastened"), "the first item of the enum mate was fastened"));
  UT_CHECK(f.refuses(items("fixed fastened slider"), "the first item of the enum mate was fastened"));
  UT_CHECK(f.refuses(items("fixed slider"), "the item fastened of the enum mate is gone"));
  UT_CHECK(f.refuses(items("slider fixed") + "former mate fastened fixed", "the first item of the enum mate"));
  /* renamed. The default in the line of the op has the new name too, and that is no change. */
  UT_CHECK(f.refuses(with(items("fastened sliding"), "=slider", "=sliding"), "the item slider of the enum mate is gone"));
  const std::string renamed = with(items("fixed sliding"), "=slider", "=sliding") +
                              "former mate fastened fixed\nformer mate slider sliding\n";
  UT_CHECK(f.write(renamed));
  UT_CHECK(same_text(f.old, "\ntype mate enum fastened slider\n"));
  UT_CHECK(f.refuses(with(renamed, "former mate slider sliding\n", ""), "the item slider of the enum mate is gone"));
  UT_CHECK(f.refuses(with(renamed, "=sliding", "=fixed"), "the op mate has changed"));

  f = first();
  UT_CHECK(f.refuses(with(with(kFirst, "mate enum fastened slider", "mate opaque"), "param type:mate=slider", "in type:mate"),
                     "the type mate was of the kind enum"));
  /* a list's fields are the inputs of its op, which has a version */
  const std::string more = "type stop list key:string (key) at:float z:float=1\n";
  const std::string longer = with(kFirst, "type stop list key:string (key) at:float\n", more);
  UT_CHECK(f.refuses(with(longer, kStopAdd.c_str(), ""), "the op stop.add has changed"));
  UT_CHECK(f.write(with(longer, "stop.add 1", "stop.add 2")));
  UT_CHECK(f.old.find("type stop list key:string (key) at:float\nop stop.add 1") != std::string::npos);
}

/* Lines that somebody has edited by hand. */
void test_by_hand()
{
  Files f = first();
  UT_CHECK(f.write(with(with(kFirst, "curve:", "path:"), "sweep 1", "sweep 2")));
  const OpTable table = table_of(with(with(kFirst, "curve:", "path:"), "sweep 1", "sweep 2"));
  UT_CHECK(check_history(OpHistory(f.all, f.old), table).size() == 0);
  UT_CHECK(check_history(OpHistory(f.all, ""), table).size() == 1);
  UT_CHECK(check_history(OpHistory(f.all, f.old + f.old), table).size() == 1);
  UT_CHECK(check_history(OpHistory(f.all, f.old + "type mate enum fastened hinge\n"), table).size() == 1);
}

} // namespace

int main()
{
  test_ops();
  test_types();
  test_by_hand();
  return ut_test_end();
}
