/* implicit/lang, implicit/mesh and shape/implicit together: from a program's text to a finished body with names (plan
 * 2026-12-31-implicit-reader, "From text to body"). */

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "litestl/tests/test_harness.h"
#include "support/implicit_body.h"
#include "ubertopo/implicit/lang/read.h"

using namespace ubertopo;

test_init;

namespace {

constexpr double kStep = 0x1p-13; /* of the grid of a body, in meters */

const char *const kProgram = "T = 0.125                      # the plate's thickness\n"
                             "\n"
                             "def sdf(p):\n"
                             "    plate = part(box(p, 1, 1, T), 'plate', 'steel')\n"
                             "    plate = cut(plate, cylinder(move(p, (0.25, 0.25, 0)), 0.1, 1))\n"
                             "    d = union(plate, part(cylinder(move(p, (0, 0, 0.25)), 0.1, 0.5), 'post', 'oak'))\n"
                             "    for i in range(3):\n"
                             "        q = move(turn(p, 'z', 90*i), (0.35, 0, T/2 + 0.08))\n"
                             "        d = union(d, part(sphere(q, 0.1), 'ball', 'steel', i))\n"
                             "    return d\n";

struct Shape {
  const char *name, *material;
};
const Shape kShapes[] = {
    {"plate", "steel"}, {"post", "oak"}, {"ball[0]", "steel"}, {"ball[1]", "steel"}, {"ball[2]", "steel"}};

/** How far a point is from the surface of a part. */
double distance_to(int shape, const double (&at)[3])
{
  const double z = at[2] - 0.25;
  if (shape == 0) {
    const double qx = std::fabs(at[0]) - 0.5, qy = std::fabs(at[1]) - 0.5, qz = std::fabs(at[2]) - 0.0625;
    const double hole = std::fabs(std::hypot(at[0] - 0.25, at[1] - 0.25) - 0.1);
    return std::min(std::fabs(std::max(qx, std::max(qy, qz))), hole);
  }
  if (shape == 1) {
    return std::fabs(std::max(std::hypot(at[0], at[1]) - 0.1, std::fabs(z) - 0.25));
  }
  const double center[3][2] = {{0.35, 0}, {0, 0.35}, {-0.35, 0}};
  const double dx = at[0] - center[shape - 2][0], dy = at[1] - center[shape - 2][1], dz = at[2] - 0.1425;
  return std::fabs(std::sqrt(dx * dx + dy * dy + dz * dz) - 0.1);
}

void test_text_to_body()
{
  implicit::ModelText text;
  implicit::ReadFault fault;
  const double cell = 0.025;
  const bool read = implicit::read_model(kProgram, {cell * 1e-6}, text, fault);
  if (!read) {
    fprintf(stderr, "line %d, column %d: %s\n", fault.line, fault.column, fault.text.c_str());
  }
  test_assert(read && text.parts.size() == std::size(kShapes));
  implicit::Model model;
  test_assert(!model.build(text.formula));

  litestl::util::Vector<shape::PartNames> parts;
  for (const implicit::PartText &part : text.parts) {
    parts.append({part.name, part.material});
  }
  const shape::ImplicitBodyNames names{{3, 5}, {"whole", "stone"}, {parts.data(), parts.size()}};
  implicit_test::MadeBody made;
  made.ok = shape::make_implicit_body(
      model, implicit_test::options_for(0.75, cell), names, true, made.body, made.report, made.fault);
  if (!made.ok) {
    fprintf(stderr, "%s\n", made.message().c_str());
  }
  test_assert(made.ok && !made.report.cut_off_at_box && !made.report.unclear_owner);

  /* One closed solid. The balls and the post reach into the plate. */
  const implicit_test::Contents contents(made.body);
  test_assert(contents.spaces.size() == 1 && contents.spaces[0].solid && contents.bad_sides == 0);
  test_assert(contents.open_faces == int(contents.parts.faces.size()));

  /* Each face has the names of the shape that it lies on. Near the border of two shapes, both are possible. */
  std::vector<int> faces(std::size(kShapes));
  int wrong = 0, unclear = 0;
  for (size_t f = 0; f < contents.parts.faces.size(); f++) {
    double middle[3] = {};
    for (int i = 0; i < 3; i++) {
      for (int a = 0; a < 3; a++) {
        middle[a] += double(contents.parts.vertices[int(contents.parts.corners[3 * int(f) + i])].at[a].raw) * kStep / 3;
      }
    }
    int nearest = 0, close = 0;
    for (int s = 0; s < int(std::size(kShapes)); s++) {
      nearest = distance_to(s, middle) < distance_to(nearest, middle) ? s : nearest;
      close += distance_to(s, middle) < cell;
    }
    if (close != 1) {
      unclear++;
      continue;
    }
    const auto &face = contents.parts.faces[int(f)];
    const std::string name = made.body.classes[int(face.name)].c_str();
    const std::string material = made.body.materials[int(face.material)].c_str();
    faces[size_t(nearest)]++;
    if (name != kShapes[nearest].name || material != kShapes[nearest].material) {
      if (wrong++ < 5) {
        fprintf(stderr, "at %g %g %g: %s, %s, not %s, %s\n", middle[0], middle[1], middle[2], name.c_str(),
                material.c_str(), kShapes[nearest].name, kShapes[nearest].material);
      }
    }
  }
  test_assert(wrong == 0);
  test_assert(made.body.classes.size() == std::size(kShapes) && made.body.materials.size() == 2);
  for (const int count : faces) {
    test_assert(count > 50);
  }
  test_assert(unclear < int(contents.parts.faces.size()) / 4);
  printf("text to body: %d faces, %d of them near a border\n", int(contents.parts.faces.size()), unclear);
}

/** Calculations that aren't finite stop the mesher at a point, which leads to a line of the program. */
void test_line_of_fault()
{
  const char *const program = "def sdf(p):\n"
                              "    x, z = p[:, 0], p[:, 2]\n"
                              "    dome = np.where(np.abs(x) < 0.3, np.sqrt(0.09 - x*x), 0)   # fine\n"
                              "    d = sphere(p, 0.5) - 0.1*dome\n"
                              "    return d + 0.01*np.log(z + 0.2)\n";
  implicit::ModelText text;
  implicit::ReadFault fault;
  const double cell = 0.05;
  test_assert(implicit::read_model(program, {cell * 1e-6}, text, fault));
  implicit::Model model;
  test_assert(!model.build(text.formula));
  implicit_test::MadeBody made;
  const shape::ImplicitBodyNames names{{3, 5}, {"whole", "stone"}, {}};
  made.ok = shape::make_implicit_body(
      model, implicit_test::options_for(0.75, cell), names, true, made.body, made.report, made.fault);
  test_assert(!made.ok && made.fault.mesh.kind == implicit::MeshFault::Kind::not_a_number);
  test_assert(made.fault.mesh.at[2] <= -0.2);
  test_assert(implicit::line_of_bad_value(model, text, made.fault.mesh.at) == 5);
}

} // namespace

int main()
{
  test_text_to_body();
  test_line_of_fault();
  return test_end();
}
