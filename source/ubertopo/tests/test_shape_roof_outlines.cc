/* shape/: roof.pitched on outlines other than a rectangle along the axes: wings, courtyards, slanted sides and round
 * ones (docs/plans/2026-12-30-other-outlines.md). Rectangles are in test_shape_roof.cc.
 *
 *   test_shape_roof_outlines                   all tests, with a small number of random outlines
 *   test_shape_roof_outlines --cases N [SEED]  N random outlines, with counts
 *   test_shape_roof_outlines --hashes          a hash of roofs, which has to be the same with every compiler
 *
 * Every roof goes through the full check of body.finish. It finds every face that crosses or touches another one. */

#include "support/shape_bands.h"
#include "support/shape_insets.h"
#include "support/shape_roofs.h"
#include "support/shape_saved.h"

#include "ubertopo/shape/skeleton/skeleton.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep;

namespace {

/* ---- Outlines ---- */

/* With this pitch, a slope is 1.25 times as large as the ground below it. */
constexpr double kPitch = 0.75;

using Corners = std::vector<CornerEntry>;

/* Wings that are 4 m wide, so their ridges are 1.5 m above the eaves. */
const Corners kL = lettered({{0, 0}, {10, 0}, {10, 4}, {4, 4}, {4, 10}, {0, 10}});
const Corners kT = lettered({{0, 0}, {4, 0}, {4, 6}, {10, 6}, {10, 10}, {-6, 10}, {-6, 6}, {0, 6}});
const Corners kU = lettered({{0, 0}, {14, 0}, {14, 9}, {10, 9}, {10, 4}, {4, 4}, {4, 9}, {0, 9}});
const Corners kYard = lettered({{0, 0}, {14, 0}, {14, 14}, {0, 14}}, {{4, 4}, {4, 10}, {10, 10}, {10, 4}});
const Corners kCut = lettered({{0, 0}, {9, 0}, {10, 1}, {10, 6}, {0, 6}});
const Corners kTaper = lettered({{0, 0}, {10, 1}, {10, 5}, {0, 6}});

Outline outline_from(const Corners &corners)
{
  Outline out;
  for (const CornerEntry &c : corners) {
    out.push_back({c.key, c.x, c.y, c.ring});
  }
  return out;
}
Corners slanted(const Corners &corners)
{
  return turned_exactly(corners, 9, 2, 3, -7);
}
RoofPlan plan_of(const Corners &corners, Roof kind, double pitch = kPitch, int storeys = 1)
{
  return {{outline_from(corners), equal_storeys(storeys, 3)}, kind, pitch};
}
Corners circle(int count, double radius)
{
  Corners out;
  for (int i = 0; i < count; i++) {
    const double angle = 6.283185307179586 * i / count;
    out.push_back({std::to_string(i), radius * std::cos(angle), radius * std::sin(angle)});
  }
  return out;
}

double area_inside(const Corners &corners)
{
  double twice = 0;
  for (size_t from = 0; from < corners.size();) {
    size_t to = from;
    while (to < corners.size() && corners[to].ring == corners[from].ring) {
      to++;
    }
    for (size_t i = from; i < to; i++) {
      const CornerEntry &a = corners[i], &b = corners[i + 1 < to ? i + 1 : from];
      twice += a.x * b.y - a.y * b.x;
    }
    from = to;
  }
  return twice / 2;
}

/* ---- Reading a roof ---- */

/* The corners whose sides have a gable, in the order of the outline. */
std::string gables_of(const Shape &s)
{
  std::string out;
  for (int face = 0; face < s.faces().size(); face++) {
    out += s.face_class(face) == "gable" ? std::string(s.corner(face)) : "";
  }
  return out;
}
double attic_of(const Shape &s)
{
  return space_volume(s, find_space(s, "attic"));
}
/* What the slopes cover, seen from above. */
double area_below(const Shape &s)
{
  double out = 0;
  for (int face = 0; face < s.faces().size(); face++) {
    out += s.face_class(face) == "roof" ? face_area(s, face)[2] : 0;
  }
  return out;
}
bool has_unique_ids(const Shape &s)
{
  std::set<PersistentId> all;
  size_t count = 0;
  for (const IdArray *ids : {s.point_ids().get(), s.faces().ids().get(), s.spaces().ids().get()}) {
    all.insert(ids->all().begin(), ids->all().end());
    count += size_t(ids->size());
  }
  return all.size() == count;
}

/* The volume below a hip roof from the skeleton of the outline as it was given, without a grid. -1 if there is none. */
double hip_volume(const Corners &corners, double pitch)
{
  shape::Outline outline;
  for (size_t i = 0; i < corners.size(); i++) {
    if (i == 0 || corners[i].ring != corners[i - 1].ring) {
      outline.starts.append(int(i));
    }
    outline.points.append(shape::OutlinePoint(corners[i].x - corners[0].x, corners[i].y - corners[0].y, 0));
  }
  outline.starts.append(int(corners.size()));
  shape::Skeleton s;
  const char *why = nullptr;
  bool good = false;
  for (const double tolerance : shape::kSkeletonTolerances) {
    good = good || shape::make_skeleton(outline, {tolerance}, s, why);
  }
  double sum = 0;
  for (int side = 0; good && side < s.sides(); side++) {
    const auto face = s.face(side);
    const shape::SkeletonNode &a = s.nodes[face[0]];
    for (size_t i = 1; i + 1 < face.size(); i++) {
      const shape::SkeletonNode &b = s.nodes[face[i]], &c = s.nodes[face[i + 1]];
      sum += cross(b.at - a.at, c.at - a.at) / 2 * (a.distance + b.distance + c.distance) / 3;
    }
  }
  return good ? sum * pitch : -1;
}

/* ---- Known outlines ---- */

/* The volumes follow from the ridges: a wing with a gable has a triangle of 3 square metres as its section. A hip at
 * its end takes away 2 cubic metres. */
void test_known()
{
  struct Case {
    const char *name;
    Corners corners;
    const char *gables;
    /* below the roof with gables, and with hips */
    double gable_attic, hip_attic;
  };
  const Case cases[] = {
      {"L", kL, "be", 48, 44},
      {"T", kT, "adf", 68, 62},
      {"U", kU, "cg", 72, 68},
      {"courtyard", kYard, "", 120, 120},
      {"a corner in a side", lettered({{0, 0}, {5, 0}, {10, 0}, {10, 6}, {0, 6}}), "ce", 67.5, 54},
      /* a third of the area, times the radius of the circle inside it */
      {"triangle", lettered({{0, 0}, {8, 0}, {0, 6}}), "", 12, 12},
  };
  for (const Case &c : cases) {
    for (const bool turn : {false, true}) {
      const Corners corners = turn ? slanted(c.corners) : c.corners;
      const RoofBuilt gable(plan_of(corners, kGable)), hip(plan_of(corners, kHip));
      const int before = failures(), sides = int(corners.size()), ends = int(std::strlen(c.gables));
      UT_CHECK(is_text(gables_of(gable.made()), c.gables) && is_text(gables_of(hip.made()), ""));
      UT_CHECK(int(gable.made().faces().size()) == 2 + 2 * sides);
      UT_CHECK(near(attic_of(gable.made()), c.gable_attic, 0.01) && near(attic_of(hip.made()), c.hip_attic, 0.01));
      for (const RoofBuilt *b : {&gable, &hip}) {
        UT_CHECK(near(area_of(b->made(), "roof"), 1.25 * area_inside(c.corners), 0.01));
        UT_CHECK(near(volume_of(b->made()) - attic_of(b->made()), volume_of(b->block()), 1e-6));
        UT_CHECK(b->regions() == 3 && has_unique_ids(b->made()));
        UT_CHECK(find_space(b->made(), "attic") == 1 && b->made().spaces().size() == 2);
        UT_CHECK(turn || c.corners.size() == 3 || b->bent() == 0);
        UT_CHECK(bent_by(b->made()) < 5);
      }
      if (failures() != before) {
        fprintf(stderr, "  %s%s, %d gables wanted\n", c.name, turn ? ", slanted" : "", ends);
      }
    }
  }
  /* the first two points of a face are the ends of its side */
  const RoofBuilt b(plan_of(kL, kGable));
  const Shape &s = b.made();
  for (int face = 0; face < s.faces().size(); face++) {
    if (s.face_class(face) == "roof" && s.corner(face) == "a") {
      UT_CHECK(is_text(points_text(s, face, 0), "0,0,3 10,0,3 10,2,4.5 2,2,4.5"));
    }
    if (s.face_class(face) == "gable" && s.corner(face) == "b") {
      UT_CHECK(is_text(points_text(s, face, 0), "10,0,3 10,4,3 10,2,4.5"));
      UT_CHECK(face_area(s, face)[2] == 0);
    }
  }
}

/* Which walls become gables (PD-055). */
void test_gables()
{
  const auto has = [](const Corners &corners, const char *want) {
    return is_text(gables_of(RoofBuilt(plan_of(corners, kGable)).made()), want) &&
           is_text(gables_of(RoofBuilt(plan_of(slanted(corners), kGable)).made()), want);
  };
  /* the end beside a cut-off corner stays a slope */
  UT_CHECK(has(kCut, "e"));
  /* 11 degrees between the neighbours, and 28 */
  UT_CHECK(has(kTaper, "bd"));
  UT_CHECK(has(lettered({{0, 0}, {10, 2.5}, {10, 3.5}, {0, 6}}), ""));
  /* a wing 6 m wide that is half as long, and one that is shorter */
  const auto wing = [](double length) {
    return lettered({{0, 0}, {6, 0}, {6, length}, {12, length}, {12, 20}, {-6, 20}, {-6, length}, {0, length}});
  };
  UT_CHECK(has(wing(3), "a") && has(wing(2.9), ""));
  /* round outlines have none */
  UT_CHECK(is_text(gables_of(RoofBuilt(plan_of(circle(24, 5), kGable)).made()), ""));
  /* a slanted square becomes a pyramid, as no side of it is an end */
  const Corners square = slanted(lettered({{0, 0}, {6, 0}, {6, 6}, {0, 6}}));
  UT_CHECK(is_text(gables_of(RoofBuilt(plan_of(square, kGable)).made()), ""));
}

void test_round()
{
  for (const int sides : {5, 12, 32, 48}) {
    const RoofBuilt b(plan_of(circle(sides, 5), kHip));
    /* a cone, or nearly */
    const double area = sides * 12.5 * std::sin(6.283185307179586 / sides);
    const double inner = 5 * std::cos(3.141592653589793 / sides);
    UT_CHECK(near(attic_of(b.made()), area * inner * kPitch / 3, 0.05));
    UT_CHECK(b.made().faces().size() == 2 + 2 * sides && bent_by(b.made()) < 42);
  }
}

/* ---- Ids ---- */

void test_ids()
{
  const Corners wide = lettered({{0, 0}, {12, 0}, {12, 4}, {6, 4}, {6, 11}, {0, 11}});
  const Corners other = lettered({{0, 0}, {13, 0}, {13, 4.5}, {6.4, 4.5}, {6.4, 12}, {0, 12}});
  for (const Roof kind : {kGable, kHip}) {
    const RoofBuilt a(plan_of(wide, kind)), again(plan_of(wide, kind));
    UT_CHECK(a.r.outputs[0].hash() == again.r.outputs[0].hash() && a.r.outputs[1].hash() == again.r.outputs[1].hash());
    /* two floors, and a wall and a face of the roof for each side; the skeleton has four points inside */
    constexpr const char *kAll = "14 faces, 16 points";
    UT_CHECK(is_text(kept_text(a.block(), a.made()), "8 faces, 12 points"));
    Corners rotated = wide;
    std::rotate(rotated.begin(), rotated.begin() + 2, rotated.end());
    for (const RoofPlan &plan : {plan_of(rotated, kind), plan_of(other, kind), plan_of(slanted(wide), kind),
                                 plan_of(wide, kind, 1.4), plan_of(wide, kind, kPitch, 3)})
    {
      UT_CHECK(is_text(kept_text(a.made(), RoofBuilt(plan).made()), kAll));
    }
  }
  /* with the other kind, only the faces at the two ends are other ones */
  UT_CHECK(is_text(kept_text(RoofBuilt(plan_of(wide, kGable)).made(), RoofBuilt(plan_of(wide, kHip)).made()),
                   "12 faces, 16 points"));
}

/* ---- With openings ---- */

/* Windows up to 2 cm below the eaves of a house with two wings, cut before the roof and after it. */
void test_openings()
{
  const std::vector<CutStep> windows = {{{{{"wall a 1", 5, 0.02, 9, 2.96, ""},
                                           {"wall c 0", 3, 1, 1.5, 1.2, ""},
                                           {"wall d 1", 3, 0.02, 1.5, 2.96, "door"},
                                           {"wall f 1", 5, 1, 1.5, 1.98, ""}}},
                                         0.25}};
  for (const Corners &corners : {kL, slanted(kL)}) {
    for (const Roof kind : {kGable, kHip}) {
      RoofPlan plan = plan_of(corners, kind, kPitch, 2);
      plan.before = windows;
      const RoofBuilt first(plan);
      std::swap(plan.before, plan.after);
      const RoofBuilt last(plan);
      for (const RoofBuilt *b : {&first, &last}) {
        const char *const faces = kind == kGable ? "1 door 3 floor 2 gable 3 pane 16 reveal 4 roof 12 wall"
                                                 : "1 door 3 floor 3 pane 16 reveal 6 roof 12 wall";
        UT_CHECK(is_text(counts_text(b->made().faces(), "class"), faces) && b->regions() == 4);
      }
      UT_CHECK(near(volume_of(first.made()), volume_of(last.made()), 1e-9));
    }
  }
}

/* ---- What it refuses ---- */

void test_refusals()
{
  const auto refuses = [](const RoofPlan &plan, const char *part) {
    return RoofBench(plan).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses(plan_of(circle(257, 30), kHip),
                   "roof.pitched: the face \"roof\" of storey 0 (row 258) has 257 corners, and only 256 are allowed; "
                   "without this op the roof stays flat"));
  UT_CHECK(refuses(plan_of(circle(96, 10), kHip),
                   "roof.pitched: no roof without faults was found for the face \"roof\" of storey 0 (row 97); give "
                   "round parts of the outline fewer sides, or use another pitch. Without this op the roof stays "
                   "flat"));
  UT_CHECK(refuses(plan_of(kL, kHip, 0), "roof.pitched: the pitch 0 isn't above 0"));
  UT_CHECK(refuses(plan_of(kL, kHip, 0.001), "the pitch 0.001 puts the ridge less than 0.01 m above the eaves"));
  UT_CHECK(refuses(plan_of(kL, kGable, 1e-300), "less than 0.01 m above the eaves"));
  UT_CHECK(refuses(plan_of(kL, kGable, 5000), "the pitch 5000 puts the ridge more than 8192 m above 0"));
  UT_CHECK(refuses(plan_of(kL, kHip, 1e308), "more than 8192 m above 0"));
  /* The hip roof is 2.71 m high. The tip of the gable at the wide end is 2.99 m above the eaves. */
  RoofPlan high = plan_of(kTaper, kHip, 1);
  high.building.base = 8186.1;
  UT_CHECK(RoofBuilt(high).made().faces().size() == 10);
  high.kind = kGable;
  UT_CHECK(refuses(high, "more than 8192 m above 0"));
}

/* ---- Random outlines ---- */

struct Counts {
  int gables = 0, bent = 0, faces = 0, courtyards = 0;
  double most_bent = 0, most_off = 0;
};

/* Four walls around a courtyard, from 25 cm to 4 m apart. */
Corners random_yard(Random &rng)
{
  double x[3], y[3];
  for (int i = 0; i < 3; i++) {
    x[i] = (i > 0 ? x[i - 1] : 0) + 0.25 * (1 + rng.below(16));
    y[i] = (i > 0 ? y[i - 1] : 0) + 0.25 * (1 + rng.below(16));
  }
  return lettered({{0, 0}, {x[2], 0}, {x[2], y[2]}, {0, y[2]}},
                  {{x[0], y[0]}, {x[0], y[1]}, {x[1], y[1]}, {x[1], y[0]}});
}

/* Wings and courtyards with right angles, some of them turned. In some, each corner is up to 14 cm beside its place. */
Corners random_outline(Random &rng)
{
  Corners out = rng.below(5) == 0 ? random_yard(rng) : random_blocks(rng, 3 + rng.below(3), 0.25);
  if (rng.below(4) == 0) {
    for (CornerEntry &c : out) {
      c.x += rng.below(100) * 0.001;
      c.y += rng.below(100) * 0.001;
    }
  }
  if (rng.below(4) != 0) {
    const double m = 2 + rng.below(50), n = 1 + rng.below(int(m) - 1);
    out = turned_exactly(out, m, n, m, -n);
  }
  return out;
}

/* Two gables are never next to each other. */
bool has_neighbours(const Corners &corners, const Shape &s)
{
  std::map<std::string, bool> gable;
  for (int face = 0; face < s.faces().size(); face++) {
    if (s.face_class(face) == "gable") {
      gable[std::string(s.corner(face))] = true;
    }
  }
  bool out = false;
  for (size_t i = 0, first = 0; i < corners.size(); i++) {
    first = corners[i].ring == corners[first].ring ? first : i;
    const bool last = i + 1 == corners.size() || corners[i + 1].ring != corners[i].ring;
    out = out || (gable.count(corners[i].key) && gable.count(corners[last ? first : i + 1].key));
  }
  return out;
}

void test_random(int cases, uint32_t seed, bool print)
{
  Counts n;
  Random rng(seed);
  for (int i = 0; i < cases && failures() < 10; i++) {
    const int before = failures();
    const Corners corners = random_outline(rng);
    const double pitches[] = {0.5, 1, 3}, pitch = pitches[rng.below(3)];
    const Roof kind = rng.below(2) ? kGable : kHip;
    RoofBench b(plan_of(corners, kind, pitch));
    const bool ok = b.attempt();
    UT_CHECK(ok);
    if (ok) {
      const Shape &s = b.made();
      const double area = area_inside(corners);
      UT_CHECK(s.faces().size() == 2 + 2 * int(corners.size()) && b.regions() == 3 && has_unique_ids(s));
      UT_CHECK(near(area_below(s), area, 0.01) && !has_neighbours(corners, s));
      if (kind == kHip) {
        const double off = std::fabs(attic_of(s) - hip_volume(corners, pitch)) / (area * pitch);
        UT_CHECK(off < 0.002); /* with a pitch of 1, as if the whole roof were 2 mm too high */
        n.most_off = std::max(n.most_off, off);
      }
      n.gables += int(gables_of(s).size() > 0);
      n.bent += int(b.bent());
      n.faces += int(corners.size());
      n.courtyards += corners.back().ring > 0;
      n.most_bent = std::max(n.most_bent, bent_by(s));
      UT_CHECK(bent_by(s) < 82); /* 5 mm to both sides */
    }
    if (failures() != before) {
      fprintf(stderr, "  outline %d, kind %d, pitch %g: %s\n", i, int(kind), pitch,
              ok ? "accepted" : b.r.error.describe().c_str());
      for (const CornerEntry &c : corners) {
        fprintf(stderr, "    %s %.17g,%.17g ring %d\n", c.key.c_str(), c.x, c.y, int(c.ring));
      }
    }
  }
  UT_CHECK(n.gables > cases / 10 && n.courtyards > 0 && n.bent > 0);
  if (print) {
    printf("%d outlines: %d with gables, %d with courtyards, %d of %d faces bent, by at most %.1f steps\n", cases,
           n.gables, n.courtyards, n.bent, n.faces, n.most_bent);
    printf("  volumes of hip roofs: with a pitch of 1, as if at most %.3f mm too high or too low\n", n.most_off * 1000);
  }
}

/* Shapes with an attic of many slopes are saved and loaded. */
void test_saved()
{
  for (const auto &[corners, kind] : {std::pair(kL, kGable), std::pair(slanted(kYard), kHip)}) {
    const RoofBuilt b(plan_of(corners, kind));
    const SavedForm form(shape::kShapeType);
    form.check(b.made(), 101);
    form.check_rename(b.made());
    SavedForm(shape::kBodyType).check(b.body(1), 499);
  }
}

/* No sine is needed for them, so every compiler has to give the same bits. */
std::string all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  Random rng(77);
  for (int i = 0; i < 100; i++) {
    const Corners corners = random_outline(rng);
    RoofBench b(plan_of(corners, i % 2 ? kGable : kHip, 0.25 * (1 + rng.below(12))));
    b.run_ok();
    h.h128(b.r.outputs[0].hash());
    h.h128(b.r.outputs[1].hash());
  }
  string text;
  append_hash(text, h.finish());
  return text.c_str();
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("%s\n", all_hashes().c_str());
    return ut_test_end();
  }
  if (argc >= 3 && !strcmp(argv[1], "--cases")) {
    test_random(atoi(argv[2]), argc >= 4 ? uint32_t(atoi(argv[3])) : 1, true);
    return ut_test_end();
  }
  test_known();
  test_gables();
  test_round();
  test_ids();
  test_openings();
  test_refusals();
  test_saved();
  test_random(150, 1, false);
  return ut_test_end();
}
