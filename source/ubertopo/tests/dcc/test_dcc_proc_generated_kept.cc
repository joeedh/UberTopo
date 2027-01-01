/* The promise of PD-017 for documents: later versions still load these files with buildings, power lines, ground, plants
 * and sites (docs/design/procedural-generated-block.md, "Old documents"). The files are in data/proc/kept/documents/,
 * each with a text of what it shows. NOTE.txt there says why no program writes that folder. There is one for every pair
 * of texts in data/proc/kept/, since old texts aren't migrated and documents are (PD-054).
 *
 * If a file doesn't load, the code is wrong, and not the file. What it shows may change (PD-052), but not by accident:
 * if the change is meant, update its text and say why in the commit. A new document gets a new file and row.
 *
 *   test_dcc_proc_generated_kept                 all tests
 *   test_dcc_proc_generated_kept --describe      prints the row and the text of each file, for a new one
 *   test_dcc_proc_generated_kept --write FOLDER  writes the documents as this version makes them, each with its text
 *   test_dcc_proc_generated_kept --texts FOLDER  writes the graph text and the values text that each document gives now,
 *                                                for data/proc/kept/ after an op has got a new version */

#include "proc_barriers_proof.h"
#include "proc_generated_rig.h"
#include "proc_graph_from_text.h"
#include "proc_terrain_proof.h"

#include "../support/proc_tables_text.h"

#include "ubertopo/dcc/proc/height_block.h"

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
   * coredcc's file, or of a block's, may change it, and so does the first of its ops that gets a new version. */
  const char *saved;
  /* Its text also has the hash of the graph's tables, which is that in test_proc_kept_texts. */
  bool tables = false;
};
constexpr Kept kKept[] = {
    {"building-1", "a1feeb6d861d7ab7260e33ed73b755c1", "a1feeb6d861d7ab7260e33ed73b755c1"},
    {"power-line-1", "54ec532691a2feee51d8fe0db14e2453", "54ec532691a2feee51d8fe0db14e2453"},
    {"house-1", "f60b7e4397bbe8db9e87d72a51d4fa16", "f60b7e4397bbe8db9e87d72a51d4fa16"},
    {"barriers-1", "d808516288bfe8ab4ce4b9ee49ddbc7c", "d808516288bfe8ab4ce4b9ee49ddbc7c", true},
    {"joined-pole-1", "09da2831b55189c6c099d2c720eb7b06", "09da2831b55189c6c099d2c720eb7b06", true},
    {"terrain-road-1", "f9a77a6d6cd8d57454ca2767bd05bc3e", "8d39a5612949597e42c7839d12f7259e", true},
    {"stand-1", "794f86713f1194ea64ac8eba307d7652", "672168faa1350618c243837db906d3e1", true},
    {"hedge-1", "fbfa12c792f87c57ec082788f02637c2", "fbfa12c792f87c57ec082788f02637c2", true},
    {"small-site-1", "ccef6b0145ff3fb4613792831be3f952", "9afe72655dcbbcc71d213fee06384933", true},
    {"small-site-parts-1", "a79099b8009e4d40656445c45bec7fd0", "a79099b8009e4d40656445c45bec7fd0", true},
    {"mast-line-1", "c83054a5f8701b4403dd69cd8d04e707", "c83054a5f8701b4403dd69cd8d04e707", true},
    {"mast-line-merged-1", "d60cc5e5bc2e3e1a140be54691dba708", "d60cc5e5bc2e3e1a140be54691dba708", true},
    {"mast-line-one-1", "0aeaae35ff94052079720208bfc36c5b", "0aeaae35ff94052079720208bfc36c5b", true},
    {"curved-street-1", "90cb81eafc29b467cdf0f586bb332e72", "f6f541c39c22b73cb34c3164b43c6e22", true},
    {"curved-parts-1", "613349e91f9f4c68ec426bb3b31c31e0", "613349e91f9f4c68ec426bb3b31c31e0", true},
    {"road-barrier-1", "e2f4a0ad154183835977f4c1757e140e", "8eb7d7fc145d25b2f597c4ab6b788c1b", true},
    {"outline-house-1", "130a7b2780f3b379327bc1ee43dca264", "130a7b2780f3b379327bc1ee43dca264", true},
    {"lake-and-river-1", "e0ab4227962f90259ced12a303f9e6b2", "e0ab4227962f90259ced12a303f9e6b2", true},
    {"bridge-and-culvert-1", "e9faa363f6796e84cef8ba81de691380", "e9faa363f6796e84cef8ba81de691380", true},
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

/* One of the kept texts as a graph. Its heights are in the text of its values. */
struct TextDoc : World {
  explicit TextDoc(const std::string &name) : World(false)
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const std::string graph = test::read_file("kept/" + name + ".graph.txt");
    const std::string values = test::read_file("kept/" + name + ".values.txt");
    const TextGraphs graphs = graphs_from_text(*this, graph);
    root = graphs.root();
    UT_CHECK(ok(lib.rename(root.h, name.c_str())));
    set_values(*this, graphs, values, proc::hash_graph_text(graph), cd::BlockId(), heights(graphs, graph, values));
    history.clear();
  }

private:
  /* A block with the grid in the values. */
  cd::PropValue heights(const TextGraphs &t, const std::string &graph, const std::string &text)
  {
    proc::RunValues values;
    proc::Error error;
    UT_CHECK(proc::read_values(text, t.program, table, t.layout, proc::hash_graph_text(graph), proc::Limits(), values,
                               error));
    cd::PropValue block;
    for (const auto &def : values.defs) {
      for (const proc::Value &v : def) {
        const proc::Grid *grid = v.is_none() || table.type(v.type)->kind != proc::TypeKind::Grid ?
                                     nullptr :
                                     proc::as_grid(v.object.get());
        if (grid) {
          UT_CHECK(block.isUndefined()); /* set_values() has one for all */
          block = add_heights_block(*this, test::small_heights());
          dcc::heights_of(lib, handle(&block))->set_grid(proc::GridPtr(grid));
        }
      }
    }
    return block;
  }
};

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
  if (name == "power-line-1") {
    World w(power_line_recipe());
    w.show("Line", w.root);
    UT_CHECK(w.set_output(w.show("Poles", w.root), "poles"));
    return w.save();
  }
  TextDoc w(name);
  dcc::Generators gens(w.lib);
  w.show("First", w.root);
  update(w, gens);
  proc::Vector<proc::string> outputs;
  w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType), [&](cd::BlockHandle h) {
    const dcc::Generated *g = dcc::generated_of(w.lib, h);
    UT_CHECK(g && g->shown && g->shown->outputs.size() > 0);
    outputs = g && g->shown ? g->shown->outputs : outputs;
  });
  for (size_t i = 1; i < outputs.size(); i++) {
    const std::string block = "Output " + std::string(i < 10 ? "0" : "") + std::to_string(i);
    UT_CHECK(w.set_output(w.show(block.c_str(), w.root), outputs[i].c_str()));
  }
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
std::string shown_by(World &w, const Kept &kept)
{
  std::string out = shown_by(w);
  if (kept.tables) {
    dcc::ProcBridge bridge(w.lib, w.table, w.snapshots);
    UT_CHECK(bridge.translate(w.named(kept.name).h));
    const dcc::ProcGraph &g = bridge.graph();
    proc::Cache cache;
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    proc::RunResult r;
    UT_CHECK(proc::run(g.program, w.table, g.layout, g.values, proc::State(), cache, strict, r));
    out += "tables: " + test::text_hash(test::Tables(r).text()) + "\n";
  }
  return out;
}

/* The texts of the graph that the document shows. */
Text texts_of(World &w)
{
  cd::BlockHandle root;
  w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType),
                      [&](cd::BlockHandle h) { root = w.lib.find(dcc::generated_of(w.lib, h)->graph()); });
  const Text t = w.Doc::text(root);
  UT_CHECK(t.ok);
  return t;
}

/* No node may be left as it was in an old file, and nothing may be lost. */
bool all_migrated(World &w)
{
  bool good = true;
  w.lib.forEach([&](cd::BlockHandle h, const cd::Datablock &) {
    const cd::GraphDef *def = cd::graphDefOf(w.lib, h);
    for (size_t i = 0; def && i < def->upgradeReport().notes.size(); i++) {
      const cd::GraphUpgradeNote &note = def->upgradeReport().notes[i];
      fprintf(stderr, "node %lld: %s\n", static_cast<long long>(note.node.value), note.text.c_str());
      good = false;
    }
  });
  return good;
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
    if (!w.load(file) || !all_migrated(w)) {
      fprintf(stderr, "%s.document can't be read any more. How an op changes: docs/design/procedural-migrations.md\n",
              want.name);
      UT_CHECK(false);
      continue;
    }
    UT_CHECK(same(shown_by(w, want), std::string(text.begin(), text.end())));
    /* a kept text is what its document gives, also after both are of new versions */
    const Text now = texts_of(w);
    const std::string kept = std::string("kept/") + want.name;
    if (now.graph != test::read_file(kept + ".graph.txt") || now.run != test::read_file(kept + ".values.txt")) {
      fprintf(stderr, "%s: the kept texts aren't those of the document. If one of its ops has a new version, copy what "
                      "--texts writes\n", want.name);
      UT_CHECK(false);
    }

    /* saved again, it shows the same */
    const std::vector<uint8_t> saved = w.save();
    World again(false);
    UT_CHECK(again.load(saved) && again.save() == saved);
    UT_CHECK(same(shown_by(again, want), std::string(text.begin(), text.end())));
    if (bytes_hash(saved) != want.saved) {
      fprintf(stderr,
              "%s.document is saved as a file with the hash %s now. If a new version of a file format or of an op is the "
              "reason, write that into kKept. If only one system or compiler gives it, the formats aren't exact\n",
              want.name, bytes_hash(saved).c_str());
      UT_CHECK(false);
    }
  }
}

/* What this version writes for the same document shows the same as the kept one. The other documents take long, and
 * writing doesn't depend on what is in them. */
void test_made_now()
{
  for (const Kept &want : std::span(kKept).first(3)) {
    const std::vector<uint8_t> text = read_bytes(path_of(want.name, ".expected.txt"));
    World w(false);
    UT_CHECK(w.load(make(want.name)) && same(shown_by(w, want), std::string(text.begin(), text.end())));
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
      const std::string text = shown_by(w, kept), start = std::string(argv[2]) + "/" + kept.name;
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
      const std::string saved = bytes_hash(w.save());
      printf("    {\"%s\", \"%s\", \"%s\"%s},\n%s\n", kept.name, bytes_hash(file).c_str(), saved.c_str(),
             kept.tables ? ", true" : "", shown_by(w, kept).c_str());
    }
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--texts")) {
    for (const Kept &kept : kKept) {
      World w(false);
      UT_CHECK(w.load(read_bytes(path_of(kept.name, ".document"))));
      const Text t = texts_of(w);
      const std::string start = std::string(argv[2]) + "/" + kept.name;
      write_bytes(start + ".graph.txt", t.graph.data(), t.graph.size());
      write_bytes(start + ".values.txt", t.run.data(), t.run.size());
    }
    return ut_test_end();
  }
  test_kept();
  test_made_now();
  return ut_test_end();
}
