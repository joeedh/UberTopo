/* The promise of PD-017 for documents: later versions still load these files, and their blocks show the same buildings
 * and power lines (docs/design/procedural-generated-block.md). The files are in data/proc/kept/documents/, each with a
 * text of what it shows. NOTE.txt there says why no program writes that folder.
 *
 * If this test fails, what reads a document, the bridge or an op is wrong, and not the files. A change that needs
 * another document gets another file and another row in kKept, and the rows that are there stay.
 *
 *   test_dcc_proc_generated_kept                 all tests
 *   test_dcc_proc_generated_kept --describe      prints the row and the text of each file, for a new one
 *   test_dcc_proc_generated_kept --write FOLDER  writes the documents as this version makes them, each with its text */

#include "proc_barriers_proof.h"
#include "proc_generated_rig.h"

#include "coredcc/scene/instance_buffers.h"

#include <cmath>
#include <cstring>

namespace {

using ubertopo::ident::PersistentId;

struct Kept {
  const char *name;
  /* Of the bytes of the file. It never changes. */
  const char *file;
  /* Of the file that this version saves after loading it. Compilers and systems have to agree on it. A new version of
   * coredcc's file, or of a block's, may change it. */
  const char *saved;
};
constexpr Kept kKept[] = {
    {"building-1", "a1feeb6d861d7ab7260e33ed73b755c1", "a1feeb6d861d7ab7260e33ed73b755c1"},
    {"power-line-1", "54ec532691a2feee51d8fe0db14e2453", "54ec532691a2feee51d8fe0db14e2453"},
};

std::string bytes_hash(const std::vector<uint8_t> &bytes)
{
  const std::string_view all(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  return test::hash_text(ubertopo::ident::derive(ubertopo::ident::tag::TestOnly, all));
}
std::string path_of(const char *name, const char *end)
{
  return std::string(UT_PROC_DATA_DIR "/kept/documents/") + name + end;
}
std::vector<uint8_t> read_bytes(const std::string &path)
{
  std::vector<uint8_t> out;
  if (FILE *f = fopen(path.c_str(), "rb")) {
    uint8_t part[4096];
    while (const size_t n = fread(part, 1, sizeof(part), f)) {
      out.insert(out.end(), part, part + n);
    }
    fclose(f);
  }
  else {
    fprintf(stderr, "can't read %s\n", path.c_str());
  }
  return out;
}
void write_bytes(const std::string &path, const void *data, size_t size)
{
  FILE *f = fopen(path.c_str(), "wb");
  UT_CHECK(f != nullptr);
  if (f) {
    UT_CHECK(fwrite(data, 1, size, f) == size);
    fclose(f);
  }
}

/* Of the faces: the ids of placement and face, the material, and the corners in whole steps of 1/8192 m. How a face is
 * split into triangles, and the order of the faces, aren't part of it. */
std::string faces_hash(const PlacedMesh &m)
{
  using Corner = std::array<int64_t, 3>;
  std::map<std::pair<PersistentId, PersistentId>, std::string> faces;
  for (size_t i = 0; i < m.parts.size(); i++) {
    std::set<Corner> corners;
    for (uint32_t v = m.parts[i].first_vertex; v < m.vertex_end(i); v++) {
      const float *p = &m.positions[3 * size_t(v)];
      corners.insert(
          {std::llround(double(p[0]) * 8192), std::llround(double(p[1]) * 8192), std::llround(double(p[2]) * 8192)});
    }
    std::string text = str(m.materials[m.parts[i].material]);
    for (const Corner &c : corners) {
      text += " " + std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]);
    }
    const PlacedMesh::Face face = m.face(m.parts[i].face);
    UT_CHECK(faces.emplace(std::pair(face.placement_id, face.face_id), text).second);
  }
  std::string all;
  for (const auto &[ids, text] : faces) {
    all += test::hash_text(ids.first) + " " + test::hash_text(ids.second) + " " + text + "\n";
  }
  return test::hash_text(ubertopo::ident::derive(ubertopo::ident::tag::TestOnly, std::string_view(all)));
}

/* What the blocks of a document show, by name. */
std::string describe(World &w)
{
  std::map<std::string, std::string> blocks;
  w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType), [&](cd::BlockHandle h) {
    const dcc::Generated *g = dcc::generated_of(w.lib, h);
    if (!g || !g->shown || !g->shown->mesh) {
      blocks[str(w.lib.get(h)->name())] = "nothing\n";
      return;
    }
    const PlacedMesh &m = *g->shown->mesh;
    std::string text = std::string(dcc::generated_state_name(w.state(h))) + ", output \"" + str(g->output) + "\": ";
    text += std::to_string(m.indices.size() / 3) + " triangles of " + std::to_string(m.parts.size()) + " faces, ";
    text += std::to_string(m.placements.size()) + " placements, " + std::to_string(m.wires) + " wires\n";
    text += "  outputs:";
    for (const proc::string &name : g->shown->outputs) {
      text += " " + str(name);
    }
    text += "\n  m2: " + test::areas_text(test::sums_of_mesh(m)) + "\n  faces: " + faces_hash(m) + "\n";
    blocks[str(w.lib.get(h)->name())] = text;
  });
  std::string out;
  for (const auto &[name, text] : blocks) {
    out += name + ": " + text;
  }
  return out;
}

/* A document as a person would make it. */
std::vector<uint8_t> make(const std::string &name)
{
  if (name == "building-1") {
    World w;
    const World::Shown house = w.show("House", w.root);
    /* another root with the same group, and an output by its name */
    const World::Shown tower = w.outputs(w.run(dcc::kCopyGeneratedCommand, {{"object", w.any(house.object)}}));
    const Graph root = w.graph(tower.graph);
    UT_CHECK(ok(w.lib.rename(tower.block, "Tower")) && w.set(root, test::kStoreys, cd::PropValue::ofInt(9)));
    UT_CHECK(w.set(root, test::kWallMaterial, cd::PropValue::ofString("stone")) && w.set_output(tower, "items"));
    return w.save();
  }
  World w(power_line_recipe());
  w.show("Line", w.root);
  UT_CHECK(w.set_output(w.show("Poles", w.root), "poles"));
  return w.save();
}

/* The parts and wires as a text. coredcc has to accept the list of wires and every tube. */
std::string shown_by(World &w)
{
  dcc::Generators gens(w.lib);
  update(w, gens);
  w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType), [&](cd::BlockHandle h) {
    cd::InstanceBuffers copies;
    UT_CHECK(ok(copies.update(w.ctx, h)) && copies.valid() && copies.list().count() == w.mesh(h)->wires);
    cd::GeometryBuffers tube;
    UT_CHECK(ok(tube.init({})));
    for (int32_t p = 0; p < int32_t(copies.list().prototypes.size()); p++) {
      UT_CHECK(ok(tube.update(w.ctx, copies, p)) && ok(tube.validate()) && tube.vertexCount() > 0);
    }
  });
  return describe(w);
}

void test_kept()
{
  for (const Kept &want : kKept) {
    const std::vector<uint8_t> file = read_bytes(path_of(want.name, ".document"));
    const std::vector<uint8_t> text = read_bytes(path_of(want.name, ".expected.txt"));
    if (bytes_hash(file) != want.file) {
      fprintf(stderr,
              "the file data/proc/kept/documents/%s.document was changed. Later versions have to read it as it is: put "
              "it back, and add another file for what is new\n",
              want.name);
      UT_CHECK(false);
      continue;
    }
    World w(false);
    UT_CHECK(w.load(file));
    UT_CHECK(same(shown_by(w), std::string(text.begin(), text.end())));

    /* saved again, it shows the same */
    const std::vector<uint8_t> saved = w.save();
    World again(false);
    UT_CHECK(again.load(saved) && again.save() == saved);
    UT_CHECK(same(shown_by(again), std::string(text.begin(), text.end())));
    if (bytes_hash(saved) != want.saved) {
      fprintf(stderr,
              "%s.document is saved as a file with the hash %s now. If a new version of a file format is the reason, "
              "write that into kKept. If only one system or compiler gives it, the formats aren't exact\n",
              want.name, bytes_hash(saved).c_str());
      UT_CHECK(false);
    }
  }
}

/* What this version writes for the same document shows the same as the kept one. */
void test_made_now()
{
  for (const Kept &want : kKept) {
    const std::vector<uint8_t> text = read_bytes(path_of(want.name, ".expected.txt"));
    World w(false);
    UT_CHECK(w.load(make(want.name)) && same(shown_by(w), std::string(text.begin(), text.end())));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    for (const Kept &kept : kKept) {
      const std::vector<uint8_t> file = make(kept.name);
      World w(false);
      UT_CHECK(w.load(file));
      const std::string text = shown_by(w), start = std::string(argv[2]) + "/" + kept.name;
      write_bytes(start + ".document", file.data(), file.size());
      write_bytes(start + ".expected.txt", text.data(), text.size());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--describe")) {
    for (const Kept &kept : kKept) {
      const std::vector<uint8_t> file = read_bytes(path_of(kept.name, ".document"));
      World w(false);
      UT_CHECK(w.load(file));
      printf("    {\"%s\", \"%s\", \"%s\"},\n%s\n", kept.name, bytes_hash(file).c_str(), bytes_hash(w.save()).c_str(),
             shown_by(w).c_str());
    }
    return ut_test_end();
  }
  test_kept();
  test_made_now();
  return ut_test_end();
}
