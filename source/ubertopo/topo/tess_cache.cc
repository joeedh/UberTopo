/* TessCache (plan 2026-12-02-uv-generation §4.3, W1): entries made in
 * parallel into per-chunk staging blobs, in their final byte layout, then
 * placed and copied in row order, so the pages don't depend on the number of
 * threads. */

#include "ubertopo/topo/tess_cache.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include "litestl/util/task.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::topo {

namespace util = litestl::util;
namespace task = litestl::task;

const char *tess_face_status_name(TessFaceStatus s)
{
  switch (s) {
    case TessFaceStatus::Unbuilt: return "Unbuilt";
    case TessFaceStatus::Ok: return "Ok";
    case TessFaceStatus::NoTess: return "NoTess";
    case TessFaceStatus::Curved: return "Curved";
    case TessFaceStatus::Surfaced: return "Surfaced";
  }
  return "?";
}

namespace {

/* faces per chunk in build, and per chunk of the given faces in update: the
 * chunks don't depend on the number of threads */
constexpr int kFaceChunk = 32;
constexpr int kUpdateChunk = 16;

static_assert(sizeof(geom::Triangle) == 3 * sizeof(uint32_t) && alignof(geom::Triangle) == alignof(uint32_t));

/* An entry's layout, from offset 0 (16-aligned): the head (the normal, then
 * the box), positions, triangles, coedges (one per corner), loop_off
 * (loops + 1). */
template <geom::CoordType C> struct EntryHead {
  double normal[3];
  geom::Point<C> lo, hi;
};
template <geom::CoordType C> constexpr uint32_t kHeadBytes = uint32_t(3 * sizeof(double) + 2 * sizeof(geom::Point<C>));
static_assert(sizeof(EntryHead<double>) == kHeadBytes<double> && sizeof(EntryHead<float>) == kHeadBytes<float> &&
                  sizeof(EntryHead<geom::Lattice>) == kHeadBytes<geom::Lattice>,
              "the head has no padding, so entries compare as bytes");

template <geom::CoordType C> uint32_t entry_bytes(uint32_t corners, uint32_t tris, uint32_t loops)
{
  static_assert(sizeof(geom::Point<C>) == 3 * sizeof(C), "positions are copied as bytes");
  static_assert(sizeof(geom::Point<C>) % alignof(uint32_t) == 0 && kHeadBytes<C> % alignof(C) == 0);
  return uint32_t(kHeadBytes<C> + corners * sizeof(geom::Point<C>) + tris * sizeof(geom::Triangle) +
                  (size_t(corners) + loops + 1) * sizeof(uint32_t));
}

/* The entry's head: the box of every position, and half the sum of the
 * triangles' cross products, or without triangles of the loops' (Newell),
 * taken about the first position. */
template <geom::CoordType C>
EntryHead<C> make_head(std::span<const geom::Point<C>> pts, uint32_t loop_end, std::span<const uint32_t> off,
                       std::span<const geom::Triangle> tris)
{
  EntryHead<C> h;
  memset(static_cast<void *>(&h), 0, sizeof(h)); /* every byte, as entries compare as bytes */
  if (pts.empty()) {
    return h;
  }
  h.lo = h.hi = pts[0];
  for (const geom::Point<C> &p : pts) {
    for (int a = 0; a < 3; a++) {
      if (geom::CoordTraits<C>::compare(p, h.lo, a) < 0) {
        h.lo[a] = p[a];
      }
      if (geom::CoordTraits<C>::compare(p, h.hi, a) > 0) {
        h.hi[a] = p[a];
      }
    }
  }
  const litestl::math::double3 o = geom::to_double3<C>(pts[0]);
  const auto rel = [&](uint32_t i) {
    const litestl::math::double3 q = geom::to_double3<C>(pts[i]);
    return litestl::math::double3(q[0] - o[0], q[1] - o[1], q[2] - o[2]);
  };
  double n[3] = {0, 0, 0};
  const auto add = [&](const litestl::math::double3 &u, const litestl::math::double3 &v) {
    n[0] += u[1] * v[2] - u[2] * v[1];
    n[1] += u[2] * v[0] - u[0] * v[2];
    n[2] += u[0] * v[1] - u[1] * v[0];
  };
  if (!tris.empty()) {
    for (const geom::Triangle &t : tris) {
      const litestl::math::double3 a = rel(t[0]);
      const litestl::math::double3 b = rel(t[1]), c = rel(t[2]);
      add(litestl::math::double3(b[0] - a[0], b[1] - a[1], b[2] - a[2]),
          litestl::math::double3(c[0] - a[0], c[1] - a[1], c[2] - a[2]));
    }
  }
  else {
    for (size_t l = 0; l + 1 < off.size(); l++) {
      const uint32_t lo = off[l], hi = std::min(off[l + 1], loop_end);
      for (uint32_t i = lo; i < hi; i++) {
        add(rel(i), rel(i + 1 < hi ? i + 1 : lo));
      }
    }
  }
  for (int a = 0; a < 3; a++) {
    h.normal[a] = 0.5 * n[a];
  }
  return h;
}
uint32_t padded(uint32_t bytes)
{
  return (bytes + 15u) & ~15u;
}
template <geom::CoordType C> uint32_t padded_bytes(const TessSlot &s)
{
  return s.page == NONE ? 0 : padded(entry_bytes<C>(s.corners, s.tris, s.loops));
}

/* An entry made but not yet placed: its slot (page NONE) and where its bytes
 * are in a staging blob. */
struct Staged {
  TessSlot slot;
  uint32_t at = 0;
  bool entry = false; /* false: the row has no entry (dead) */
};

template <geom::CoordType C> TessFaceStatus status_of(const Complex<C> &k, FaceRef f, const FacePoints<C> &fp)
{
  if (!k.faces.template get<".f.surface">()[f.i].none()) {
    return TessFaceStatus::Surfaced;
  }
  /* the test Skeleton::interior uses for a curved edge */
  const auto &cv = k.edges.template get<".e.curve">();
  const uint32_t n = fp.loop_end();
  for (uint32_t i = 0; i < n; i++) {
    if (i == 0 || fp.owner[i] != fp.owner[i - 1]) {
      if (!cv[k.edge_of(CoedgeRef(fp.owner[i])).i].none()) {
        return TessFaceStatus::Curved;
      }
    }
  }
  return TessFaceStatus::Ok;
}

/* Face f's entry, appended to @p blob (padded with zeros to 16 bytes). */
template <geom::CoordType C>
void stage(const Complex<C> &k, uint32_t f, Skeleton<C> &sk, FaceTess<C> &tess, util::Vector<uint8_t> &blob, Staged &out)
{
  out = Staged();
  if (!k.faces.live(f)) {
    return;
  }
  const TessStatus r = tess.build(k, FaceRef(f), sk);
  const FacePoints<C> &fp = tess.points();
  TessSlot &s = out.slot;
  s.corners = uint32_t(fp.pts.size());
  s.loops = uint32_t(fp.off.size()) - 1;
  s.tris = uint32_t(tess.triangles().size());
  s.reason = uint8_t(r);
  s.status = uint8_t(r != TessStatus::Ok ? TessFaceStatus::NoTess : status_of<C>(k, FaceRef(f), fp));
  out.entry = true;
  out.at = uint32_t(blob.size());
  const uint32_t bytes = entry_bytes<C>(s.corners, s.tris, s.loops);
  blob.resize(size_t(out.at) + padded(bytes)); /* zeros */
  uint8_t *p = blob.data() + out.at;
  const auto put = [&](const void *src, size_t n) {
    if (n) {
      memcpy(p, src, n);
    }
    p += n;
  };
  const EntryHead<C> head = make_head<C>(std::span<const geom::Point<C>>(fp.pts.data(), fp.pts.size()), fp.loop_end(),
                                         std::span<const uint32_t>(fp.off.data(), fp.off.size()), tess.triangles());
  put(&head, sizeof(head));
  put(fp.pts.data(), s.corners * sizeof(geom::Point<C>));
  put(tess.triangles().data(), s.tris * sizeof(geom::Triangle));
  put(fp.owner.data(), s.corners * sizeof(uint32_t));
  put(fp.off.data(), (size_t(s.loops) + 1) * sizeof(uint32_t));
}

/* sorted, without repeats */
util::Vector<uint32_t> unique_rows(std::span<const uint32_t> faces)
{
  util::Vector<uint32_t> fs;
  for (const uint32_t f : faces) {
    fs.append(f);
  }
  std::sort(fs.begin(), fs.end());
  int n = 0;
  for (int i = 0; i < int(fs.size()); i++) {
    if (n == 0 || fs[n - 1] != fs[i]) {
      fs[n++] = fs[i];
    }
  }
  fs.resize(size_t(n));
  return fs;
}

} // namespace

template <geom::CoordType C> TessFace<C> TessCache<C>::face(uint32_t f) const
{
  TessFace<C> out;
  if (f >= rows_) {
    return out;
  }
  const TessSlot &s = slot_ref(f);
  out.status = TessFaceStatus(s.status);
  out.reason = TessStatus(s.reason);
  out.generation = s.generation;
  if (s.page == NONE) {
    return out;
  }
  const uint8_t *p = pages_[s.page].data() + s.offset;
  EntryHead<C> head;
  memcpy(&head, p, sizeof(head));
  out.normal = litestl::math::double3(head.normal[0], head.normal[1], head.normal[2]);
  out.box_min = head.lo;
  out.box_max = head.hi;
  p += sizeof(head);
  out.pts = std::span<const Point>(reinterpret_cast<const Point *>(p), s.corners);
  p += s.corners * sizeof(Point);
  out.tris = std::span<const geom::Triangle>(reinterpret_cast<const geom::Triangle *>(p), s.tris);
  p += s.tris * sizeof(geom::Triangle);
  out.coedges = std::span<const uint32_t>(reinterpret_cast<const uint32_t *>(p), s.corners);
  p += s.corners * sizeof(uint32_t);
  out.loop_off = std::span<const uint32_t>(reinterpret_cast<const uint32_t *>(p), size_t(s.loops) + 1);
  return out;
}

template <geom::CoordType C> TessSlot &TessCache<C>::slot_mut(uint32_t f)
{
  util::RcBuffer<TessSlot> &b = slot_pages_[f / kSlotsPerPage];
  if (!b.unique()) {
    b = util::RcBuffer<TessSlot>::copy_of(b.data(), b.capacity(), b.capacity());
  }
  return b.data()[f % kSlotsPerPage];
}

template <geom::CoordType C> void TessCache<C>::ensure_rows(uint32_t n)
{
  /* slots at or beyond rows_ are default ones: pages are filled when made,
   * and the table never shrinks between builds */
  const auto make = [](const util::RcBuffer<TessSlot> &from, uint32_t slots) {
    const uint32_t had = from.capacity();
    util::RcBuffer<TessSlot> b = util::RcBuffer<TessSlot>::copy_of(from.data(), had, slots);
    std::fill(b.data() + had, b.data() + slots, TessSlot());
    return b;
  };
  const uint32_t first = slot_pages_.size() ? slot_pages_[0].capacity() : 0;
  if (n > first && first < kSlotsPerPage) {
    /* the first page grows, up to a full one; copies keep the old buffer */
    const uint32_t slots = std::bit_ceil(std::clamp(n, kFirstSlots, kSlotsPerPage));
    if (first == 0) {
      slot_pages_.append(make(util::RcBuffer<TessSlot>(), slots));
    }
    else {
      slot_pages_[0] = make(slot_pages_[0], slots);
    }
  }
  while (uint64_t(slot_pages_.size()) * kSlotsPerPage < n) { /* only once the first page is full-sized */
    slot_pages_.append(make(util::RcBuffer<TessSlot>(), kSlotsPerPage));
  }
  rows_ = std::max(rows_, n);
}

template <geom::CoordType C> uint8_t *TessCache<C>::page_mut(uint32_t p)
{
  util::RcBuffer<uint8_t> &b = pages_[p];
  if (!b.unique()) {
    b = util::RcBuffer<uint8_t>::copy_of(b.data(), page_used_[p], b.capacity());
  }
  return b.data();
}

template <geom::CoordType C> uint32_t TessCache<C>::alloc(uint32_t bytes, uint32_t &offset)
{
  if (bytes > kPageBytes) { /* a page of its own; the tail stays */
    pages_.append(util::RcBuffer<uint8_t>::make(bytes));
    page_used_.append(bytes);
    offset = 0;
    return uint32_t(pages_.size()) - 1;
  }
  if (tail_ == NONE || page_used_[tail_] + bytes > pages_[tail_].capacity()) {
    const uint32_t next = uint32_t(std::clamp(shared_, uint64_t(kFirstPageBytes), uint64_t(kPageBytes)));
    const uint32_t size = std::max(next, bytes); /* an entry that doesn't fit: a page of its size */
    pages_.append(util::RcBuffer<uint8_t>::make(size));
    shared_ += size;
    page_used_.append(0);
    tail_ = uint32_t(pages_.size()) - 1;
  }
  offset = page_used_[tail_];
  page_used_[tail_] += bytes;
  return tail_;
}

template <geom::CoordType C> void TessCache<C>::clear_storage()
{
  pages_.clear();
  page_used_.clear();
  tail_ = NONE;
  shared_ = 0;
  slot_pages_.clear();
  rows_ = 0;
  live_ = dead_ = 0;
}

template <geom::CoordType C> void TessCache<C>::build(const Complex<C> &k)
{
  keys_.reset();
  (void)tess_stamps(k); /* first, on this thread: version() writes mutable fields */
  Skeleton<C> sk(k);
  warm_faces(k, sk, {}, true); /* then threads only read it */
  build_from(k, sk);
}

template <geom::CoordType C> void TessCache<C>::build_from(const Complex<C> &k, Skeleton<C> &sk)
{
  clear_storage();
  stamps_ = tess_stamps(k);
  built_ = true;
  const uint64_t g = gen_ + 1;
  const int F = int(k.faces.capacity());
  const int nchunks = (F + kFaceChunk - 1) / kFaceChunk;
  util::Vector<util::Vector<uint8_t>> blobs;
  util::Vector<Staged> staged;
  blobs.resize(size_t(nchunks));
  staged.resize(size_t(F));
  /* pulled, as one face can take as long as hundreds of others */
  for_each_pulled(nchunks, [&](int ci) {
    FaceTess<C> tess;
    for (int f = ci * kFaceChunk; f < std::min((ci + 1) * kFaceChunk, F); f++) {
      stage<C>(k, uint32_t(f), sk, tess, blobs[ci], staged[f]);
    }
  });
  /* placed in row order on this thread, then copied in parallel */
  ensure_rows(uint32_t(F));
  for (int f = 0; f < F; f++) {
    Staged &st = staged[f];
    if (!st.entry) {
      continue;
    }
    const uint32_t bytes = padded(entry_bytes<C>(st.slot.corners, st.slot.tris, st.slot.loops));
    st.slot.page = alloc(bytes, st.slot.offset);
    st.slot.generation = st.slot.born = g;
    live_ += bytes;
    slot_mut(uint32_t(f)) = st.slot;
  }
  util::Vector<uint8_t *> base;
  for (uint32_t p = 0; p < page_count(); p++) {
    base.append(pages_[p].data()); /* new pages: unique */
  }
  task::parallel_for_chunks(util::IndexRange(0, F), kFaceChunk, [&](int ci, util::IndexRange r) {
    for (const int f : r) {
      const Staged &st = staged[f];
      if (st.entry) {
        memcpy(base[st.slot.page] + st.slot.offset, blobs[ci].data() + st.at,
               padded(entry_bytes<C>(st.slot.corners, st.slot.tris, st.slot.loops)));
      }
    }
  });
  gen_ = rebuilt_at_ = g;
}

template <geom::CoordType C> TessUpdate TessCache<C>::update(const Complex<C> &k, std::span<const uint32_t> faces)
{
  if (!built_) {
    build(k);
    TessUpdate rep;
    rep.full = true;
    return rep;
  }
  const util::Vector<uint32_t> fs = unique_rows(faces);
  return update_rows(k, std::span<const uint32_t>(fs.data(), fs.size()));
}

template <geom::CoordType C>
TessUpdate TessCache<C>::update_from(const Complex<C> &k, std::span<const uint32_t> fs, Skeleton<C> &sk)
{
  TessUpdate rep;
  const int n = int(fs.size());
  rep.triangulated = uint32_t(n);
  stamps_ = tess_stamps(k);
  ensure_rows(k.faces.capacity());
  util::Vector<util::Vector<uint8_t>> blobs;
  util::Vector<Staged> staged;
  blobs.resize(size_t((n + kUpdateChunk - 1) / kUpdateChunk));
  staged.resize(size_t(n));
  task::parallel_for_chunks(util::IndexRange(0, n), kUpdateChunk, [&](int ci, util::IndexRange r) {
    FaceTess<C> tess;
    for (const int i : r) {
      stage<C>(k, fs[i], sk, tess, blobs[ci], staged[i]);
    }
  });
  /* applied in row order on this thread */
  const uint64_t g = gen_ + 1;
  for (int i = 0; i < n; i++) {
    const uint32_t f = fs[i];
    if (f >= rows_) {
      continue; /* beyond the table and the faces' capacity: no entry before or after */
    }
    const Staged &st = staged[i];
    const TessSlot old = slot_ref(f);
    const uint8_t *src = blobs[i / kUpdateChunk].data() + st.at;
    const uint32_t new_bytes = st.entry ? entry_bytes<C>(st.slot.corners, st.slot.tris, st.slot.loops) : 0;
    const bool had = old.page != NONE;
    if (had == st.entry && old.status == st.slot.status && old.reason == st.slot.reason &&
        old.corners == st.slot.corners && old.tris == st.slot.tris && old.loops == st.slot.loops &&
        (!had || memcmp(pages_[old.page].data() + old.offset, src, new_bytes) == 0))
    {
      continue; /* unchanged: untouched, and keeps its generation */
    }
    const uint32_t old_pad = padded_bytes<C>(old), new_pad = padded(new_bytes);
    TessSlot s = st.slot;
    s.generation = g;
    s.born = had ? old.born : g;
    if (!st.entry) {
      s = TessSlot();
      s.generation = g;
      dead_ += old_pad;
    }
    else if (had && new_pad <= old_pad) { /* fits where it was */
      s.page = old.page;
      s.offset = old.offset;
      dead_ += old_pad - new_pad;
    }
    else { /* moves to the end */
      s.page = alloc(new_pad, s.offset);
      dead_ += old_pad;
    }
    live_ = live_ - old_pad + new_pad;
    if (st.entry) {
      memcpy(page_mut(s.page) + s.offset, src, new_pad);
    }
    slot_mut(f) = s;
    rep.changed.append(f);
  }
  if (rep.changed.size()) {
    gen_ = g;
  }
  if (dead_ > live_ && dead_ >= std::clamp(4 * live_, kCompactMin, kCompactMax)) {
    compact();
    rep.compacted = true;
  }
  return rep;
}

template <geom::CoordType C> void TessCache<C>::compact()
{
  util::Vector<util::RcBuffer<uint8_t>> old = std::move(pages_);
  pages_ = util::Vector<util::RcBuffer<uint8_t>>();
  page_used_.clear();
  tail_ = NONE;
  shared_ = 0;
  live_ = dead_ = 0;
  for (uint32_t f = 0; f < rows_; f++) {
    const TessSlot &s = slot_ref(f);
    if (s.page == NONE) {
      continue;
    }
    const uint32_t bytes = padded_bytes<C>(s);
    uint32_t offset = 0;
    const uint32_t page = alloc(bytes, offset);
    memcpy(pages_[page].data() + offset, old[s.page].data() + s.offset, bytes); /* new pages: unique */
    TessSlot &w = slot_mut(f);
    w.page = page;
    w.offset = offset;
    live_ += bytes;
  }
  gen_++;
  rebuilt_at_ = gen_;
}

template <geom::CoordType C> TessChanges TessCache<C>::changed_since(uint64_t since) const
{
  TessChanges out;
  out.generation = gen_;
  if (!built_ || since < rebuilt_at_ || since > gen_) {
    out.all = true;
    return out;
  }
  for (uint32_t f = 0; f < rows_; f++) {
    const TessSlot &s = slot_ref(f);
    if (s.generation <= since) {
      continue;
    }
    if (s.page == NONE) {
      out.deleted.append(f);
    }
    else if (s.born > since) {
      out.added.append(f);
    }
    else {
      out.changed.append(f);
    }
  }
  return out;
}

template <geom::CoordType C> void TessCache<C>::drop()
{
  keys_.reset();
  clear_storage();
  built_ = false;
  stamps_ = TessStamps{};
  gen_++;
  rebuilt_at_ = gen_;
}

template <geom::CoordType C> void TessCache<C>::numbering(TessNumbering &out) const
{
  out.tri_off.clear();
  out.corner_off.clear();
  uint32_t t = 0, c = 0;
  out.tri_off.append(0);
  out.corner_off.append(0);
  for (uint32_t f = 0; f < rows_; f++) {
    const TessSlot &s = slot_ref(f);
    if (s.page != NONE) {
      t += s.tris;
      c += s.corners;
    }
    out.tri_off.append(t);
    out.corner_off.append(c);
  }
}

template <geom::CoordType C> bool TessCache<C>::same_as(const TessCache &o) const
{
  if (built_ != o.built_ || stamps_ != o.stamps_ || gen_ != o.gen_ || rebuilt_at_ != o.rebuilt_at_ ||
      rows_ != o.rows_ || live_ != o.live_ || dead_ != o.dead_ || tail_ != o.tail_ || pages_.size() != o.pages_.size())
  {
    return false;
  }
  for (uint32_t p = 0; p < page_count(); p++) {
    if (page_used_[p] != o.page_used_[p]) {
      return false;
    }
  }
  for (uint32_t f = 0; f < rows_; f++) {
    const TessSlot &a = slot_ref(f), &b = o.slot_ref(f);
    if (memcmp(&a, &b, sizeof(TessSlot)) != 0) {
      return false;
    }
    if (a.page != NONE &&
        memcmp(pages_[a.page].data() + a.offset, o.pages_[b.page].data() + b.offset, padded_bytes<C>(a)) != 0)
    {
      return false;
    }
  }
  return true;
}

template <geom::CoordType C> bool TessCache<C>::same_entries(const TessCache &o) const
{
  for (uint32_t f = 0; f < std::max(rows_, o.rows_); f++) {
    const TessSlot a = slot(f), b = o.slot(f);
    if ((a.page == NONE) != (b.page == NONE) || a.status != b.status || a.reason != b.reason ||
        a.corners != b.corners || a.tris != b.tris || a.loops != b.loops)
    {
      return false;
    }
    if (a.page != NONE && memcmp(pages_[a.page].data() + a.offset, o.pages_[b.page].data() + b.offset,
                                 entry_bytes<C>(a.corners, a.tris, a.loops)) != 0)
    {
      return false;
    }
  }
  return true;
}

/* refresh, update_rows, warm_faces, edge_keys and forget_keys are defined and
 * instantiated member by member in tess_refresh.cc. A class instantiation here
 * still names them, which MSVC reports as C4661; the class must be instantiated
 * whole because tess_cache.h declares it extern, inline members included. */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4661)
#endif
template class TessCache<double>;
template class TessCache<float>;
template class TessCache<geom::Lattice>;
#ifdef _MSC_VER
#pragma warning(pop)
#endif

} // namespace ubertopo::topo
