/* The size of an instance (the column `scale`) in what is drawn, measured and joined: parts that are resized are
 * compared with parts that were made in that size (docs/plans/2026-12-27-vegetation-stand/proof.md, S11).
 *
 *   test_shape_scale          all tests
 *   test_shape_scale --times  measures 84,000 copies and 400 joined parts, with sizes and without
 *
 * How far the two may be apart. A body's points are whole steps of 2^-13 m. One that was made in the size s is up to
 * half a step off along each axis. One that is resized has the error of the size 1, times s. So two corners that belong
 * together differ by at most e = sqrt(3) * (s + 1) / 2 steps. Everything else follows from that:
 *
 * - A face whose outline is P long has a vector area that differs by at most P * e + n * e^2 / 2, for n corners. This is
 *   the bound for its area. Its normal differs by at most twice that, divided by the area.
 * - The volume of a space differs by at most its surface times e.
 * - What is drawn is rounded to floats as well, which adds a part of 2^-24 of the distance from the origin. */

#include "support/body_copies_check.h"
#include "support/shape_curved.h"

#include "ubertopo/proc/nodes/place/assembly.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Bodies = Vector<PlacedBody, 1>;

const std::vector<double> kSizes = {0.5, 1, 2, 1.37};
/** About no axis of the grid. */
const std::array<double, 4> kSkewTurn = {1, 0.3, -0.2, 0.45};

/* ---- Parts ---- */

Mesh in_size(Mesh m, double size)
{
  for (auto &p : m.points) {
    for (double &x : p) {
      x *= size;
    }
  }
  m.thickness *= size;
  return m;
}
/** It differs from its mirror image, and its faces state a thickness. */
Mesh bent_block()
{
  Mesh m = prism({{0, 0}, {1.3, 0}, {1.3, 0.4}, {0.4, 0.4}, {0.4, 2.1}, {0, 2.1}}, -0.2, 0.9);
  m.material = "wood";
  m.thickness = 0.125;
  return m;
}
/** A block with a square hole from the bottom to the top, not in its middle. */
Mesh pierced_block()
{
  Mesh m = prism({{0, 0}, {2, 0}, {2, 1.5}, {0, 1.5}}, 0, 0.7);
  for (const double z : {0.0, 0.7}) {
    for (const auto &p : Plan{{0.3, 0.2}, {0.9, 0.2}, {0.9, 1.1}, {0.3, 1.1}}) {
      m.points.push_back({p[0], p[1], z});
    }
  }
  for (int i = 0; i < 4; i++) {
    const int j = (i + 1) % 4;
    m.add({8 + j, 8 + i, 12 + i, 12 + j}, "hole");
  }
  m.faces[4].loops.push_back({8, 9, 10, 11});
  m.faces[5].loops.push_back({15, 14, 13, 12});
  m.thickness = 0.3;
  return m;
}

/* ---- Comparing ---- */

double corner_error(double size)
{
  return std::sqrt(3.0) * (size + 1) / 2 * shape::kStep;
}
double distance(const std::array<double, 3> &a, const std::array<double, 3> &b)
{
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}
/** The length of all edges of its triangles, and of those that only one triangle has. */
struct Edges {
  double all = 0, outline = 0;
  explicit Edges(const DrawnFace &f)
  {
    std::map<std::pair<uint32_t, uint32_t>, int> count;
    for (const auto &t : f.triangles) {
      for (int c = 0; c < 3; c++) {
        count[std::minmax(t[c], t[(c + 1) % 3])]++;
      }
    }
    for (const auto &[ends, times] : count) {
      const double length = distance(f.at[ends.first], f.at[ends.second]);
      all += times * length;
      outline += times == 1 ? length : 0;
    }
  }
};
/** What the triangles add to the volume and the surface, seen from @p origin. */
void add_triangles(const DrawnFace &f, const double origin[3], double &volume, double &surface)
{
  for (const auto &t : f.triangles) {
    double p[3][3], n[3] = {0, 0, 0};
    for (int k = 0; k < 3; k++) {
      for (int c = 0; c < 3; c++) {
        p[k][c] = f.at[t[k]][c] - origin[c];
      }
    }
    for (int k = 0; k < 3; k++) {
      add_corner(p[k], p[(k + 1) % 3], n);
    }
    volume += (n[0] * p[0][0] + n[1] * p[0][1] + n[2] * p[0][2]) / 3;
    surface += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  }
}

/** Compares two lists with the same placements and faces, by their ids. @p error gives the largest distance between two
 * corners that belong together, before floats, by the size of the placement in @p a. */
struct Compared {
  int faces = 0, wrong = 0;
  double worst = 0; /* the largest part of a bound that was used */

  void near(double a, double b, double most, const char *what, double size)
  {
    worst = std::max(worst, std::fabs(a - b) / most);
    if (!(std::fabs(a - b) <= most) && wrong++ < 5) {
      fprintf(stderr, "size %g, %s: %.9g instead of %.9g, which is more than %.3g apart\n", size, what, a, b, most);
    }
  }
  void same(bool good, const char *what, double size)
  {
    if (!good && wrong++ < 5) {
      fprintf(stderr, "size %g: not the same %s\n", size, what);
    }
  }
};
using ErrorOf = std::function<double(double)>;

Compared compare(const PlacedMesh &a, const PlacedMesh &b, const ErrorOf &error = corner_error)
{
  Compared out;
  const DrawnByNumber da = all_drawn(a, copy_list(a)), db = all_drawn(b, copy_list(b));
  const shape::PlacedFaces in_b(b);
  out.same(a.faces == b.faces && a.placements.size() == b.placements.size(), "number of faces", 0);
  double most = 0;
  for (const PlacedMesh::Placement &p : a.placements) {
    const double size = p.scale;
    double volume[2] = {0, 0}, surface[2] = {0, 0}, reach = 0;
    const double origin[3] = {p.matrix.m[0][3], p.matrix.m[1][3], p.matrix.m[2][3]};
    const auto &body = static_cast<const Body &>(*p.body);
    const auto &surfaces = body.k.faces.get<".f.surface">();
    double e = error(size);
    for (uint32_t row = 0; a.number(int(&p - a.placements.data()), row) != PlacedMesh::kNoFace; row++) {
      const uint32_t n = p.first_face + row;
      const shape::PlacedFaces::Found other = in_b.find(p.id, a.face(n).face_id);
      if (other.count != 1 || !da.count(n) || !db.count(other.number)) {
        out.same(false, "ids of faces", size);
        continue;
      }
      out.faces++;
      const DrawnFace &x = da.at(n), &y = db.at(other.number);
      const shape::FaceFacts fx = shape::face_facts(a, n), fy = shape::face_facts(b, other.number);
      const bool curved = !surfaces[row].none();
      out.same(fx.name == fy.name && fx.material == fy.material && x.material == y.material, "names", size);
      out.near(fx.thickness, fy.thickness, 1e-12, "thickness", size);
      out.same(x.at.size() == y.at.size() && x.triangles.size() == y.triangles.size(), "triangles", size);

      for (const auto &corner : y.at) {
        reach = std::max({reach, std::fabs(corner[0]), std::fabs(corner[1]), std::fabs(corner[2])});
      }
      const double floats = 8 * reach / (1 << 24), drawn = e + floats;
      most = std::max(most, drawn);
      for (const auto &corner : x.at) {
        double nearest = 1e300;
        for (const auto &there : y.at) {
          nearest = std::min(nearest, distance(corner, there));
        }
        out.near(nearest, 0, drawn, "place of a corner", size);
      }
      const Edges edges(y);
      /* the facts of flat faces come from the exact corners */
      const double by = curved ? drawn : e, corners = double(y.at.size());
      const double turned = edges.outline * by + corners * by * by / 2;
      out.near(fx.area, fy.area, (curved ? edges.all : edges.outline) * by + corners * by * by + 1e-9 * fy.area, "area",
               size);
      for (int c = 0; c < 3; c++) {
        out.near(fx.normal[c], fy.normal[c], 2 * turned / fy.area + 1e-6, "normal", size);
        out.near(fx.normal[c], x.normal[c], 1e-6, "normal that is drawn", size);
      }
      add_triangles(x, origin, volume[0], surface[0]);
      add_triangles(y, origin, volume[1], surface[1]);
    }
    e += 8 * reach / (1 << 24);
    out.near(volume[0], volume[1], 1.1 * surface[1] * e, "volume", size);
    out.same(volume[1] > 0, "sign of the volume", size);
  }
  double lo[2][3], hi[2][3];
  a.whole_box(lo[0], hi[0]);
  b.whole_box(lo[1], hi[1]);
  for (int c = 0; c < 3; c++) {
    out.near(lo[0][c], lo[1][c], most, "low side of the box", 0);
    out.near(hi[0][c], hi[1][c], most, "high side of the box", 0);
  }
  return out;
}

/* ---- What is drawn ---- */

/** One body in all of @p sizes: mirrored and not, upright and at a slant. And in `made` the same from bodies in the
 * size. */
struct Row {
  Bodies resized, made;

  Row(const std::function<ObjectPtr(double)> &body, const std::vector<double> &sizes, double apart)
  {
    const ObjectPtr one = body(1);
    for (const double size : sizes) {
      const ObjectPtr own = body(size);
      for (int k = 0; k < 4; k++) {
        const int id = int(resized.size());
        Frame f = turned_at(apart * k, -apart * double(id / 4), 3, 35);
        f = k < 2 ? f : turned_by(f, kSkewTurn);
        resized.append(stands(one, id, f, k % 2 == 1, "zinc", size));
        made.append(stands(own, id, f, k % 2 == 1, "zinc"));
      }
    }
  }
};
Row row_of(const Mesh &m, const std::vector<double> &sizes, double apart)
{
  return Row([&](double size) { return body_of(in_size(m, size)); }, sizes, apart);
}

void say(const char *name, const Compared &c)
{
  printf("%s: %d faces, up to %.0f%% of what the grid allows\n", name, c.faces, 100 * c.worst);
  UT_CHECK(c.wrong == 0 && c.faces > 0);
}

void test_drawn()
{
  const std::pair<const char *, Mesh> meshes[] = {
      {"bent block", bent_block()}, {"pierced block", pierced_block()}, {"post", post(30, 0.4, 0.5)}};
  for (const auto &[name, mesh] : meshes) {
    const Row row = row_of(mesh, kSizes, 12);
    const PlacedMesh made = placed_mesh(row.made, false), alone = placed_mesh(row.resized, false);
    UT_CHECK(is_sound(alone) && alone.skipped == 0);
    UT_CHECK(same_sums(sums_of_mesh(alone), sums_of_bodies({row.resized.data(), row.resized.size()})));
    say(name, compare(alone, made));
    /* and as copies, if it has enough triangles */
    const PlacedMesh copies = check_with_copies(row.resized);
    UT_CHECK(copies.copies.size() == (mesh.points.size() > 27 ? 16 : 0));
    UT_CHECK(copies.kinds.size() == (mesh.points.size() > 27 ? 1 : 0));
    say("  copies", compare(copies, made));
  }
}

/* The smallest and the largest size. */
void test_ends()
{
  say("bent block, 0.01", compare(placed_mesh(row_of(bent_block(), {0.01}, 1).resized, false),
                                  placed_mesh(row_of(bent_block(), {0.01}, 1).made, false)));
  const Row large = row_of(post(30, 0.4, 0.5), {100, 50}, 300);
  const PlacedMesh m = check_with_copies(large.resized, 1e-3);
  UT_CHECK(m.copies.size() == 8);
  say("post, 100", compare(m, placed_mesh(large.made, false)));
}

/* A curved face is split into triangles in the size 1, so its triangles are those of a body whose curves have a
 * tolerance as many times as large. The samples of the ground have to be on the grid, so the odd size is 11/8 here. */
void test_curved()
{
  const auto hill = [](double size) {
    std::string why;
    ObjectPtr body = built_body(ground_body(4, true, size), why);
    UT_CHECK(body && why.empty());
    return body;
  };
  const Row row(hill, {0.5, 1, 2, 1.375}, 150);
  const PlacedMesh made = placed_mesh(row.made, false);
  say("hill", compare(placed_mesh(row.resized, false), made));
  const PlacedMesh copies = check_with_copies(row.resized, 1e-3);
  UT_CHECK(copies.copies.size() == 16);
  say("  copies", compare(copies, made));
}

/* A copy's triangles are floats in the space of its prototype, whose points may be up to 2 km from its origin. That
 * holds for every size: the mesh of the prototype doesn't change with it. A size of 100 puts such points 200 km away,
 * where floats are 1.6 cm apart, in the mesh without copies too. */
void test_far()
{
  constexpr double kReach = 1900;
  const ObjectPtr wide = body_of(post(30, kReach)), wider = body_of(post(30, 2100));
  for (const double size : {0.5, 1.0, 100.0}) {
    Bodies bodies, more;
    for (int i = 0; i < 8; i++) {
      bodies.append(stands(wide, i, turned_at(10.0 * i, 3, 0, 17.0 * i), i % 2 == 1, "", size));
      more.append(stands(wider, i, turned_at(10.0 * i, 3, 0, 17.0 * i), i % 2 == 1, "", size));
    }
    /* each of three products and their sum is rounded, and so is the point of the mesh */
    UT_CHECK(check_with_copies(bodies, 6 * size * kReach / (1 << 24)).copies.size() == 8);
    UT_CHECK(check_with_copies(more, 6 * size * 2100 / (1 << 24)).copies.size() == 0);
  }
}

/* ---- Tables ---- */

std::function<void(Collection &)> with_sizes(std::vector<double> sizes)
{
  return [sizes](Collection &c) {
    CellsBuilder cells(CellType::Float, c.size());
    for (int i = 0; i < c.size(); i++) {
      cells.add_float(sizes[size_t(i) % sizes.size()]);
    }
    string why;
    c.set(kScaleColumn, cells.finish(why));
    UT_CHECK(why.size() == 0);
  };
}
/** The bodies of the assembly. */
Bodies bodies_in(const JoinBench &b)
{
  Bodies out;
  string why;
  UT_CHECK(shape::add_bodies(*b.table, b.r.outputs[2].type(), b.r.outputs[2], "parts", out, why) ==
           shape::BodyList::Added);
  return out;
}
bool same_bytes(const PlacedMesh &a, const PlacedMesh &b)
{
  const auto same = [](const auto &x, const auto &y) {
    return x.size() == y.size() && (x.size() == 0 || memcmp(x.data(), y.data(), x.size() * sizeof(x[0])) == 0);
  };
  return same(a.positions, b.positions) && same(a.normals, b.normals) && same(a.indices, b.indices) &&
         std::equal(a.lo, a.lo + 3, b.lo) && std::equal(a.hi, a.hi + 3, b.hi);
}

std::vector<Placed> many_places(int count, double apart)
{
  std::vector<Placed> out;
  const int side = int(std::ceil(std::sqrt(double(count))));
  for (int i = 0; i < count; i++) {
    out.push_back({i, turned_at(apart * (i % side), apart * (i / side), 0.3, 11.0 * i), i % 3 == 1});
  }
  return out;
}

/* A column with only ones changes nothing that is drawn or joined, to the last bit. */
void test_ones()
{
  PartRows posts = {"posts", post(30, 0.4), many_places(12, 5)};
  PartRows blocks = {"blocks", bent_block(), many_places(5, 0.9)}; /* they overlap */
  JoinBench b;
  b.of({posts, blocks});
  const PlacedMesh plain = placed_mesh(bodies_in(b), false), plain_copies = placed_mesh(bodies_in(b), true);
  const shape::BodyCopyList list = copy_list(plain_copies);
  const PersistentId joined = b.r.outputs[0].content_hash(), parts = b.r.outputs[2].content_hash();
  posts.change = blocks.change = with_sizes({1});
  b.of({posts, blocks});
  const PlacedMesh ones = placed_mesh(bodies_in(b), false), ones_copies = placed_mesh(bodies_in(b), true);
  UT_CHECK(same_bytes(plain, ones) && same_bytes(plain_copies, ones_copies) && plain_copies.copies.size() == 12);
  UT_CHECK(copy_list(ones_copies).content == list.content);
  UT_CHECK(b.r.outputs[0].content_hash() == joined && !(b.r.outputs[2].content_hash() == parts));

  /* another size in one row changes both */
  posts.change = with_sizes({1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1.0001});
  b.of({posts, blocks});
  UT_CHECK(!(copy_list(placed_mesh(bodies_in(b), true)).content == list.content));
  UT_CHECK(!(b.r.outputs[0].content_hash() == joined));
}

/* ---- Joined ---- */

/** A result of body.realize that stays when the bench runs again. */
struct Joined {
  ObjectPtr body;
  explicit Joined(JoinBench &b, const std::vector<PartRows> &tables)
  {
    UT_CHECK(passes_full_check(b.of(tables)));
    body = b.r.outputs[0].shared_object();
  }
  PlacedMesh mesh() const
  {
    Bodies one;
    one.append(PlacedBody());
    one[0].body = body;
    return placed_mesh(one, false);
  }
  BodyFacts facts() const
  {
    return BodyFacts(static_cast<const Body &>(*body));
  }
};
/** A table for each size with @p rows. Resized, or made in the size: only the bodies of the prototypes and the column
 * differ, so both graphs give the same ids. */
std::vector<PartRows> tables_in_sizes(const Mesh &m, bool resized, const std::vector<double> &sizes,
                                      const std::function<std::vector<Placed>(double)> &rows)
{
  std::vector<PartRows> out;
  for (const double size : sizes) {
    out.push_back({"size" + std::to_string(out.size()), resized ? m : in_size(m, size), rows(size)});
    if (resized) {
      out.back().change = with_sizes({size});
    }
  }
  return out;
}

void compare_joined(const char *name, const Mesh &m, const std::vector<double> &sizes,
                    const std::function<std::vector<Placed>(double)> &rows)
{
  JoinBench b;
  const Joined resized(b, tables_in_sizes(m, true, sizes, rows)), made(b, tables_in_sizes(m, false, sizes, rows));
  /* the points of both are rounded to the grid once more where they stand */
  const double e = corner_error(*std::max_element(sizes.begin(), sizes.end())) + std::sqrt(3.0) * shape::kStep;
  say(name, compare(resized.mesh(), made.mesh(), [e](double) { return e; }));
  const BodyFacts x = resized.facts(), y = made.facts();
  UT_CHECK(x.faces.size() == y.faces.size() && x.points.size() == y.points.size() && x.spaces.size() == y.spaces.size());
  int wrong = 0;
  for (const auto &[id, face] : y.faces) {
    const auto found = x.faces.find(id);
    wrong += found == x.faces.end() || !(found->second.draw_key == face.draw_key) ||
             std::fabs(found->second.thickness - face.thickness) > 1e-12;
  }
  for (const auto &[id, at] : y.points) {
    const auto found = x.points.find(id);
    for (int c = 0; c < 3; c++) {
      wrong += found == x.points.end() || double(std::llabs(found->second[c] - at[c])) * shape::kStep > e;
    }
  }
  for (const auto &[id, space] : y.spaces) {
    const auto found = x.spaces.find(id);
    wrong += found == x.spaces.end() || found->second.inside != space.inside ||
             std::fabs(found->second.volume - space.volume) > 0.01 * space.volume;
  }
  UT_CHECK(wrong == 0);
}

void test_joined()
{
  /* apart: upright, mirrored and at a slant */
  const auto apart = [](double size) {
    std::vector<Placed> out;
    for (int k = 0; k < 4; k++) {
      Frame f = frame_at(9 * k, 20 * size, 2);
      out.push_back({k, k < 2 ? f : turned_by(f, kSkewTurn), k % 2 == 1});
    }
    return out;
  };
  compare_joined("joined blocks", bent_block(), kSizes, apart);
  compare_joined("joined pierced blocks", pierced_block(), kSizes, apart);
  compare_joined("joined posts", post(30, 0.4, 0.5), kSizes, apart);
  const auto one = [](double) { return std::vector<Placed>{{0, frame_at(1, 2, 3)}}; };
  compare_joined("joined block, 0.01", bent_block(), {0.01}, one);
  compare_joined("joined block, 100", bent_block(), {100}, one);
  /* cubes in a line: each touches the next one in its whole side, which has to vanish between them */
  for (const double size : kSizes) {
    const auto line = [](double s) {
      return std::vector<Placed>{{0, frame_at(0, 0, 0)}, {1, frame_at(s, 0, 0)}, {2, frame_at(2 * s, s, 0), true}};
    };
    compare_joined("cubes in a line", box({0, 0, 0}, {1, 1, 1}), {size}, line);
    JoinBench b;
    const BodyFacts facts(b.of(tables_in_sizes(box({0, 0, 0}, {1, 1, 1}), true, {size}, line)));
    UT_CHECK(facts.faces.size() == 18 - 2);
    UT_CHECK(std::fabs(facts.volume(Occupancy::Solid) - 3 * size * size * size) < 20 * size * size * shape::kStep);
  }
}

/* Sizes for parts of one kind, that overlap in the exact places of the grid: volumes that are easy to say. */
void test_overlap()
{
  JoinBench b;
  PartRows cubes = {"cubes", box({0, 0, 0}, {1, 1, 1}), placed_at({{0, 0, 0}, {0.5, 0.5, 0.5}, {4, 0, 0}})};
  cubes.change = with_sizes({1, 2, 0.5});
  const BodyFacts facts(b.of({cubes}));
  /* the first keeps its 1, the second has 8 less what the first has of it */
  UT_CHECK(facts.text() == "solid 7.875 - 9\nsolid 1 - 9\nsolid 0.125 - 6");
  /* a pole with its parts, 1.37 times as large. The faces that touch can miss each other by a step. */
  std::vector<PartRows> pole = poles_at({{0, 0, 0}});
  const double before = BodyFacts(b.of(pole)).volume(Occupancy::Solid);
  for (PartRows &table : pole) {
    table.change = with_sizes({1.37});
    for (Placed &p : table.rows) {
      for (double &x : p.frame.at) {
        x *= 1.37;
      }
    }
  }
  const double after = BodyFacts(b.of(pole)).volume(Occupancy::Solid);
  UT_CHECK(std::fabs(after / before - 1.37 * 1.37 * 1.37) < 5e-3);
}

/* The limits count where the part stands, in its size there. */
void test_limits()
{
  JoinBench b;
  const auto cubes = [](double x, double size) {
    PartRows out = {"cubes", box({0, 0, 0}, {1, 1, 1}), placed_at({{x, 0, 0}})};
    out.change = with_sizes({size});
    return out;
  };
  UT_CHECK(BodyFacts(b.of({cubes(8180, 10)})).faces.size() == 6);
  UT_CHECK(b.refuses({cubes(8180, 13)}, "of \"cubes\": it reaches farther than 8192 m from the origin along an axis"));
  UT_CHECK(b.refuses({cubes(8191.75, 1)}, "it reaches farther than 8192 m"));
  UT_CHECK(BodyFacts(b.of({cubes(8191.75, 0.25)})).faces.size() == 6);
  /* 5 mm thick is 41 steps, and a hundredth of it is less than half a step */
  PartRows plate = {"plates", box({0, 0, 0}, {1, 1, 0.005}), placed_at({{0, 0, 0}})};
  UT_CHECK(BodyFacts(b.of({plate})).faces.size() == 6);
  plate.change = with_sizes({0.01});
  UT_CHECK(b.refuses({plate}, "of \"plates\": it isn't a valid body where it stands, with its points on the grid: "));
  /* The corner of a notch, 5 mm from the other side, gets onto it. All points stay apart, so only the check of each
   * part finds that. It can't rely on the same body having been valid in the size 1. */
  PartRows notched = {"notched", prism({{0, 0}, {1, 0}, {1, 1}, {0.5, 0.005}, {0, 1}}, 0, 1),
                      placed_at({{0, 0, 0}, {5, 0, 0}})};
  UT_CHECK(BodyFacts(b.of({notched})).faces.size() == 14);
  notched.change = with_sizes({1, 0.01});
  UT_CHECK(b.refuses({notched}, "of \"notched\": it isn't a valid body where it stands, with its points on the grid: "));
}

/* ---- Times ---- */

double ms_of(const std::function<void()> &f)
{
  std::vector<double> all;
  for (int i = 0; i < 7; i++) {
    const auto start = std::chrono::steady_clock::now();
    f();
    all.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }
  std::sort(all.begin(), all.end());
  return all[all.size() / 2];
}
void times()
{
  JoinBench b;
  for (const char *sizes : {"no column", "ones", "sizes"}) {
    PartRows posts = {"posts", post(40, 0.1), many_places(84000, 2)};
    if (sizes[0] != 'n') {
      posts.change = with_sizes(sizes[0] == 'o' ? std::vector<double>{1} : std::vector<double>{0.8, 1.37, 1, 0.55, 1.2});
    }
    b.start();
    DefMaker d(*b.table, "d1");
    const std::string assembly = add_parts(d, {posts});
    for (int i = 0; i < 3; i++) {
      d.out("assembly", assembly);
    }
    use_defs(b, {&d});
    b.run_ok();
    Bodies bodies;
    PlacedMesh m;
    const double rows = ms_of([&] { bodies = bodies_in(b); });
    const double mesh = ms_of([&] { m = placed_mesh(bodies, true); }), list = ms_of([&] { copy_list(m); });
    printf("84,000 copies, %-9s: rows %.2f ms, mesh %.2f ms, list %.2f ms; %d copies\n", sizes, rows, mesh, list,
           int(m.copies.size()));
  }
  for (const char *sizes : {"no column", "ones", "sizes", "turned"}) {
    PartRows blocks = {"blocks", post(12, 0.4), many_places(400, 5)};
    /* a part that is turned by an odd angle is checked by itself, as one with a size is */
    for (Placed &p : blocks.rows) {
      p.frame = sizes[0] == 't' ? p.frame : frame_at(p.frame.at[0], p.frame.at[1], p.frame.at[2]);
    }
    if (sizes[0] == 'o' || sizes[0] == 's') {
      blocks.change = with_sizes(sizes[0] == 'o' ? std::vector<double>{1} : std::vector<double>{0.8, 1.37, 1, 0.55, 1.2});
    }
    b.give({blocks});
    const double run = ms_of([&] {
      b.cache.clear();
      b.state = State();
      b.run_ok();
    });
    printf("400 joined parts, %-9s: the run %.1f ms\n", sizes, run);
  }
  /* what the tolerance of the curves is worth */
  for (const double size : {1.0, 20.0}) {
    std::string why;
    BodyParts own = ground_body(4, true, size);
    own.skeleton_tolerance = CurvedMaker::kUnit / 64;
    Bodies fine, coarse;
    fine.append(stands(built_body(std::move(own), why), 0, Frame()));
    coarse.append(stands(built_body(ground_body(4, true), why), 0, Frame(), false, "", size));
    printf("hill in the size %g: %d triangles if it is made so, %d if it is resized\n", size,
           int(placed_mesh(fine, false).indices.size() / 3), int(placed_mesh(coarse, false).indices.size() / 3));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1 && strcmp(argv[1], "--times") == 0) {
    times();
    return ut_test_end();
  }
  test_drawn();
  test_ends();
  test_curved();
  test_far();
  test_ones();
  test_joined();
  test_overlap();
  test_limits();
  return ut_test_end();
}
