#include "ubertopo/dcc/proc/generated_tables.h"

#include "ubertopo/shape/body/body.h"

#include "litestl/util/map.h"

namespace ubertopo::dcc {

using ident::PersistentId;
using proc::Hash128;
using proc::string;

/* The place of a part, and with @p body one part at that place. */
static PersistentId place_key(PersistentId id, const proc::FrameMatrix &matrix, const proc::Object *body)
{
  ident::Hasher128 h(ident::tag::ProcKey);
  h.h128(id);
  h.u64(uint64_t(uintptr_t(body)));
  for (const auto &row : matrix.m) {
    for (const double v : row) {
      h.f64_canonical(v);
    }
  }
  return h.finish();
}

static Hash128 content_of(const proc::ObjectPtr &body)
{
  ident::Hasher128 h(ident::tag::ProcValue);
  shape::body_fns().hash(*body, h);
  return h.finish();
}

GeneratedTables::GeneratedTables(std::span<const shape::PlacedBody> bodies, const shape::PlacedMesh &mesh)
{
  litestl::util::Map<string, int> known;
  litestl::util::Map<PersistentId, int> exact; /* the place of the name in texts_ */
  litestl::util::Map<PersistentId, int> first; /* the first body at a place */
  proc::Vector<int> next, names;               /* for each body: the next one at its place or -1, and its name */
  litestl::util::Map<PersistentId, int> last;
  for (int i = 0; i < int(bodies.size()); i++) {
    const shape::PlacedBody &b = bodies[i];
    const int *old = known.lookup_ptr(b.table);
    const int name = old ? *old : int(texts_.size());
    if (!old) {
      known.add(b.table, name);
      texts_.append(b.table);
    }
    names.append(name);
    next.append(-1);
    exact.add(place_key(b.id, b.matrix, b.body.get()), name); /* the first one stays */
    const PersistentId place = place_key(b.id, b.matrix, nullptr);
    if (const int *before = last.lookup_ptr(place)) {
      next[*before] = i;
    }
    else {
      first.add(place, i);
    }
    last.add_overwrite(place, i);
  }

  for (const shape::PlacedMesh::Placement &p : mesh.placements) {
    if (const int *name = exact.lookup_ptr(place_key(p.id, p.matrix, p.body.get()))) {
      of_placement_.append(*name);
      continue;
    }
    /* the object of another run */
    const int *start = first.lookup_ptr(place_key(p.id, p.matrix, nullptr));
    int found = start ? names[*start] : -1;
    bool doubt = false;
    for (int i = start ? *start : -1; i >= 0; i = next[i]) {
      doubt = doubt || names[i] != found;
    }
    if (doubt) {
      const Hash128 want = content_of(p.body);
      int i = *start;
      while (i >= 0 && content_of(bodies[i].body) != want) {
        i = next[i];
      }
      found = i >= 0 ? names[i] : -1;
    }
    of_placement_.append(found);
  }
}

std::string_view GeneratedTables::table(size_t placement) const
{
  const int name = placement < of_placement_.size() ? of_placement_[placement] : -1;
  return name < 0 ? std::string_view() : proc::view(texts_[name]);
}

int64_t GeneratedTables::bytes() const
{
  int64_t sum = int64_t(sizeof(*this) + of_placement_.size() * sizeof(int));
  for (const string &one : texts_) {
    sum += int64_t(sizeof(string) + one.size());
  }
  return sum;
}

} // namespace ubertopo::dcc
