#pragma once

/* For the tests of shape/overlap/part_overlaps.h: the parts that a run gives, and an answer as text. */

#include "proc_gate.h"
#include "site_bench.h"

#include "ubertopo/shape/overlap/part_overlaps.h"

namespace ubertopo::test {

using shape::OverlapPart;
using shape::PartOverlaps;
using OverlapParts = std::vector<OverlapPart>;

/** Every placed body of the outputs of @p b. For the texts of the copies' rows it needs RunOptions::copy_row_keys. */
inline OverlapParts parts_of(const Bench &b, int object = 0)
{
  Vector<shape::PlacedBody, 1> bodies;
  const auto &outs = b.program.defs[b.program.root].outs;
  for (size_t i = 0; i < outs.size(); i++) {
    string why;
    UT_CHECK(shape::add_bodies(*b.table, outs[i].type, b.r.outputs[i], view(outs[i].name), bodies, why) !=
             shape::BodyList::Wrong);
  }
  OverlapParts out;
  for (const shape::PlacedBody &from : bodies) {
    OverlapPart p;
    p.object = object;
    p.table = from.table;
    p.row_key = from.row_key;
    if (const string *key = b.r.copy_row_keys.find(from.id)) {
      p.copy_row_key = *key;
    }
    p.id = from.id;
    p.body = from.body;
    p.matrix = from.matrix;
    p.material = from.material;
    out.push_back(std::move(p));
  }
  return out;
}
/** The site with the plan @p plan. */
inline OverlapParts site_parts(const SitePlan &plan)
{
  SiteBench b(false);
  b.options.copy_row_keys = true;
  b.use_plan(plan);
  b.run_ok();
  return parts_of(b);
}

inline PartOverlaps find_overlaps(const OverlapParts &parts, const shape::PartOverlapOptions &options = {})
{
  return shape::find_part_overlaps({parts.data(), parts.size()}, options);
}

inline std::string hex_text(const PersistentId &id)
{
  char text[40];
  snprintf(text, sizeof text, "%016llx%016llx", (unsigned long long)id.hi, (unsigned long long)id.lo);
  return text;
}
/** One side of a group, such as "poles 1/6 [concrete]", or "arms 1/6 inside 1". */
inline std::string side_text(const PartOverlaps &all, const PartOverlaps::Side &side)
{
  const PartOverlaps::Table &table = all.tables[side.table];
  std::string out = (table.object ? std::to_string(table.object) + ":" : "") + table.name.c_str() + " " +
                    std::to_string(side.parts) + "/" + std::to_string(table.parts);
  if (side.crossed.size() > 0) {
    out += " [";
    for (size_t i = 0; i < side.crossed.size(); i++) {
      out += (i ? ", " : "") + std::string(side.crossed[i].c_str());
    }
    out += "]";
  }
  return out + (side.inside ? " inside " + std::to_string(side.inside) : "");
}
/** One line, such as "poles 1/6 [concrete] | drive 1/1 [asphalt]: 1". The last number is that of the pairs. */
inline std::string group_text(const PartOverlaps &all, const PartOverlaps::Group &group)
{
  return side_text(all, group.side[0]) + " | " + side_text(all, group.side[1]) + ": " + std::to_string(group.pairs);
}
/** All groups in their order, a line each. */
inline std::string groups_text(const PartOverlaps &all)
{
  std::string out;
  for (const PartOverlaps::Group &group : all.groups) {
    out += group_text(all, group) + "\n";
  }
  return out;
}
/** Everything but the times, with all digits, and with parts named by what doesn't depend on the order of the input. */
inline std::string answer_text(const PartOverlaps &all, const OverlapParts &parts)
{
  char text[200];
  std::string out;
  for (const PartOverlaps::Table &t : all.tables) {
    snprintf(text, sizeof text, "%d %s: %d parts, %d open, %d broken, %llu wires\n", t.object, t.name.c_str(), t.parts,
             t.open, t.broken, (unsigned long long)t.wires);
    out += text;
  }
  for (const PartOverlaps::Group &group : all.groups) {
    snprintf(text, sizeof text, ", %.17g\n", group.widest);
    out += group_text(all, group) + text;
    for (const PartOverlaps::Pair &pair : group.examples) {
      for (const int part : pair.part) {
        const OverlapPart &p = parts[part];
        out += std::to_string(p.object) + " " + p.table.c_str() + "/" + p.row_key.c_str() + "/" + p.copy_row_key.c_str() +
               "/" + hex_text(p.id) + " ";
      }
      snprintf(text, sizeof text, "%.17g at %.17g %.17g %.17g\n", pair.diameter, pair.at[0], pair.at[1], pair.at[2]);
      out += text;
    }
  }
  for (const PartOverlaps::Rest &r : all.rest) {
    snprintf(text, sizeof text, "tables %d %d: %llu undecided, %llu skipped\n", r.table[0], r.table[1],
             (unsigned long long)r.undecided, (unsigned long long)r.skipped);
    out += text;
  }
  for (const PartOverlaps::SamePlace &s : all.same_place) {
    snprintf(text, sizeof text, "objects %d %d: %d parts in one place\n", s.object[0], s.object[1], s.parts);
    out += text;
  }
  snprintf(text, sizeof text, "%.17g, %llu pairs, %llu compared, %llu units, %llu pairs of triangles\n", all.tolerance,
           (unsigned long long)all.pairs, (unsigned long long)all.compared, (unsigned long long)all.work,
           (unsigned long long)all.triangle_pairs);
  return out + text;
}

/** @p parts in another order, which @p seed decides. */
inline OverlapParts mixed(OverlapParts parts, uint64_t seed)
{
  for (size_t i = parts.size(); i > 1; i--) {
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    std::swap(parts[i - 1], parts[size_t((seed >> 33) % i)]);
  }
  return parts;
}
/** The number of the first part of @p table with this key in one of its two texts, or -1. */
inline int find_part(const OverlapParts &parts, const char *table, const char *key = "")
{
  for (size_t i = 0; i < parts.size(); i++) {
    const OverlapPart &p = parts[i];
    if (std::string(p.table.c_str()) == table && (!*key || std::string(p.row_key.c_str()) == key ||
                                                  std::string(p.copy_row_key.c_str()) == key))
    {
      return int(i);
    }
  }
  return -1;
}
/** A solid box whose lowest corner is at the origin. Equal sizes give one object. */
inline proc::ObjectPtr box_body(std::array<double, 3> size)
{
  static std::map<std::array<double, 3>, proc::ObjectPtr> made;
  proc::ObjectPtr &body = made[size];
  if (!body) {
    PlaceBench b;
    b.table = &product_table();
    DefMaker d(*b.table, "d1");
    d.out("body", add_box_body(d, size, 0));
    use_defs(b, {&d});
    b.run_ok();
    body = b.r.outputs[0].shared_object();
  }
  return body;
}
/** A box without a material of its own, which is a table with the name @p table and has the material `<table> paint`.
 * It is turned by @p turned degrees about its corner at the origin, made larger by @p scale, and moved to @p at. */
inline OverlapPart box_part(const char *table, std::array<double, 3> size, std::array<double, 3> at, double turned = 0,
                            double scale = 1, bool mirrored = false)
{
  OverlapPart p;
  p.table = table;
  p.material = (std::string(table) + " paint").c_str();
  p.id = ident::derive(ident::tag::TestOnly, table, int64_t(at[0] * 1000), int64_t(at[1] * 1000));
  p.body = box_body(size);
  const double angle = turned * 3.14159265358979323846 / 180, c = std::cos(angle) * scale, s = std::sin(angle) * scale;
  const double y = mirrored ? -1 : 1;
  p.matrix = proc::FrameMatrix{{{c, -s * y, 0, at[0]}, {s, c * y, 0, at[1]}, {0, 0, scale, at[2]}}};
  return p;
}
/** Trees of @p parts in a square of @p side by @p side, @p apart metres from each other, with the first one at (@p x,
 * @p y). They stand at the height @p z, and are the parts of an object of their own,
 * whose tables come before all others. */
inline void add_forest(OverlapParts &parts, int side, double apart, double x, double y, double z)
{
  OverlapParts trees;
  for (const OverlapPart &p : parts) {
    if (std::string(p.table.c_str()) == "trees") {
      trees.push_back(p);
    }
  }
  for (int i = 0; i < side * side; i++) {
    OverlapPart p = trees[size_t(i) % trees.size()];
    p.object = -1;
    p.table = "forest";
    p.id = ident::derive(ident::tag::TestOnly, "forest", int64_t(i));
    p.matrix.m[0][3] = x + apart * (i % side);
    p.matrix.m[1][3] = y + apart * (i / side);
    p.matrix.m[2][3] = z;
    parts.push_back(std::move(p));
  }
}

} // namespace ubertopo::test
