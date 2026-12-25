/* shape/: curve.stations on random paths, and in many directions, against numbers that the tests work out on their own
 * (docs/plans/2026-12-24-barriers-and-power-lines/ops.md, "Paths"). */

#include "support/shape_paths.h"

#include <cmath>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kPi = 3.141592653589793;

PathPoints in_degrees(const PathPoints &points, int degrees, double x, double y)
{
  return turned_path(points, std::cos(degrees * kPi / 180), std::sin(degrees * kPi / 180), x, y);
}

/* ---- Rounding doesn't decide the number of stations ---- */

/* Lengths that are whole multiples of the spacing, in 360 directions and at four places. Without the tolerance the last
 * station was missing in some of them. */
void test_directions()
{
  const double r = std::sqrt(0.5);
  const struct {
    const char *name;
    PathPoints points;
    double spacing;
    bool closed;
    int exact, even;
  } cases[] = {
      {"320 m", {{"a", 0, 0}, {"b", 320, 0}}, 80, false, 5, 5},
      {"30 m", {{"a", 0, 0}, {"b", 30, 0, 7}}, 0.1, false, 301, 301},
      {"two runs", {{"a", 0, 0}, {"b", 160, 0}, {"c", 160, 160}}, 80, false, 5, 5},
      {"a corner that is no multiple", {{"a", 0, 0}, {"b", 100, 0}, {"c", 100, 220}}, 80, false, 5, 6},
      {"runs of a third",
       {{"a", 0, 0}, {"b", 10. / 3, 0}, {"c", 10. / 3, 10. / 3}, {"d", 0, 10. / 3}},
       5. / 3,
       false,
       7,
       7},
      {"a square", {{"a", 0, 0}, {"b", 50, 0}, {"c", 50, 50}, {"d", 0, 50}}, 12.5, true, 16, 16},
      {"a square, wide", {{"a", 0, 0}, {"b", 50, 0}, {"c", 50, 50}, {"d", 0, 50}}, 40, true, 5, 8},
      {"an octagon",
       {{"a", 1, 0},
        {"b", 1 + r, 1 - r},
        {"c", 2, 1},
        {"d", 1 + r, 1 + r},
        {"e", 1, 2},
        {"f", 1 - r, 1 + r},
        {"g", 0, 1},
        {"h", 1 - r, 1 - r}},
       std::sqrt(2 - std::sqrt(2.0)),
       true,
       8,
       8},
  };
  /* in spacings, so all are the same stations with other numbers */
  constexpr double kAnchors[] = {0, 1, 3, -1, -2, 1000, -1000, 100000, -100000};
  PathBench b;
  int runs = 0;
  for (const auto &c : cases) {
    for (int degrees = 0; degrees < 360; degrees++) {
      const double x = degrees % 4 * 1234.567, y = degrees % 4 * -7654.321;
      Asked a{in_degrees(c.points, degrees, x, y), c.spacing, false, c.closed};
      for (size_t i = 0; i < (degrees % 10 ? 3 : std::size(kAnchors)); i++) {
        a.anchor = kAnchors[i] * c.spacing;
        const Collection &stations = b.of(a);
        runs++;
        const bool good = stations.size() == c.exact && stations.find("number")->whole(0) == -int64_t(kAnchors[i]) &&
                          stations.find("corner")->text(0) == "a";
        if (!good) {
          fprintf(stderr, "  %s, %d degrees, anchor %g: %d stations\n", c.name, degrees, a.anchor, stations.size());
        }
        UT_CHECK(good);
      }
      a.anchor = 0;
      a.even = true;
      const int size = b.of(a).size();
      runs++;
      if (size != c.even) {
        fprintf(stderr, "  %s, %d degrees, even: %d stations\n", c.name, degrees, size);
      }
      UT_CHECK(size == c.even);
    }
  }
  printf("  %d paths in 360 directions with the right number of stations\n", runs);
}

/* ---- Random paths ---- */

double wrap(double angle)
{
  return std::remainder(angle, 2 * kPi);
}

/* A path as the test walks along it. */
struct Walk {
  std::vector<double> starts = {0};
  std::vector<double> headings;
  const PathPoints &points;
  bool closed;

  Walk(const PathPoints &p, bool is_closed) : points(p), closed(is_closed)
  {
    for (int i = 0; i < runs(); i++) {
      const PathPoint &a = p[i], &b = to(i);
      starts.push_back(starts.back() + std::hypot(b.x - a.x, b.y - a.y));
      headings.push_back(std::atan2(b.y - a.y, b.x - a.x));
    }
  }
  int runs() const
  {
    return int(points.size()) - (closed ? 0 : 1);
  }
  const PathPoint &to(int run) const
  {
    return points[(run + 1) % points.size()];
  }
  double length() const
  {
    return starts.back();
  }
  /* The place at a distance, and the heading there. */
  void at(double distance, double place[3], double &heading) const
  {
    int run = 0;
    while (run + 1 < runs() && starts[run + 1] < distance) {
      run++;
    }
    const double part = (distance - starts[run]) / (starts[run + 1] - starts[run]);
    const PathPoint &a = points[run], &b = to(run);
    place[0] = a.x + part * (b.x - a.x);
    place[1] = a.y + part * (b.y - a.y);
    place[2] = a.z + part * (b.z - a.z);
    heading = headings[run];
  }
  /* The bisector at a corner, from the angle between the two runs. */
  double bisector(int corner) const
  {
    const int before = corner > 0 ? corner - 1 : closed ? runs() - 1 : 0;
    const int after = corner < runs() ? corner : closed ? 0 : runs() - 1;
    return headings[before] + wrap(headings[after] - headings[before]) / 2;
  }
  /* The corner with this key. The first one of a closed path is also its end. */
  int corner(std::string_view key, double distance) const
  {
    for (int i = 0; i < int(points.size()); i++) {
      if (points[i].key == key) {
        return i == 0 && closed && distance > length() / 2 ? runs() : i;
      }
    }
    return -1;
  }
};

/* What holds for every station, whatever the spread. */
bool check_station(const Walk &walk, const Collection &s, int row, double tolerance)
{
  const Frame f = station_frame(s, row);
  const double distance = s.find("distance")->number(row);
  const std::string_view key = s.find("corner")->text(row);
  double place[3], heading = 0;
  walk.at(distance, place, heading);
  bool on_corner = false;
  for (int corner = 0; corner <= walk.runs(); corner++) {
    on_corner = on_corner || std::fabs(distance - walk.starts[corner]) < tolerance;
  }
  if (!key.empty()) {
    const int corner = walk.corner(key, distance);
    UT_CHECK(corner >= 0 && std::fabs(distance - walk.starts[corner]) < 1e-9);
    heading = walk.bisector(corner);
  }
  const FrameMatrix m = matrix_of(f);
  const bool last = row + 1 == s.size();
  const PersistentId next = (*s.find("next")->refs())[row];
  const PersistentId want = last && !(walk.closed && row > 0) ? ident::kNoId : (*s.ids())[last ? 0 : row + 1];
  return on_corner == !key.empty() && has_one_form(f) && f.turn[1] == 0 && f.turn[2] == 0 &&
         std::fabs(f.at[0] - place[0]) < 1e-9 && std::fabs(f.at[1] - place[1]) < 1e-9 &&
         std::fabs(f.at[2] - place[2]) < 1e-7 && std::fabs(wrap(std::atan2(m.m[1][0], m.m[0][0]) - heading)) < 1e-6 &&
         next == want && s.find("is_last")->boolean(row) == last;
}

void test_random_paths()
{
  PathBench b;
  Random rng(41);
  int exact = 0, even = 0, none = 0, whole_numbers = 0;
  int64_t stations = 0;
  for (int round = 0; round < 6000; round++) {
    /* half of them on a grid, where corners and multiples of the spacing meet */
    const bool grid = round % 2 == 1;
    Asked a;
    a.closed = rng.below(2) == 1;
    a.even = rng.below(2) == 1;
    a.spacing = grid ? 1 + rng.below(6) : 0.3 + rng.below(100000) * 1e-4;
    a.anchor = a.even ? 0 : grid ? rng.below(41) - 20 : rng.below(100000) * 1e-3 - 50;
    const int points = 3 + rng.below(8);
    double x = rng.below(1000), y = rng.below(1000);
    for (int i = 0; i < points; i++) {
      a.points.push_back({std::string(1, char('a' + i)), x, y, rng.below(1000) * 0.01});
      const double step = grid ? 1 + rng.below(8) : 0.05 + rng.below(100000) * 1e-4;
      const double angle = grid ? rng.below(4) * kPi / 2 : rng.below(100000) * 1e-4;
      x += grid ? std::round(step * std::cos(angle)) : step * std::cos(angle);
      y += grid ? std::round(step * std::sin(angle)) : step * std::sin(angle);
    }
    const Walk walk(a.points, a.closed);
    b.give(a);
    if (!b.attempt()) {
      /* on the grid a path may turn back, or end where it starts */
      const std::string why = b.r.error.describe().c_str();
      const bool turns = why.find("180 degrees") != std::string::npos || why.find("0 m long") != std::string::npos;
      const bool empty = why.find("no station lies on the path") != std::string::npos;
      UT_CHECK((turns && grid) || (empty && !a.even));
      none++;
      continue;
    }
    const Collection &s = b.coll(1);
    const double tolerance = std::min(0.0005, a.spacing / 100);
    const Cells &distances = *s.find("distance"), &numbers = *s.find("number");
    bool good = true;
    std::set<PersistentId> ids;
    std::set<Hash128> draw_keys;
    for (int row = 0; row < s.size(); row++) {
      good = good && check_station(walk, s, row, tolerance);
      ids.insert((*s.ids())[row]);
      draw_keys.insert((*s.draw_keys())[row]);
    }
    good = good && int(ids.size()) == s.size() && int(draw_keys.size()) == s.size();
    if (a.even) {
      /* a station at each corner, and between two corners the fewest equal gaps that aren't too long */
      int row = 0;
      for (int run = 0; run < walk.runs(); run++) {
        const double length = walk.starts[run + 1] - walk.starts[run];
        int gaps = 1;
        while (length / gaps > a.spacing + tolerance / gaps) {
          gaps++;
        }
        good = good && row + gaps <= s.size() && s.find("corner")->text(row) == a.points[run].key;
        for (int i = 0; good && i < gaps; i++, row++) {
          good = numbers.whole(row) == row &&
                 std::fabs(distances.number(row) - walk.starts[run] - i * length / gaps) < 1e-9;
        }
      }
      good = good && s.size() == row + (a.closed ? 0 : 1);
      even++;
    }
    else {
      /* counted one by one */
      std::vector<int64_t> want;
      for (int64_t n = -1000; n <= 1000; n++) {
        const double at = a.anchor + double(n) * a.spacing;
        if (at >= -tolerance && at <= walk.length() + tolerance) {
          want.push_back(n);
        }
      }
      if (a.closed && want.size() > 1 && double(want.back() - want.front()) * a.spacing >= walk.length() - tolerance) {
        want.pop_back();
      }
      good = good && int(want.size()) == s.size();
      for (int row = 0; good && row < s.size(); row++) {
        good = numbers.whole(row) == want[row] &&
               std::fabs(distances.number(row) - a.anchor - double(want[row]) * a.spacing) <= tolerance + 1e-9;
      }
      whole_numbers += grid;
      exact++;
    }
    if (!good) {
      fprintf(stderr, "  round %d, spacing %g, anchor %g, %s, %s\n%s\n%s\n", round, a.spacing, a.anchor,
              a.even ? "even" : "exact", a.closed ? "closed" : "open", path_text(b.path(0)).c_str(),
              stations_text(s).c_str());
    }
    UT_CHECK(good);
    stations += s.size();
  }
  printf("  random paths: %d exact (%d on a grid), %d even, %d refused, %lld stations\n", exact, whole_numbers, even,
         none, (long long)stations);
  UT_CHECK(exact > 1500 && even > 1500 && none < 2000);
}

/* A change of one point changes only the stations of its two runs, and the bisectors at the other ends of those. */
void test_random_changes()
{
  PathBench b;
  Random rng(43);
  int kept = 0;
  for (int round = 0; round < 1000; round++) {
    Asked a;
    a.even = true;
    a.closed = rng.below(2) == 1;
    a.spacing = 0.5 + rng.below(100) * 0.05;
    const int points = 4 + rng.below(6);
    for (int i = 0; i < points; i++) {
      a.points.push_back({"p" + std::to_string(i), i * 10 + rng.below(1000) * 0.005, rng.below(1000) * 0.02, i * 0.3});
    }
    const int changed = rng.below(points);
    const auto stations = [&] {
      /* by draw key: the id, the frame, and the run that the station is in */
      struct Station {
        PersistentId id;
        Frame frame;
        int run;
        bool corner;
      };
      std::map<Hash128, Station> out;
      const Collection &s = b.of(a);
      int run = -1;
      for (int row = 0; row < s.size(); row++) {
        const bool corner = !s.find("corner")->text(row).empty();
        run += corner;
        out[(*s.draw_keys())[row]] = {(*s.ids())[row], station_frame(s, row), run, corner};
      }
      return out;
    };
    const auto before = stations();
    a.points[changed].x += 3 + rng.below(100) * 0.01;
    a.points[changed].z += 1;
    const auto after = stations();
    const auto touched = [&](int run) { return run == changed || (run + 1) % points == changed; };
    for (const auto &[draw_key, s] : before) {
      const auto at = after.find(draw_key);
      if (at != after.end()) {
        UT_CHECK(at->second.id == s.id && at->second.run == s.run);
      }
      /* the corner before the changed runs and the one behind them have another bisector */
      const bool bisector = s.corner && (touched(s.run) || touched((s.run + points - 1) % points));
      if (!touched(s.run)) {
        UT_CHECK(at != after.end());
        const Frame &f = at->second.frame, &g = s.frame;
        UT_CHECK(std::equal(f.at, f.at + 3, g.at) && (bisector || std::equal(f.turn, f.turn + 4, g.turn)));
        kept++;
      }
    }
  }
  printf("  %d stations of other runs kept their id, draw key and place\n", kept);
}

} // namespace

int main()
{
  test_directions();
  test_random_paths();
  test_random_changes();
  return ut_test_end();
}
