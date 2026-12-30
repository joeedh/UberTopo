#pragma once

/* For test_proc_kept_texts: the results of a run that gives tables, as text and as a hash. */

#include "proc_building_proof.h"

#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/proc/nodes/place/assembly.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::test {

using shape::BodyParts;

inline std::string text_hash(const std::string &text)
{
  return hash_text(ident::derive(ident::tag::TestOnly, std::string_view(text)));
}

/** What the kept texts' test compares (PD-017, PD-052), for a run that gives tables and maybe a few numbers: every row
 * with its columns, and every body once. It uses no format of the library, so that a new format changes nothing. */
class Tables {
public:
  explicit Tables(const RunResult &r)
  {
    for (const Datum &d : r.outputs) {
      if (!d.object() && d.type() == product_table().find_type("vec2")) {
        for (const int c : {0, 1}) {
          append(out_, c ? " " : "vec2 ");
          append_float(out_, d.value().f[c]);
        }
        append(out_, "\n");
        continue;
      }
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
/** For people: the rows of each table, with the different prototypes in brackets: `9 9(1) 24(3)`. An assembly has its
 * tables with their names: `[poles 9(1) arms 24(3)]`. */
inline std::string tables_text(const RunResult &r)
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

} // namespace ubertopo::test
