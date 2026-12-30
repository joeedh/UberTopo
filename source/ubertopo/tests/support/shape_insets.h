#pragma once

/* For the tests of profile.inset: a graph with one or two moves, outlines, and the hash that every compiler has to
 * give. */

#include "outline_cells.h"
#include "proc_data.h"
#include "shape_bench.h"

namespace ubertopo::test {

/** profile.make, profile.inset, and a second profile.inset. The outputs: the outline, then moved once, then twice. */
struct InsetBench : ShapeBench {
  bool twice;

  explicit InsetBench(bool twice_ = false) : twice(twice_)
  {
    DefMaker d(*table, "d1");
    const std::string made = d.add("profile.make", {}), once = d.add("profile.inset", {{"profile", made}});
    d.out("profile", made);
    d.out("profile", once);
    if (twice) {
      d.out("profile", d.add("profile.inset", {{"profile", once}}));
    }
    use_defs(*this, {&d});
  }
  void give(const std::vector<CornerEntry> &corners, double distance, double second = 0)
  {
    set("d1", 1, corner_list(corners));
    set("d1", 2, number(distance), ValueSlot::Kind::Input, 1);
    if (twice) {
      set("d1", 3, number(second), ValueSlot::Kind::Input, 1);
    }
  }
  /** The corners after the last move. */
  std::string of(const std::vector<CornerEntry> &corners, double distance, double second = 0)
  {
    give(corners, distance, second);
    run_ok();
    return corners_text(profile(int(r.outputs.size()) - 1));
  }
  bool refuses(const std::vector<CornerEntry> &corners, double distance, const char *part)
  {
    give(corners, distance);
    return fails(ErrorCode::OpFailed, part);
  }
};

/** Corners a, b, c ... for the outer ring, and p, q, r ... for a hole. */
inline std::vector<CornerEntry> lettered(const std::vector<std::pair<double, double>> &outer,
                                         const std::vector<std::pair<double, double>> &hole = {})
{
  std::vector<CornerEntry> out;
  for (const auto &p : outer) {
    out.push_back({std::string(1, char('a' + out.size())), p.first, p.second});
  }
  for (const auto &p : hole) {
    out.push_back({std::string(1, char('p' + out.size() - outer.size())), p.first, p.second, 1});
  }
  return out;
}

/** Turned by a Pythagorean triple, which needs no sine, and shifted. */
inline std::vector<CornerEntry> turned_exactly(std::vector<CornerEntry> corners, double m, double n, double x, double y)
{
  const double size = m * m + n * n, c = (m * m - n * n) / size, s = 2 * m * n / size;
  for (CornerEntry &p : corners) {
    const double px = p.x, py = p.y;
    p.x = c * px - s * py + x;
    p.y = s * px + c * py + y;
  }
  return corners;
}

inline double profile_area(const Profile &p)
{
  double twice = 0;
  for (int i = 0; i < p.size(); i++) {
    const int j = p.next(i);
    twice += (p.x(i) - p.x(0)) * (p.y(j) - p.y(0)) - (p.y(i) - p.y(0)) * (p.x(j) - p.x(0));
  }
  return twice / 2;
}

/** A random outline with right angles and up to three holes, whose corners have whole numbers of @p step. It has the
 * keys 0, 1, 2 ... */
inline std::vector<CornerEntry> random_blocks(Random &rng, int size, double step)
{
  for (;;) {
    std::vector<std::vector<int>> in(size + 2, std::vector<int>(size + 2, 0));
    in[1 + size / 2][1 + size / 2] = 1;
    const auto beside = [&](int x, int y) { return in[x - 1][y] + in[x + 1][y] + in[x][y - 1] + in[x][y + 1]; };
    for (int left = size * size / 3 + rng.below(size * size / 3); left > 1;) {
      const int x = 1 + rng.below(size), y = 1 + rng.below(size);
      if (!in[x][y] && beside(x, y)) {
        in[x][y] = 1;
        left--;
      }
    }
    bool good = true;
    for (int x = 0; x <= size; x++) {
      for (int y = 0; y <= size; y++) {
        good = good && !(in[x][y] == in[x + 1][y + 1] && in[x + 1][y] == in[x][y + 1] && in[x][y] != in[x + 1][y]);
      }
    }
    if (!good) {
      continue; /* two blocks touch only at a corner */
    }
    std::vector<double> xs = {0}, ys = {0};
    for (int i = 0; i <= size; i++) {
      xs.push_back(xs.back() + (1 + rng.below(12)) * step);
      ys.push_back(ys.back() + (1 + rng.below(12)) * step);
    }
    /* the inside is on the left of each step */
    std::map<std::pair<int, int>, std::pair<int, int>> next;
    for (int x = 1; x <= size; x++) {
      for (int y = 1; y <= size; y++) {
        if (in[x][y]) {
          const std::pair<int, int> at[5] = {{x, y}, {x + 1, y}, {x + 1, y + 1}, {x, y + 1}, {x, y}};
          const bool open[4] = {!in[x][y - 1], !in[x + 1][y], !in[x][y + 1], !in[x - 1][y]};
          for (int i = 0; i < 4; i++) {
            if (open[i]) {
              next[at[i]] = at[i + 1];
            }
          }
        }
      }
    }
    /* the first ring has the leftmost corner, so it is the outer one */
    std::vector<CornerEntry> out;
    for (int ring = 0; !next.empty(); ring++) {
      std::vector<std::pair<int, int>> path = {next.begin()->first};
      for (auto at = next.begin(); at != next.end(); at = next.find(path.back())) {
        path.push_back(at->second);
        next.erase(at);
      }
      path.pop_back();
      const int count = int(path.size());
      for (int i = 0; i < count; i++) {
        const auto &a = path[(i + count - 1) % count], &b = path[i], &c = path[(i + 1) % count];
        if ((a.first == b.first) != (b.first == c.first)) {
          out.push_back({std::to_string(out.size()), xs[b.first], ys[b.second], ring});
        }
      }
    }
    return out;
  }
}

inline OutlineCells cells_of(const std::vector<CornerEntry> &corners)
{
  std::vector<OutlineCells::Ring> rings;
  for (const CornerEntry &c : corners) {
    rings.resize(std::max(rings.size(), size_t(c.ring) + 1));
    rings[size_t(c.ring)].push_back({c.x, c.y});
  }
  return OutlineCells(rings);
}

/** The results of 400 moves, ids and errors included, as one hash. */
inline std::string inset_hash()
{
  Hasher128 h(ident::tag::TestOnly);
  InsetBench b;
  Random rng(41);
  for (int round = 0; round < 400; round++) {
    std::vector<CornerEntry> corners = random_blocks(rng, 3 + rng.below(3), 0.25);
    if (round % 2) {
      for (CornerEntry &c : corners) {
        c.x += rng.below(100) * 0.001;
        c.y += rng.below(100) * 0.001;
      }
    }
    const double m = 2 + rng.below(50), n = 1 + rng.below(int(m) - 1);
    b.give(turned_exactly(corners, m, n, m, -n), (rng.below(300) - 150) * 0.01);
    if (b.attempt()) {
      h.h128(b.r.outputs[1].hash());
    }
    else {
      h.str(b.r.error.describe().c_str());
    }
  }
  string text;
  append_hash(text, h.finish());
  return text.c_str();
}

} // namespace ubertopo::test
