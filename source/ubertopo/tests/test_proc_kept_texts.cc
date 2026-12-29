/* The promise of PD-017: later versions still read these texts of procedural graphs, and get the same buildings,
 * power lines, barriers, ground with a road, plants, a fenced site, and a line of masts with wires
 * (docs/design/procedural-ir-text.md, "Old texts"). The texts are in data/proc/kept/. No program writes that folder.
 *
 * If this test fails, the reader or an op is wrong, and not the files. A change that needs another text gets another
 * file and another row in kKept, and the rows that are there stay.
 *
 *   test_proc_kept_texts             all tests
 *   test_proc_kept_texts --describe  prints the row of kKept for each file, for a new one */

#include "support/proc_building_proof.h"

#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/proc/nodes/place/assembly.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::BodyParts;

namespace {

struct Kept {
  const char *name;
  /* Of the bytes of the two files. */
  const char *graph, *values;
  /* Of describe(), or of describe_tables(). */
  const char *result;
  /* The number of faces of each class, or what tables_text() says. */
  const char *classes;
  /* The run gives tables of placed parts, and not one placed building. */
  bool tables = false;
};
constexpr Kept kKept[] = {
    {"building-1", "7e58e54863569b9b706ebc9e403db09c", "e631306b56ed877c9faf4f330b78d4e7",
     "bb5f09e625f732ffaeefb110ee4e0052", "1 door 3 floor 6 parapet 156 reveal 1 roof 10 tall_window 18 wall 28 window"},
    {"house-1", "092ed84342e953d396ea8463d9575dcb", "eeba465cb9e66fd2b377988038a819fe",
     "f9ec0da5c3c2e735140033d3668a2589", "3 floor 2 gable 80 reveal 2 roof 8 wall 20 window"},
    {"power-line-1", "499b6a09f4658821792e58f78541368b", "15ad991f193686b90aaa64adedbb5027",
     "6bf090749c0d12acc509562f2aff5c89",
     "9 9(1) 9(1) 27(1) 24(20) 8(8)", true},
    {"barriers-1", "81a2c9f50a7f6a611e2fca88b9c8572b", "b05a0bd74815dd84e3f9bcc0a6913533",
     "e01f4b3178bc31c0e96728174ef9ca2e",
     "1(1) 39(1) 1(1) 4(1) 1(1)", true},
    {"joined-pole-1", "5f40f7cc089bf22d7d4872f62b62b03b", "fbe5b2a14fc8cdcb2fd0ecd5335a1424",
     "951ca2e09284f4e784d09dd5c5bbae69",
     "9 9(1) 24(20) 8(8)", true},
    {"terrain-road-1", "0b5901cf9348c9586caab0873d830236", "8b78a8961d9bd003e749cce3e00ca4db",
     "171c4319f659f0433f19187884314088",
     "1(1) 38", true},
    {"stand-1", "b48ed83d05e65dcb6f20ab643fa96e2b", "1f9f5fa388474745b0b3f24c24be0686",
     "2f926146dccd636f2ff0a8d50ca7f72b",
     "1(1) 100(9) 1 3 26", true},
    {"hedge-1", "431c1c43e46b068cdd545b332cfeac97", "a0991bddd47de6030da67182ecfe3ffd",
     "bb7142a38b36feffb9cc7c6672dc84f2",
     "45(1) 5(1)", true},
    {"small-site-1", "07625a659ec1ebc9590f4cb7917b4acd", "561195dc6bcf0faa54e1ee69cfd68515",
     "9f40240bac7e5ebcb7eaa0d1debcf908",
     "1(1) [buildings 3(3) fence 1(1) fence posts 95(1) gate posts 2(1) gate leaves 2(1) "
     "drive 1(1)] [poles 13(1) arms 13(1)] 414(9) 18(9) "
     "[masts 4(1) pan units 4(1) cameras 4(1)]", true},
    {"small-site-parts-1", "82377aefc5a22108b47e46ab97fd42cb", "f07c2b5f4eaa1a3ed589769e413ce63d",
     "bef350d222e23bdb9263e77b20443d1a",
     "1(1) 4(4) 16 [bolts 2(1) flags 2(1) leaves 2(1) posts 2(1)] "
     "[bolts 6(1) flags 6(1) leaves 6(1) posts 6(1)] "
     "[bolts 12(1) flags 12(1) leaves 12(1) posts 12(1)]", true},
    {"mast-line-1", "2c6d51c0dedd9f3e9c5f7e4d2facfc01", "76462f7baa876a7ffbabe274c5bbbb35",
     "9b1e2544001b753c4947dd64b27016f4",
     "8 [poles 6(1) arms 6(1) insulators 12(1) wires 8(8) wires to the other kind 2(2)] "
     "[poles 2(1) arms 4(1) insulators 12(1) wires 6(3) wires to the other kind 2(2)] 2 4 12 12", true},
};

std::string text_hash(const std::string &text)
{
  return hash_text(ident::derive(ident::tag::TestOnly, std::string_view(text)));
}

/* Everything that the promise is about, written by this test alone, so that no format of a value is part of it. */
std::string describe(const RunResult &r)
{
  string out;
  const auto point = [&](const Point3 &p) {
    for (const int64_t v : p) {
      append(out, " ");
      append_int(out, v);
    }
  };
  const auto id = [&](const char *what, const PersistentId &v) {
    append(out, what);
    append_hash(out, v);
  };
  const Placements items = placed_building(r);
  id("placed ", items.id(0));
  const FrameMatrix m = items.matrix(0);
  constexpr double kOwn[4][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  for (const auto &own : kOwn) {
    double world[3];
    m.point(own, world);
    for (const double v : world) {
      append(out, " ");
      append_float(out, v);
    }
  }
  for (const auto &[face_id, face] : faces_of(r)) {
    id("\nface ", face_id);
    id(" draw ", face.draw_key);
    id(" front ", face.space[0]);
    id(" back ", face.space[1]);
    append(out, " ");
    append_quoted(out, face.name);
    append(out, " ");
    append_quoted(out, face.material);
    append(out, " ");
    append_float(out, face.thickness);
    for (const std::vector<Point3> &loop : face.loops) {
      append(out, " |");
      for (const Point3 &p : loop) {
        point(p);
      }
    }
  }
  append(out, "\n");
  return out.c_str();
}

/* The same for a run that gives tables, and maybe a few numbers: every row with its columns, and every body once. */
class Tables {
public:
  explicit Tables(const RunResult &r)
  {
    for (const Datum &d : r.outputs) {
      if (!d.object()) {
        append(out_, "number ");
        append_int(out_, d.value().i);
        append(out_, "\n");
        continue;
      }
      if (d.type() != product_table().find_type(kAssemblyType)) {
        table(static_cast<const Collection &>(*d.object()));
        continue;
      }
      const AssemblyTables &parts = static_cast<const AssemblyTables &>(*d.object());
      append(out_, "assembly\n");
      for (int i = 0; i < parts.size(); i++) {
        append_quoted(out_, view(parts.name(i)));
        append(out_, " ");
        table(parts.items(i));
      }
    }
  }
  std::string text() const
  {
    return out_.c_str();
  }

private:
  void id(const char *what, const PersistentId &v)
  {
    append(out_, what);
    append_hash(out_, v);
  }
  void numbers(const Cells &cells, int row, int count)
  {
    for (int c = 0; c < count; c++) {
      append(out_, " ");
      append_float(out_, cells.number(row, c));
    }
  }
  void table(const Collection &items)
  {
    append(out_, "table\n");
    for (int row = 0; row < items.size(); row++) {
      id("row ", (*items.ids())[row]);
      id(" draw ", (*items.draw_keys())[row]);
      for (const Collection::Column &column : items.columns()) {
        const Cells &cells = *column.cells;
        append(out_, " ");
        append_quoted(out_, view(column.name));
        switch (cells.type()) {
        case CellType::Bool:
          append(out_, cells.boolean(row) ? " true" : " false");
          break;
        case CellType::Int:
          append(out_, " ");
          append_int(out_, cells.whole(row));
          break;
        case CellType::String:
          append(out_, " ");
          append_quoted(out_, cells.text(row));
          break;
        case CellType::Ref:
          id(" ", (*cells.refs())[row]);
          break;
        case CellType::Prototype:
          append(out_, " ");
          append_int(out_, cells.place(row));
          break;
        default:
          numbers(cells, row, cell_numbers(cells.type()));
        }
      }
      append(out_, "\n");
    }
    if (const Cells *prototypes = items.find(kPrototypeColumn)) {
      for (const ObjectPtr &p : prototypes->prototypes()) {
        prototype(static_cast<const Prototype &>(*p));
      }
    }
  }
  void prototype(const Prototype &p)
  {
    append(out_, "prototype");
    for (const Connector &c : p.connectors()) {
      append(out_, " ");
      append_quoted(out_, view(c.name));
      append(out_, " ");
      append_quoted(out_, view(c.kind));
      for (const double v : c.frame.at) {
        append(out_, " ");
        append_float(out_, v);
      }
      for (const double v : c.frame.turn) {
        append(out_, " ");
        append_float(out_, v);
      }
    }
    append(out_, "\n");
    const Body &body = static_cast<const Body &>(*p.content().object());
    BodyParts parts;
    UT_CHECK(shape::parts_of(body, parts));
    faces(body, parts);
    curves(parts);
    for (const BodyParts::Wire &w : parts.wires) {
      id("wire ", w.id);
      id(" draw ", w.draw_key);
      append(out_, " ");
      append_quoted(out_, view(parts.materials[w.material]));
      append(out_, " ");
      append_float(out_, w.radius);
      append(out_, " ");
      append_float(out_, w.catenary);
      point(parts.vertices[w.from].at);
      point(parts.vertices[w.to].at);
      append(out_, "\n");
    }
  }
  void faces(const Body &body, const BodyParts &parts)
  {
    std::map<PersistentId, int> places;
    for (const BodyParts::Face &f : parts.faces) {
      places.emplace(f.id, int(places.size()));
    }
    for (const auto &[face_id, face] : faces_of(body.k, body)) {
      id("face ", face_id);
      id(" draw ", face.draw_key);
      id(" front ", face.space[0]);
      id(" back ", face.space[1]);
      append(out_, " ");
      append_quoted(out_, face.name);
      append(out_, " ");
      append_quoted(out_, face.material);
      append(out_, " ");
      append_float(out_, face.thickness);
      for (const BodyParts::Column &column : parts.columns) {
        const Cells &cells = *column.cells;
        const int at = places.at(face_id);
        append(out_, " ");
        append_quoted(out_, view(column.name));
        append(out_, " ");
        append_float(out_, cells.type() == CellType::Bool ? double(cells.boolean(at)) : cells.as_float(at));
      }
      for (const std::vector<Point3> &loop : face.loops) {
        append(out_, " |");
        for (const Point3 &p : loop) {
          for (const int64_t v : p) {
            append(out_, " ");
            append_int(out_, v);
          }
        }
      }
      append(out_, "\n");
    }
  }
  /* What the corners don't say, in whole steps: three places on each curve, sorted, and the middle of each piece of
   * ground. Lanes and slopes are straight between their edges. Bodies without curved faces have none of this. */
  void curves(const BodyParts &parts)
  {
    const auto place = [](string &out, const curves::Vec<3> &p) {
      for (int c = 0; c < 3; c++) {
        append(out, " ");
        append_int(out, llround(p[c]));
      }
    };
    std::vector<std::string> lines;
    for (const BodyParts::Edge &e : parts.edges) {
      if (e.curve.none()) {
        continue;
      }
      const PersistentId from = parts.vertices[e.from].id, to = parts.vertices[e.to].id;
      const bool along = from < to;
      const auto curve = curves::curve3(parts.geometry, e.curve);
      string line = "curve ";
      append_hash(line, along ? from : to);
      append(line, " ");
      append_hash(line, along ? to : from);
      for (const double part : {0.25, 0.5, 0.75}) {
        curves::Vec<3> p;
        curve->eval(e.t0 + (e.t1 - e.t0) * (along ? part : 1 - part), 0, &p, curves::Side::Above);
        place(line, p);
      }
      lines.push_back(line.c_str());
    }
    std::sort(lines.begin(), lines.end());
    for (const std::string &line : lines) {
      append(out_, line.c_str());
      append(out_, "\n");
    }
    uint32_t corner = 0, loop = 0;
    for (const BodyParts::Face &f : parts.faces) {
      double middle[2] = {0, 0};
      const uint32_t count = parts.loop_sizes[loop];
      for (uint32_t i = 0; i < count; i++) {
        const auto &at = parts.vertices[parts.corners[corner + i]].at;
        middle[0] += double(at[0].raw) / count;
        middle[1] += double(at[1].raw) / count;
      }
      for (uint32_t i = 0; i < f.loops; i++) {
        corner += parts.loop_sizes[loop++];
      }
      if (f.surface.none() || view(parts.classes[f.name]) != "terrain") {
        continue;
      }
      curves::Vec<3> p;
      curves::surface(parts.geometry, f.surface)->eval(middle[0], middle[1], 0, &p);
      id("ground ", f.id);
      place(out_, p);
      append(out_, "\n");
    }
  }
  void point(const geom::Point<geom::Lattice> &p)
  {
    for (int c = 0; c < 3; c++) {
      append(out_, " ");
      append_int(out_, int64_t(p[c].raw));
    }
  }

  string out_;
};
/* For people: the rows of each table, with the different prototypes in brackets: `9 9(1) 24(3)`. An assembly has its
 * tables with their names: `[poles 9(1) arms 24(3)]`. */
std::string tables_text(const RunResult &r)
{
  std::string out;
  const auto rows = [&](const Collection &items) {
    const Cells *prototypes = items.find(kPrototypeColumn);
    out += std::to_string(items.size());
    out += prototypes ? "(" + std::to_string(prototypes->prototypes().size()) + ")" : "";
  };
  for (const Datum &d : r.outputs) {
    if (!d.object()) {
      continue;
    }
    out += out.empty() ? "" : " ";
    if (d.type() != product_table().find_type(kAssemblyType)) {
      rows(static_cast<const Collection &>(*d.object()));
      continue;
    }
    const AssemblyTables &parts = static_cast<const AssemblyTables &>(*d.object());
    for (int i = 0; i < parts.size(); i++) {
      out += (i == 0 ? "[" : " ") + std::string(view(parts.name(i))) + " ";
      rows(parts.items(i));
    }
    out += "]";
  }
  return out;
}

/* What the files of @p name give now. */
struct Now {
  std::string graph, values, result, classes;
  explicit Now(const std::string &name, bool tables)
  {
    const std::string graph_text = read_file("kept/" + name + ".graph.txt");
    const std::string values_text = read_file("kept/" + name + ".values.txt");
    graph = text_hash(graph_text);
    values = text_hash(values_text);
    Bench b;
    b.table = &product_table();
    b.options.tier = RunTier::Strict;
    b.use(graph_text);
    Error error;
    if (!read_values(values_text, b.program, *b.table, b.layout, hash_graph_text(graph_text), Limits(), b.values,
                     error))
    {
      fprintf(stderr, "%s: %s\n", name.c_str(), error.describe().c_str());
      UT_CHECK(false);
      return;
    }
    b.run_ok();
    result = text_hash(tables ? Tables(b.r).text() : describe(b.r));
    classes = tables ? tables_text(b.r) : classes_text(faces_of(b.r));
  }
};

void test_kept()
{
  for (const Kept &want : kKept) {
    const Now now(want.name, want.tables);
    if (now.graph != want.graph || now.values != want.values) {
      fprintf(stderr,
              "the files data/proc/kept/%s.* were changed. Later versions have to read them as they are: put them "
              "back, and add another file for what is new\n",
              want.name);
      UT_CHECK(false);
      continue;
    }
    UT_CHECK(is_text(now.classes, want.classes));
    UT_CHECK(is_text(now.result, want.result));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--describe")) {
    for (const Kept &kept : kKept) {
      const Now now(kept.name, kept.tables);
      printf("    {\"%s\", \"%s\", \"%s\",\n     \"%s\",\n     \"%s\"%s},\n", kept.name, now.graph.c_str(),
             now.values.c_str(), now.result.c_str(), now.classes.c_str(), kept.tables ? ", true" : "");
    }
    return ut_test_end();
  }
  test_kept();
  return ut_test_end();
}
