/* shape/: the op body.set_columns, and what a body does with the columns
 * (docs/plans/2026-12-24-barriers-and-power-lines/ ops.md): renaming, the saved form, a prototype.
 *
 *   test_shape_body_columns           all tests
 *   test_shape_body_columns --hashes  prints the hashes that every compiler has to give, after a change
 *   test_shape_body_columns --times   measures; nothing is compared with a limit */

#include "support/proc_op_times.h"
#include "support/proc_sizes.h"
#include "support/shape_saved.h"
#include "support/shape_sweeps.h"

#include "ubertopo/proc/text/text.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::BodyParts;

namespace {

Building house()
{
  return {kRectangle, equal_storeys(2, 3)};
}

Value column_names(const std::vector<const char *> &names)
{
  const TypeId type = sweep_table().find_type(kColumnNameType);
  ListBuilder b(sweep_table().type(type)->list);
  for (const char *name : names) {
    const Value v = text_value(name);
    b.append(&v);
  }
  return list_value(type, b.finish());
}
std::string add_set(DefMaker &d, const std::string &body, const std::string &faces,
                    const std::vector<const char *> &names)
{
  return d.add("body.set_columns", {{"body", body}, {"faces", faces}, {"columns", column_names(names)}});
}
std::string add_faces(DefMaker &d, const std::string &shape)
{
  return d.add("shape.faces", {{"shape", shape}});
}
/* The flag whether the storey is 1. */
std::string with_flag(DefMaker &d, const std::string &rows, const char *name)
{
  const std::string flag =
      d.add("column.compare", {{"a", get_column(d, rows, "number")}, {"op", "equal"}, {"number", number(1)}});
  return set_column(d, rows, name, flag);
}

/* `number int 0 0 1`: a line for each column, with the values in the order of the shape's faces. */
std::string columns_text(const Body &body, const Shape &s)
{
  BodyParts parts;
  UT_CHECK(shape::parts_of(body, parts));
  std::string out;
  for (const BodyParts::Column &column : parts.columns) {
    Vector<int> places;
    for (const PersistentId &id : s.faces().ids()->all()) {
      int at = -1;
      for (int i = 0; i < int(parts.faces.size()); i++) {
        at = parts.faces[i].id == id ? i : at;
      }
      UT_CHECK(at >= 0);
      places.append(at);
    }
    string why;
    const CellsPtr cells = shape::gather_cells(
        column.cells->type(), int(places.size()),
        [&](int i) { return shape::CellSource{column.cells.get(), places[i]}; }, why);
    out += (out.empty() ? "" : "\n") + std::string(column.name.c_str()) + " " + cells_text(*cells);
  }
  return out;
}

/* ---- The op ---- */

void test_columns()
{
  DefMaker d(sweep_table(), "d1");
  const std::string shape = add_building(d, house()), body = add_finish(d, shape);
  const std::string rows = with_flag(d, add_faces(d, shape), "upper");
  const std::string walls = add_filter(d, rows, "class", "wall");
  const std::string all = add_set(d, body, rows, {"number", "upper"});
  const std::string some = add_set(d, body, walls, {"height"});
  const std::string lower = set_column(
      d, walls, "upper",
      d.add("column.compare", {{"a", get_column(d, walls, "number")}, {"op", "equal"}, {"number", number(0)}}));
  d.out("shape", shape);
  for (const std::string &made :
       {body, all, some, add_set(d, all, walls, {"height"}), add_set(d, body, rows, {"upper", "number"}),
        add_set(d, body, rows, {}), add_set(d, all, rows, {"number"}), add_set(d, all, lower, {"upper"})})
  {
    d.out("body", made);
  }
  PartBench b({&d});
  b.run_ok();
  const Shape &s = b.shape(0);
  const auto text = [&](int output) { return columns_text(b.body(output), s); };
  constexpr const char *kNumber = "number int 0 0 0 0 0 1 1 1 1 1 1\n"
                                  "upper bool false false false false false true true true true true true";
  UT_CHECK(is_text(text(1), "") && is_text(text(2), kNumber));
  UT_CHECK(is_text(text(3), "height float 0 3 3 3 3 0 3 3 3 3 0"));
  UT_CHECK(is_text(text(4), (std::string("height float 0 3 3 3 3 0 3 3 3 3 0\n") + kNumber).c_str()));
  /* faces without a row keep what they have */
  UT_CHECK(is_text(text(8), "number int 0 0 0 0 0 1 1 1 1 1 1\n"
                            "upper bool false true true true true true false false false false true"));
  /* nothing changes the body, and the order of the names doesn't matter */
  UT_CHECK(b.r.outputs[6].hash() == b.r.outputs[1].hash() && b.r.outputs[7].hash() == b.r.outputs[2].hash());
  UT_CHECK(b.r.outputs[5].hash() == b.r.outputs[2].hash());
  UT_CHECK(!(b.r.outputs[2].hash() == b.r.outputs[1].hash()) && !(b.r.outputs[3].hash() == b.r.outputs[4].hash()));
}

void test_refusals()
{
  const auto refuses = [](const std::function<std::string(DefMaker &, const std::string &)> &rows, const char *name,
                          const char *part, const char *before = nullptr) {
    DefMaker d(sweep_table(), "d1");
    const std::string shape = add_building(d, house());
    std::string body = add_finish(d, shape);
    const std::string faces = add_faces(d, shape);
    body = before ? add_set(d, body, with_flag(d, faces, before), {before}) : body;
    d.out("body", add_set(d, body, rows(d, faces), {name}));
    return PartBench({&d}).fails(ErrorCode::OpFailed, part);
  };
  const auto same = [](DefMaker &, const std::string &faces) { return faces; };
  UT_CHECK(refuses(same, "", "body.set_columns: a column has an empty name"));
  UT_CHECK(refuses(same, "run", "body.set_columns: faces has no column \"run\"; it has \"area\", "));
  UT_CHECK(
      refuses(same, "class",
              "body.set_columns: the column \"class\" has values of the type string, but a body only takes bool, int "
              "and float"));
  UT_CHECK(refuses(same, "number",
                   "body.set_columns: the column \"number\" has values of the type int, but the body has bool there",
                   "number"));
  const auto foreign = [](DefMaker &d, const std::string &) {
    return add_faces(d, add_building(d, {kEll, equal_storeys(1, 3)}));
  };
  UT_CHECK(refuses(foreign, "number", "isn't a face of the body"));
}

/* ---- What a body does with them ---- */

struct Coloured : PartBench {
  Coloured()
  {
    DefMaker d(*table, "d1");
    const std::string shape = add_building(d, house());
    const std::string body =
        add_set(d, add_finish(d, shape), with_flag(d, add_faces(d, shape), "upper"), {"upper", "number", "height"});
    d.out("shape", shape);
    d.out("body", body);
    use_two_depths(*this, d, {"shape", "body"});
    run_ok();
  }
};

void test_renamed()
{
  Coloured b;
  UT_CHECK(is_text(columns_text(b.body(1), b.shape(0)), columns_text(b.body(3), b.shape(2)).c_str()));
  UT_CHECK(!(b.r.outputs[1].hash() == b.r.outputs[3].hash()));
  const SavedForm form(shape::kBodyType, sweep_table());
  form.check(b.body(1), 31);
  form.check_rename(b.body(1));
  string why;
  const ObjectPtr read = form.read(form.bytes(b.body(1)), why);
  UT_CHECK(read && is_text(columns_text(static_cast<const Body &>(*read), b.shape(0)),
                           columns_text(b.body(1), b.shape(0)).c_str()));

  /* with a correct hash, but values that the op doesn't write */
  Body other = b.body(1);
  using Height = topo::AttrDef<"user.height", litestl::attr::Column<double>>;
  topo::attr::ensure<Height>(other.k.faces.group())->set(0, NAN);
  UT_CHECK(form.refuses(other, "a complex without the columns of a body, or with a number in one that isn't finite"));
  other = b.body(1);
  using Short = topo::AttrDef<"user.short", litestl::attr::Column<uint32_t>>;
  topo::attr::ensure<Short>(other.k.faces.group())->set(0, 1);
  UT_CHECK(form.refuses(other, "a complex that body.finish doesn't make"));
}

/* In a saved state, and in a prototype that is placed. */
void test_kept()
{
  DefMaker d(sweep_table(), "d1");
  const std::string shape = add_building(d, house());
  const std::string body = add_set(d, add_finish(d, shape), add_faces(d, shape), {"number", "height"});
  const std::string read = d.add("feedback.read.body", {{"initial", body}});
  d.add("feedback.write.body", {{"pair", other_output(read, "pair")}, {"value", body}});
  const std::string part = d.add("proto.make.body", {{"content", read}});
  const std::string frame = d.add("frame.make", {{"at", vector_value(5, 6, 7)}});
  d.out("shape", shape);
  d.out("body", body);
  d.out("coll", d.add("place.set", {{"prototype", part}, {"frame", frame}}));
  PartBench b({&d});
  b.run_ok();
  const Prototype &made = as_prototype(*b.coll(2).find("prototype")->prototypes()[0]);
  const Body &placed = static_cast<const Body &>(*made.content().object());
  UT_CHECK(is_text(columns_text(placed, b.shape(0)), columns_text(b.body(1), b.shape(0)).c_str()));
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(read_state(view(saved), *b.table, b.limits, state, error) && hash_state(state) == hash_state(b.state));
  UT_CHECK(good_size("bodies with columns", measure(b)));
}

/* ---- Times and hashes ---- */

void print_times()
{
  /* 9 faces in each storey */
  for (const int storeys : {10, 111}) {
    OpTimer set("body.set_columns", sweep_table());
    DefMaker d(set.table(), "d1");
    const std::string shape = add_building(d, {kCourtyard, equal_storeys(storeys, 3)});
    const std::string made = d.add("timed", {{"body", add_finish(d, shape)},
                                             {"faces", add_faces(d, shape)},
                                             {"columns", column_names({"number", "height"})}});
    d.out("body", made);
    set.print(d, made, (std::to_string(storeys * 9 + 1) + " faces, two columns").c_str());
  }
}

const char *const kHashes[] = {
    "47b3b3d22133da2d852a057069e52b3c",
};
std::vector<std::string> all_hashes()
{
  const Coloured b;
  string text;
  append_hash(text, b.r.outputs[1].hash());
  return {text.c_str()};
}
void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_columns();
  test_refusals();
  test_renamed();
  test_kept();
  test_hashes();
  return ut_test_end();
}
