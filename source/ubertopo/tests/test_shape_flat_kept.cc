/* shape/: bodies without curved faces keep their hash, every saved byte, and every number of their mesh
 * (docs/plans/2026-12-25-terrain-and-road.md, stage 2). The numbers below were printed by the program as it was before
 * a body could have curved faces, and no change to those may change them.
 *
 *   test_shape_flat_kept           compares
 *   test_shape_flat_kept --print   prints them */

#include "support/shape_wires.h"

#include "ubertopo/shape/draw/placed_mesh.h"

#include <bit>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::BodyParts;

namespace {

/* A room of 4 by 3 by 2 m with one bent face, and with a column of each type that a graph can add. */
BodyParts room_with_columns()
{
  BodyParts out;
  const double corners[8][3] = {{0, 0, 0}, {4, 0, 0}, {4, 3, 0},   {0, 3, 0},
                                {0, 0, 2}, {4, 0, 2}, {4, 3, 2.5}, {0, 3, 2}};
  for (int i = 0; i < 8; i++) {
    const shape::StepPoint p = at(corners[i][0], corners[i][1], corners[i][2]);
    const geom::Lattice x(int64_t(p.x)), y(int64_t(p.y)), z(int64_t(p.z));
    out.vertices.append(BodyParts::Vertex{test_id("corner", i), geom::Point<geom::Lattice>(x, y, z)});
  }
  const uint32_t loops[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
  const PersistentId space = test_id("room");
  CellsBuilder flags(CellType::Bool, 6), wholes(CellType::Int, 6), numbers(CellType::Float, 6);
  for (int i = 0; i < 6; i++) {
    BodyParts::Face face;
    face.id = test_id("side", i);
    face.side[1] = space;
    face.loops = 1;
    face.name = uint32_t(i == 0 ? 0 : 1);
    face.material = uint32_t(i % 2);
    face.thickness = i * 0.125;
    face.draw_key = ident::derive(ident::tag::ProcDraw, "side", i);
    out.faces.append(face);
    out.loop_sizes.append(4);
    for (const uint32_t c : loops[i]) {
      out.corners.append(c);
    }
    flags.add_bool(i % 3 == 0);
    wholes.add_int(int64_t(i) * i - 7);
    numbers.add_float(i / 3.0);
  }
  string why;
  out.columns.append(BodyParts::Column{"flag", flags.finish(why)});
  out.columns.append(BodyParts::Column{"number", numbers.finish(why)});
  out.columns.append(BodyParts::Column{"whole", wholes.finish(why)});
  out.classes.append("floor");
  out.classes.append("other");
  out.materials.append("brick");
  out.materials.append("stone");
  out.inside.append({space, topo::Occupancy::Solid});
  return out;
}

Hash128 mesh_hash(const ObjectPtr &body)
{
  Vector<shape::PlacedBody, 1> all;
  shape::PlacedBody b;
  b.body = body;
  all.append(b);
  b.id = test_id("turned");
  b.matrix = {{{0.6, -0.8, 0, 12.5}, {0.8, 0.6, 0, -3.25}, {0, 0, 1, 0.1}}};
  all.append(b);
  b.id = test_id("mirrored");
  b.matrix = {{{0.6, 0.8, 0, 1012.5}, {0.8, -0.6, 0, 7.25}, {0, 0, 1, -4}}};
  b.mirrored = true;
  all.append(b);
  shape::PlacedMesh mesh;
  string why;
  UT_CHECK(shape::build_placed_mesh({all.data(), all.size()}, shape::MeshLimits(), mesh, why));
  Hasher128 h(ident::tag::TestOnly);
  for (const float p : mesh.positions) {
    h.u32(std::bit_cast<uint32_t>(p));
  }
  for (const uint32_t i : mesh.indices) {
    h.u32(i);
  }
  for (size_t i = 0; i < mesh.parts.size(); i++) {
    const shape::PlacedMesh::Part &p = mesh.parts[int(i)];
    h.u32(p.face);
    h.u32(p.material);
    for (uint32_t v = p.first_vertex; v < mesh.vertex_end(i); v++) {
      for (int c = 0; c < 3; c++) {
        h.u32(std::bit_cast<uint32_t>(mesh.normals[int(3 * v) + c]));
      }
    }
  }
  return h.finish();
}

struct Kept {
  std::string name, value, bytes, mesh;
};

Kept kept(const char *name, const ObjectPtr &body)
{
  const SavedForm form(shape::kBodyType);
  const std::string bytes = form.bytes(*body);
  Hasher128 h(ident::tag::TestOnly);
  h.str(bytes);
  string value, saved, mesh;
  append_hash(value, form.hash(*body));
  append_hash(saved, h.finish());
  append_hash(mesh, mesh_hash(body));
  return {name, value.c_str(), saved.c_str(), mesh.c_str()};
}
ObjectPtr made(BodyParts parts)
{
  std::string why;
  ObjectPtr out = built_body(std::move(parts), why);
  UT_CHECK(out);
  return out;
}
ObjectPtr built(const Building &b)
{
  const Built bench(b);
  string why;
  /* a copy that outlives the run */
  return SavedForm(shape::kBodyType).read(SavedForm(shape::kBodyType).bytes(bench.body(1)), why);
}

std::vector<Kept> all()
{
  std::vector<Kept> out;
  out.push_back(kept("two storeys", built({kEll, equal_storeys(2, 3)})));
  out.push_back(kept("a courtyard", built({kCourtyard, equal_storeys(3, 3), 0, 1})));
  out.push_back(kept("a room with columns", made(room_with_columns())));
  out.push_back(kept("one wire", made(fan_of_wires(1))));
  out.push_back(kept("five wires", made(fan_of_wires(5))));
  out.push_back(kept("nothing", made(BodyParts())));
  return out;
}

/* From before the change. */
const Kept kWanted[] = {
    {"two storeys", "c4413d7ee71c6ac96dfe9d73a84e56d1",
     "0d20a544c1144b87d430f634136bf1f3", "9bfb0776ef276b5dae4b224f4161a166"},
    {"a courtyard", "3a3b643d50aec9583bb245220abff8b0",
     "975b9dea608eb47dffbe5f223fa5544a", "2fb35b488a86c18fd1b26ae15ad21502"},
    {"a room with columns", "6e95b264e9d5d9f3793875eea6d7b7a5",
     "38671d4a8a46be0e0d66eccfc20ed9fe", "7055b3ad82047d76af161f140af4eed5"},
    {"one wire", "5116d227d29a6ece8e6828ff456e8d54",
     "95d4a7fc65c12b8e5c3e5935e946e9f4", "d41795e60d687650b929d84d07f9d216"},
    {"five wires", "8d513429f3715cb1dc794f9c5f31aa50",
     "bcf2a8b466cafcd9700c48ade0352bde", "d41795e60d687650b929d84d07f9d216"},
    {"nothing", "3e597cb201be882e7c1b58b3f4eb9b7a",
     "5962aeafc768042abffbe515350c2aea", "d41795e60d687650b929d84d07f9d216"},};

} // namespace

int main(int argc, char **argv)
{
  const std::vector<Kept> got = all();
  if (argc == 2 && !strcmp(argv[1], "--print")) {
    for (const Kept &k : got) {
      printf("    {\"%s\", \"%s\",\n     \"%s\", \"%s\"},\n", k.name.c_str(), k.value.c_str(), k.bytes.c_str(),
             k.mesh.c_str());
    }
    return ut_test_end();
  }
  UT_CHECK(got.size() == std::size(kWanted));
  for (size_t i = 0; i < got.size() && i < std::size(kWanted); i++) {
    UT_CHECK(is_text(got[i].name, kWanted[i].name.c_str()) && is_text(got[i].value, kWanted[i].value.c_str()));
    UT_CHECK(is_text(got[i].bytes, kWanted[i].bytes.c_str()) && is_text(got[i].mesh, kWanted[i].mesh.c_str()));
  }
  return ut_test_end();
}
