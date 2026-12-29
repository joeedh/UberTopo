#include "ubertopo/shape/overlap/part_overlaps.h"

#include "ubertopo/shape/draw/tessellated_body.h"
#include "ubertopo/shape/overlap/part_solid.h"

#include "litestl/util/map.h"
#include "litestl/util/set.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <compare>
#include <memory>

namespace ubertopo::shape {

using Set = litestl::util::Set<int>;
using Clock = std::chrono::steady_clock;

static double ms_since(Clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

namespace {

/* More pairs than this of one pair of tables aren't kept in memory. No limit of work gets that far. */
constexpr size_t kMostPairs = size_t(1) << 20;

struct Source {
  const proc::ObjectPtr *body = nullptr;
  PartSolid solid;
  /** Made when it is asked for. */
  proc::Hash128 content;
  bool hashed = false;
};

struct Part {
  int input = 0, source = 0, table = 0;
  spatial::Box box;
  topo::Placement place;
  bool compared = false;
  /** Only while pairs with it are left. */
  std::unique_ptr<topo::PlacedSolid> placed;
  Vector<int> paint;
  size_t paints = 0;
  uint64_t pairs_left = 0;
};

struct Members {
  /** Places in `parts` of those that are in the group, and of those that are inside. */
  Set in[2], inside[2];
};

struct TablePair {
  int table[2];
  /** Places in `parts`. */
  Vector<std::pair<int, int>> pairs;
  size_t next = 0;
  uint64_t undecided = 0, skipped = 0;
  /** Places in the list of groups. */
  Vector<int, 4> groups;
};

/** A box that contains the placed box. */
spatial::Box placed_box(const spatial::Box &b, const topo::Placement &p)
{
  spatial::Box out;
  double lo[3], hi[3];
  for (int r = 0; r < 3; r++) {
    lo[r] = hi[r] = p.m[r][3];
    double size = std::fabs(p.m[r][3]);
    for (int c = 0; c < 3; c++) {
      const double x = p.m[r][c] * b.lo[c], y = p.m[r][c] * b.hi[c];
      lo[r] += std::min(x, y);
      hi[r] += std::max(x, y);
      size += std::max(std::fabs(x), std::fabs(y));
    }
    lo[r] -= size * 0x1p-40;
    hi[r] += size * 0x1p-40;
  }
  out.add(lo);
  out.add(hi);
  return out;
}
bool is_finite(const spatial::Box &b)
{
  bool good = true;
  for (int c = 0; c < 3; c++) {
    good = good && std::isfinite(b.lo[c]) && std::isfinite(b.hi[c]);
  }
  return good;
}
/** Whether @p a is in @p b, which may be smaller by @p room. */
bool is_within(const spatial::Box &a, const spatial::Box &b, double room)
{
  for (int c = 0; c < 3; c++) {
    if (a.lo[c] < b.lo[c] - room || a.hi[c] > b.hi[c] + room) {
      return false;
    }
  }
  return true;
}

int compare_matrices(const proc::FrameMatrix &a, const proc::FrameMatrix &b)
{
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      if (a.m[r][c] != b.m[r][c]) {
        return a.m[r][c] < b.m[r][c] ? -1 : 1;
      }
    }
  }
  return 0;
}

class Finder {
public:
  Finder(std::span<const OverlapPart> input, const PartOverlapOptions &options) : input_(input), options_(options) {}

  PartOverlaps run()
  {
    const Clock::time_point start = Clock::now();
    read_parts();
    number_materials();
    out_.solids_ms = ms_since(start);
    const Clock::time_point compare = Clock::now();
    find_pairs();
    compare_pairs();
    out_.compare_ms = ms_since(compare) - out_.materials_ms;
    finish_groups();
    return std::move(out_);
  }

private:
  const proc::Hash128 &content(int source)
  {
    Source &s = *sources_[source];
    if (!s.hashed) {
      ident::Hasher128 h(ident::tag::ProcValue);
      body_fns().hash(**s.body, h);
      s.content = h.finish();
      s.hashed = true;
    }
    return s.content;
  }

  /* The solids, and the parts and tables in their order. */
  void read_parts();
  bool comes_before(const Part &a, const Part &b);
  void number_materials();
  void find_pairs();
  void compare_pairs();
  void compare_two(TablePair &of, int a, int b);
  void add_overlap(TablePair &of, int a, int b, const topo::Overlap &found);
  void place(Part &p);
  void finish_groups();

  std::span<const OverlapPart> input_;
  const PartOverlapOptions &options_;
  PartOverlaps out_;
  Vector<std::unique_ptr<Source>> sources_;
  Vector<Part> parts_;
  /** All names of materials, sorted by their bytes. */
  Vector<string> names_;
  litestl::util::Map<string, int> number_of_;
  Vector<TablePair> table_pairs_;
  /** The materials of a group's two sides, and its parts. */
  struct Crossed {
    Vector<int, 4> of[2];
  };
  Vector<Crossed> crossed_;
  Vector<std::unique_ptr<Members>> members_;
};

bool Finder::comes_before(const Part &a, const Part &b)
{
  const OverlapPart &p = input_[a.input], &q = input_[b.input];
  if (p.object != q.object) {
    return p.object < q.object;
  }
  const string OverlapPart::*texts[] = {&OverlapPart::table, &OverlapPart::row_key, &OverlapPart::copy_row_key};
  for (const auto text : texts) {
    if (const int order = text_of(p.*text).compare(text_of(q.*text))) {
      return order < 0;
    }
  }
  if (p.id != q.id) {
    return p.id < q.id;
  }
  if (const int order = compare_matrices(p.matrix, q.matrix)) {
    return order < 0;
  }
  if (const int order = text_of(p.material).compare(text_of(q.material))) {
    return order < 0;
  }
  return a.source != b.source && content(a.source) < content(b.source);
}

void Finder::read_parts()
{
  litestl::util::Map<const proc::Object *, int> known;
  for (int i = 0; i < int(input_.size()); i++) {
    const OverlapPart &from = input_[i];
    const int *old = known.lookup_ptr(from.body.get());
    Part p;
    p.input = i;
    p.source = old ? *old : int(sources_.size());
    if (!old) {
      known.add(from.body.get(), p.source);
      auto source = std::make_unique<Source>();
      source->body = &from.body;
      source->solid.build(static_cast<const Body &>(*from.body));
      sources_.append(std::move(source));
    }
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 4; c++) {
        p.place.m[r][c] = from.matrix.m[r][c];
      }
    }
    parts_.append(std::move(p));
  }
  std::sort(parts_.begin(), parts_.end(), [&](const Part &a, const Part &b) { return comes_before(a, b); });
  for (Part &p : parts_) {
    const OverlapPart &from = input_[p.input];
    if (out_.tables.isEmpty() || out_.tables.last().object != from.object || out_.tables.last().name != from.table) {
      PartOverlaps::Table table;
      table.object = from.object;
      table.name = from.table;
      out_.tables.append(std::move(table));
    }
    p.table = int(out_.tables.size()) - 1;
    PartOverlaps::Table &table = out_.tables.last();
    const PartSolid &solid = sources_[p.source]->solid;
    table.wires += solid.wires;
    if (!solid.has_faces) {
      continue;
    }
    table.parts++;
    if (solid.state == PartSolid::State::Open) {
      table.open++;
      continue;
    }
    p.box = solid.state == PartSolid::State::Closed ? placed_box(solid.box, p.place) : spatial::Box();
    p.compared = is_finite(p.box);
    table.broken += p.compared ? 0 : 1;
  }
}

void Finder::number_materials()
{
  litestl::util::Set<string> all;
  for (const auto &source : sources_) {
    int last = -1;
    for (const uint32_t own : source->solid.own) {
      if (int(own) != last) {
        last = int(own);
        all.add(string(std::string(own_name(static_cast<const Body &>(**source->body), own)).c_str()));
      }
    }
  }
  for (const Part &p : parts_) {
    all.add(input_[p.input].material);
  }
  for (const string &name : all) {
    names_.append(name);
  }
  std::sort(names_.begin(), names_.end(), [](const string &a, const string &b) { return text_of(a) < text_of(b); });
  for (int i = 0; i < int(names_.size()); i++) {
    number_of_.add(names_[i], i);
  }
}

/* A sweep along x. */
void Finder::find_pairs()
{
  Vector<int> order;
  for (int i = 0; i < int(parts_.size()); i++) {
    if (parts_[i].compared) {
      order.append(i);
    }
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    const double x = parts_[a].box.lo[0], y = parts_[b].box.lo[0];
    return x != y ? x < y : a < b;
  });
  litestl::util::Map<uint64_t, int> known;
  for (int i = 0; i < int(order.size()); i++) {
    const Part &p = parts_[order[i]];
    const bool asked = input_[p.input].asked;
    for (int j = i + 1; j < int(order.size()) && parts_[order[j]].box.lo[0] <= p.box.hi[0]; j++) {
      const Part &q = parts_[order[j]];
      if (!(asked || input_[q.input].asked) || !p.box.overlaps(q.box)) {
        continue;
      }
      out_.pairs++;
      /* the parts are sorted by their tables */
      const int a = std::min(order[i], order[j]), b = std::max(order[i], order[j]);
      const uint64_t key = uint64_t(uint32_t(parts_[a].table)) << 32 | uint32_t(parts_[b].table);
      const int *old = known.lookup_ptr(key);
      const int at = old ? *old : int(table_pairs_.size());
      if (!old) {
        known.add(key, at);
        TablePair made;
        made.table[0] = parts_[a].table;
        made.table[1] = parts_[b].table;
        table_pairs_.append(std::move(made));
      }
      TablePair &of = table_pairs_[at];
      if (of.pairs.size() < kMostPairs) {
        of.pairs.append({a, b});
      }
      else {
        of.skipped++;
      }
    }
  }
  std::sort(table_pairs_.begin(), table_pairs_.end(), [](const TablePair &a, const TablePair &b) {
    return a.table[0] != b.table[0] ? a.table[0] < b.table[0] : a.table[1] < b.table[1];
  });
  for (TablePair &of : table_pairs_) {
    std::sort(of.pairs.begin(), of.pairs.end());
    for (const auto &[a, b] : of.pairs) {
      parts_[a].pairs_left++;
      parts_[b].pairs_left++;
    }
  }
}

void Finder::compare_pairs()
{
  bool any = true;
  while (any && out_.work < options_.total_work) {
    any = false;
    for (TablePair &of : table_pairs_) {
      if (of.next < of.pairs.size() && out_.work < options_.total_work) {
        const auto [a, b] = of.pairs[of.next++];
        compare_two(of, a, b);
        any = true;
      }
    }
  }
  for (TablePair &of : table_pairs_) {
    of.skipped += of.pairs.size() - of.next;
    if (of.undecided + of.skipped > 0) {
      out_.rest.append(PartOverlaps::Rest{{of.table[0], of.table[1]}, of.undecided, of.skipped});
    }
  }
}

void Finder::place(Part &p)
{
  if (p.placed) {
    return;
  }
  const Source &source = *sources_[p.source];
  const Body &body = static_cast<const Body &>(**source.body);
  p.placed = std::make_unique<topo::PlacedSolid>();
  source.solid.place(p.place, *p.placed);
  const int without = *number_of_.lookup_ptr(input_[p.input].material);
  uint32_t last = 0;
  int number = -1;
  Set different;
  p.paint.reserve_exact(source.solid.own.size());
  for (const uint32_t own : source.solid.own) {
    if (number < 0 || own != last) {
      const std::string_view name = own_name(body, own);
      number = name.empty() ? without : *number_of_.lookup_ptr(string(std::string(name).c_str()));
      last = own;
      different.add(number);
    }
    p.paint.append(number);
  }
  p.paints = different.size();
}

void Finder::compare_two(TablePair &of, int a, int b)
{
  Part &p = parts_[a], &q = parts_[b];
  const OverlapPart &from = input_[p.input], &other = input_[q.input];
  const bool same = from.object != other.object && from.id == other.id &&
                    compare_matrices(from.matrix, other.matrix) == 0 &&
                    (p.source == q.source || content(p.source) == content(q.source));
  if (same) {
    auto at = std::find_if(out_.same_place.begin(), out_.same_place.end(), [&](const PartOverlaps::SamePlace &s) {
      return s.object[0] == from.object && s.object[1] == other.object;
    });
    if (at == out_.same_place.end()) {
      out_.same_place.append(PartOverlaps::SamePlace{{from.object, other.object}, 1});
    }
    else {
      (*at).parts++;
    }
  }
  else {
    place(p);
    place(q);
    topo::OverlapOptions options;
    options.tolerance = options_.tolerance;
    options.max_work = options_.pair_work;
    options.measure_work = options_.measure_work;
    const topo::Overlap found = topo::overlap(*p.placed, *q.placed, options);
    out_.compared++;
    out_.work += found.work;
    out_.tolerance = std::max(out_.tolerance, found.tolerance);
    if (found.status == topo::OverlapStatus::Undecided) {
      of.undecided++;
    }
    else if (found.status == topo::OverlapStatus::Overlapping) {
      add_overlap(of, a, b, found);
    }
  }
  for (Part *one : {&p, &q}) {
    if (--one->pairs_left == 0) {
      one->placed.reset();
      one->paint = Vector<int>();
    }
  }
}

void Finder::add_overlap(TablePair &of, int a, int b, const topo::Overlap &found)
{
  const Clock::time_point start = Clock::now();
  const Part &p = parts_[a], &q = parts_[b];
  Crossed crossed;
  out_.triangle_pairs += find_crossed({*p.placed, {p.paint.data(), p.paint.size()}, p.paints},
                                      {*q.placed, {q.paint.data(), q.paint.size()}, q.paints}, found.tolerance,
                                      crossed.of[0], crossed.of[1]);
  out_.materials_ms += ms_since(start);
  bool inside[2] = {false, false};
  if (crossed.of[0].isEmpty()) {
    inside[0] = is_within(p.placed->bounds, q.placed->bounds, found.tolerance);
    inside[1] = is_within(q.placed->bounds, p.placed->bounds, found.tolerance);
    if (inside[0] && inside[1]) {
      inside[0] = inside[1] = false; /* two equal parts in one place */
    }
  }
  /* within one table, neither part is the first one by itself */
  int part[2] = {a, b};
  if (of.table[0] == of.table[1] &&
      (std::ranges::lexicographical_compare(crossed.of[1], crossed.of[0]) || (inside[1] && !inside[0])))
  {
    std::swap(part[0], part[1]);
    std::swap(crossed.of[0], crossed.of[1]);
    std::swap(inside[0], inside[1]);
  }
  int at = -1;
  for (const int g : of.groups) {
    if (std::ranges::equal(crossed_[g].of[0], crossed.of[0]) && std::ranges::equal(crossed_[g].of[1], crossed.of[1])) {
      at = g;
    }
  }
  if (at < 0) {
    at = int(out_.groups.size());
    of.groups.append(at);
    PartOverlaps::Group made;
    for (int s = 0; s < 2; s++) {
      made.side[s].table = of.table[s];
      for (const int name : crossed.of[s]) {
        made.side[s].crossed.append(names_[name]);
      }
    }
    out_.groups.append(std::move(made));
    crossed_.append(std::move(crossed));
    members_.append(std::make_unique<Members>());
  }
  PartOverlaps::Group &group = out_.groups[at];
  Members &members = *members_[at];
  group.pairs++;
  group.widest = std::max(group.widest, found.diameter);
  for (int s = 0; s < 2; s++) {
    members.in[of.table[0] == of.table[1] ? 0 : s].add(part[s]);
    if (inside[s]) {
      members.inside[s].add(part[s]);
    }
  }
  /* the pairs come in their order, so the earlier one of two equal widths stays in front */
  size_t place = group.examples.size();
  while (place > 0 && group.examples[place - 1].diameter < found.diameter) {
    place--;
  }
  if (place < size_t(std::max(options_.pairs_per_group, 0))) {
    group.examples.append(PartOverlaps::Pair{{parts_[part[0]].input, parts_[part[1]].input}, found.diameter, found.centre});
    std::rotate(group.examples.begin() + place, group.examples.end() - 1, group.examples.end());
    if (group.examples.size() > size_t(options_.pairs_per_group)) {
      group.examples.resize(size_t(options_.pairs_per_group));
    }
  }
}

void Finder::finish_groups()
{
  struct Rank {
    /** The smaller share of the two sides, as a fraction. */
    int64_t parts = 1, of = 1;
    bool both_single = false;
    int group = 0;
  };
  Vector<Rank> ranks;
  for (int g = 0; g < int(out_.groups.size()); g++) {
    PartOverlaps::Group &group = out_.groups[g];
    Rank rank;
    rank.group = g;
    rank.both_single = true;
    const bool one_table = group.side[0].table == group.side[1].table;
    for (int s = 0; s < 2; s++) {
      group.side[s].parts = int(members_[g]->in[one_table ? 0 : s].size());
      group.side[s].inside = int(members_[g]->inside[s].size());
      const int64_t parts = group.side[s].parts, of = out_.tables[group.side[s].table].parts;
      rank.both_single = rank.both_single && of == 1;
      if (parts * rank.of < rank.parts * of) {
        rank.parts = parts;
        rank.of = of;
      }
    }
    ranks.append(rank);
  }
  std::sort(ranks.begin(), ranks.end(), [&](const Rank &a, const Rank &b) {
    if (a.both_single != b.both_single) {
      return b.both_single;
    }
    if (a.parts * b.of != b.parts * a.of) {
      return a.parts * b.of < b.parts * a.of;
    }
    const PartOverlaps::Group &p = out_.groups[a.group], &q = out_.groups[b.group];
    for (int s = 0; s < 2; s++) {
      if (p.side[s].table != q.side[s].table) {
        return p.side[s].table < q.side[s].table;
      }
    }
    for (int s = 0; s < 2; s++) {
      const auto &x = crossed_[a.group].of[s], &y = crossed_[b.group].of[s];
      if (!std::ranges::equal(x, y)) {
        return std::ranges::lexicographical_compare(x, y);
      }
    }
    return false;
  });
  Vector<PartOverlaps::Group> sorted;
  for (const Rank &rank : ranks) {
    sorted.append(std::move(out_.groups[rank.group]));
  }
  out_.groups = std::move(sorted);
  std::sort(out_.same_place.begin(), out_.same_place.end(), [](const auto &a, const auto &b) {
    return a.object[0] != b.object[0] ? a.object[0] < b.object[0] : a.object[1] < b.object[1];
  });
  out_.tolerance = std::max(out_.tolerance, options_.tolerance);
}

} // namespace

PartOverlaps find_part_overlaps(std::span<const OverlapPart> parts, const PartOverlapOptions &options)
{
  return Finder(parts, options).run();
}

} // namespace ubertopo::shape
