/* shape/: random sections and paths for sweep, against body.finish with the full check: every shape that sweep makes
 * has to be valid. For the others, the test says how many it refuses, and for a part of them, how many would have been
 * valid. test_shape_sweep.cc has the tests by hand.
 *
 *   test_shape_sweep_random                     1,000 cases
 *   test_shape_sweep_random --cases N [SEED]    N cases from another start
 *   test_shape_sweep_random --case SEED         one of them, in words */

#include "support/shape_random_sections.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- Cases ---- */

/* 2 to 12 corners, with turns up to 150 degrees and slopes up to @p steep. A closed one goes round a point, and an open
 * one turns to one side as long as it doesn't meet itself. */
PathPoints random_path(ShapeRandom &r, bool loop, double steep)
{
  PathPoints out;
  const int count = (loop ? 3 : 2) + r.below(loop ? 10 : 11);
  double x = r.in(-100, 100), y = r.in(-100, 100), z = r.in(-5, 5), heading = r.in(0, 6.283185307179586);
  if (r.chance(0.2)) {
    x = y = z = heading = 0;
  }
  const bool level = r.chance(0.2), square = r.chance(0.2);
  const double size = r.in(1, 30), widest = r.chance(0.5) ? 0.8 : 2.6179938;
  for (int i = 0; i < count; i++) {
    if (loop) {
      const double angle = heading + (i + r.in(0, 0.6)) * (6.283185307179586 / count), radius = size * r.in(0.4, 1);
      const double X = x + radius * std::cos(angle), Y = y + radius * std::sin(angle);
      z += level || i == 0 ? 0 : r.in(-steep, steep) * std::hypot(X - out.back().x, Y - out.back().y);
      out.push_back({"p" + std::to_string(i), X, Y, z});
      continue;
    }
    out.push_back({"p" + std::to_string(i), x, y, z});
    const double length = r.chance(0.1) ? r.in(0.05, 1) : r.in(1, 20);
    x += length * std::cos(heading);
    y += length * std::sin(heading);
    z += level ? 0 : r.in(-steep, steep) * length;
    heading += square ? (r.below(3) - 1) * 1.5707963267948966 : r.in(-widest, widest);
  }
  if (loop && r.chance(0.5)) {
    std::reverse(out.begin(), out.end());
  }
  return out;
}

struct Case {
  Swept swept;
  std::string kind;
  double steep = 0;
};
Case random_case(uint64_t seed)
{
  ShapeRandom r(seed);
  Case out;
  out.steep = r.chance(0.1) ? r.in(0.3, 20) : 0.3;
  out.swept.section = random_section(r, out.swept.closed, out.kind);
  if (r.chance(0.3)) {
    std::reverse(out.swept.section.begin(), out.swept.section.end());
  }
  out.swept.loop = r.chance(0.4);
  out.swept.path = random_path(r, out.swept.loop, out.steep);
  return out;
}

/* ---- What has to come out ---- */

struct Point {
  double x, y, z;
};
/* Six times the volume between a triangle and the point @p o. */
double six_volumes(const Point &o, const Point &a, const Point &b, const Point &c)
{
  const double u[3] = {a.x - o.x, a.y - o.y, a.z - o.z}, v[3] = {b.x - o.x, b.y - o.y, b.z - o.z},
               w[3] = {c.x - o.x, c.y - o.y, c.z - o.z};
  return u[0] * (v[1] * w[2] - v[2] * w[1]) + u[1] * (v[2] * w[0] - v[0] * w[2]) + u[2] * (v[0] * w[1] - v[1] * w[0]);
}

using Points = std::vector<Point>;

/* The faces of a section along a path, from places that aren't rounded. Each side of a run is two triangles, and the
 * edge between them starts at the beginning of the run, at the corner with the smaller x. Nothing is checked. */
std::vector<Points> plain_faces(const Swept &s)
{
  const int count = int(s.path.size()), runs = s.loop ? count : count - 1, corners = int(s.section.size());
  const auto direction = [&](int run) {
    const PathPoint &a = s.path[run % count], &b = s.path[(run + 1) % count];
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    return Point{(b.x - a.x) / length, (b.y - a.y) / length, 0};
  };
  /* The corner of the section at one end of a run. On the inner side of a turn, the run gets shorter by x times the
   * tangent of half the angle. */
  const auto place = [&](int run, int end, int corner) {
    const Point d = direction(run);
    const PathPoint &p = s.path[(run + end) % count];
    double shift = 0;
    if (s.loop || (end == 0 ? run > 0 : run + 1 < runs)) {
      const Point a = direction(end == 0 ? run + count - 1 : run), b = direction(end == 0 ? run : run + 1);
      shift = std::tan(std::atan2(a.x * b.y - a.y * b.x, a.x * b.x + a.y * b.y) / 2) * (end == 0 ? 1 : -1);
    }
    const double x = s.section[corner % corners].x;
    return Point{p.x + x * (shift * d.x - d.y), p.y + x * (shift * d.y + d.x), p.z + s.section[corner % corners].y};
  };
  std::vector<Points> out;
  for (int run = 0; run < runs; run++) {
    for (int i = 0; i < corners - (s.closed ? 0 : 1); i++) {
      const Point near[2] = {place(run, 0, i), place(run, 0, i + 1)}, far[2] = {place(run, 1, i), place(run, 1, i + 1)};
      const bool first = s.section[i].x < s.section[(i + 1) % corners].x;
      out.push_back({near[0], near[1], far[first ? 1 : 0]});
      out.push_back({near[first ? 0 : 1], far[1], far[0]});
    }
  }
  if (s.closed && !s.loop) {
    Points caps[2];
    for (int i = 0; i < corners; i++) {
      caps[0].push_back(place(0, 0, corners - 1 - i));
      caps[1].push_back(place(runs - 1, 1, i));
    }
    out.push_back(caps[0]);
    out.push_back(caps[1]);
  }
  return out;
}

double expected_volume(const Swept &s)
{
  const Point o{s.path[0].x, s.path[0].y, s.path[0].z};
  double sum = 0;
  for (const Points &face : plain_faces(s)) {
    for (size_t i = 1; i + 1 < face.size(); i++) {
      sum += six_volumes(o, face[0], face[i], face[i + 1]);
    }
  }
  return std::fabs(sum) / 6;
}

/* Whether the full check takes the faces of plain_faces(). */
struct PlainBench : PartBench {
  PlainBench() : PartBench([](DefMaker &d) { return d.add("test.change", {{"shape", d.add("shape.empty", {})}}); })
  {
  }
  bool is_valid(const Swept &s)
  {
    double twice = 0;
    for (size_t i = 0; i < s.section.size(); i++) {
      const SectionPoint &a = s.section[i], &b = s.section[(i + 1) % s.section.size()];
      twice += a.x * b.y - b.x * a.y;
    }
    change_with(2, [&](shape::ShapeMaker &maker, const Shape &) {
      const PersistentId space = s.closed ? test_id("space") : PersistentId();
      if (s.closed) {
        maker.add_space(space, ident::derive(ident::tag::TestOnly, "space"), {"solid"});
      }
      int count = 0;
      for (const Points &face : plain_faces(s)) {
        Vector<int> loop;
        for (const Point &p : face) {
          const shape::StepPoint q = at(p.x, p.y, p.z);
          loop.append(maker.point(test_id("point", q.x, q.y, q.z), q));
        }
        if (s.closed && twice < 0) {
          std::reverse(loop.begin(), loop.end());
        }
        shape::FaceValues v;
        v.name = "face";
        v.side[1] = space;
        maker.add_face(test_id("face", count), ident::derive(ident::tag::TestOnly, "face", count), std::move(v),
                       shape::one_loop(std::move(loop)));
        count++;
      }
    });
    return attempt();
  }
};

struct Counts {
  int made = 0, split = 0, split_faces = 0, steep = 0;
  std::map<std::string, std::array<int, 2>> refused; /* by reason: how many, and those the full check would take */
};

const char *reason_of(const std::string &message)
{
  for (const char *part : {"the path turns by", "is too short for the turns", "seen from above", "bend the sides",
                           "the slope is so large"})
  {
    if (message.find(part) != std::string::npos) {
      return part;
    }
  }
  return "another reason";
}

struct Tester {
  SweepBench b;
  PlainBench plain;
  Counts counts;

  /* False if something is wrong with it. */
  bool check(const Case &c, bool tell)
  {
    b.give(c.swept);
    if (!b.attempt()) {
      const std::string message = b.r.error.describe().c_str();
      if (tell) {
        printf("  %s\n", message.c_str());
      }
      const char *reason = reason_of(message);
      const bool strict = plain.is_valid(c.swept);
      counts.refused[reason][0]++;
      counts.refused[reason][1] += strict;
      if (tell && strict) {
        printf("  but the full check takes it\n");
      }
      return message.find("sweep: ") != std::string::npos && reason != std::string("another reason");
    }
    const Shape &s = b.shape(0);
    const int runs = int(c.swept.path.size()) - (c.swept.loop ? 0 : 1);
    const int sides = int(c.swept.section.size()) - (c.swept.closed ? 0 : 1);
    const int caps = c.swept.closed && !c.swept.loop ? 2 : 0;
    const int split = s.faces().size() - caps - runs * sides;
    counts.made++;
    counts.split += split > 0;
    counts.split_faces += split;
    counts.steep += c.steep > 0.3;
    bool good = split >= 0 && split <= runs * sides && all_differ(s) && s.spaces().size() == (c.swept.closed ? 1 : 0) &&
                s.point_ids()->all().size() == c.swept.path.size() * c.swept.section.size();
    if (c.swept.closed) {
      /* a point moves by less than a step, over all of the surface */
      double surface = 0;
      for (int face = 0; face < s.faces().size(); face++) {
        const std::array<double, 3> a = face_area(s, face);
        surface += std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
      }
      const double volume = volume_of(s), want = expected_volume(c.swept);
      good = good && std::fabs(volume - want) <= surface * shape::kStep;
      if (tell) {
        printf("  volume %.9g, expected %.9g\n", volume, want);
      }
    }
    if (tell) {
      printf("  %s, %lld bent\n", size_text(s).c_str(), (long long)b.whole_number(2));
    }
    return good;
  }
};

void print_case(const Case &c)
{
  printf("  %s%s:", c.kind.c_str(), c.swept.closed ? "" : ", open");
  for (const SectionPoint &p : c.swept.section) {
    printf(" (%.17g, %.17g)", p.x, p.y);
  }
  printf("\n  %s path:", c.swept.loop ? "closed" : "open");
  for (const PathPoint &p : c.swept.path) {
    printf(" (%.17g, %.17g, %.17g)", p.x, p.y, p.z);
  }
  printf("\n");
}

void test_cases(int count, uint64_t from)
{
  Tester t;
  int wrong = 0;
  for (int i = 0; i < count; i++) {
    const uint64_t seed = from + uint64_t(i);
    const Case c = random_case(seed);
    if (!t.check(c, false)) {
      wrong++;
      if (wrong <= 5) {
        fprintf(stderr, "  --case %llu\n  %s\n", (unsigned long long)seed, t.b.r.error.describe().c_str());
      }
    }
  }
  UT_CHECK(wrong == 0);
  printf("  %d cases: %d made (%d of them steep), %d with split sides (%d); %d wrong\n", count, t.counts.made,
         t.counts.steep, t.counts.split, t.counts.split_faces, wrong);
  for (const auto &[reason, number] : t.counts.refused) {
    printf("    refused, %s: %d, of which the full check takes %d\n", reason.c_str(), number[0], number[1]);
  }
  UT_CHECK(t.counts.made > count / 3 && t.counts.split > count / 10);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--case")) {
    const Case c = random_case(strtoull(argv[2], nullptr, 10));
    print_case(c);
    Tester t;
    UT_CHECK(t.check(c, true));
    return ut_test_end();
  }
  const bool more = argc >= 3 && !strcmp(argv[1], "--cases");
  test_cases(more ? atoi(argv[2]) : 1000, more && argc > 3 ? strtoull(argv[3], nullptr, 10) : 1);
  return ut_test_end();
}
