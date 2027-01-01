#include "ubertopo/ops/chamfer/corner_fill.h"

#include <algorithm>

namespace ubertopo::ops::corner_detail {

namespace {

/** Appends points, leaving out one that follows itself. */
template <int N> void put(Vector<int, N> &to, int point)
{
  if (to.isEmpty() || to.last() != point) {
    to.append(point);
  }
}
template <int N, int M> void put(Vector<int, N> &to, const Vector<int, M> &from)
{
  for (const int p : from) {
    put(to, p);
  }
}

template <int N> bool equal(const Vector<int, N> &a, const Vector<int, N> &b)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

uint64_t mix(uint64_t h, int v)
{
  h = (h ^ uint32_t(v)) * 0x9E3779B97F4A7C15ull;
  return h ^ h >> 29;
}

} // namespace

int Tested::chain(const Chain &c)
{
  uint64_t h = mix(mix(1, c.in), c.out);
  for (const int p : c.pts) {
    h = mix(h, p);
  }
  const int *known = hashed_.lookup_ptr(h);
  const int last = known ? *known : -1;
  for (int i = last; i >= 0; i = same_hash_[i]) {
    if (chains_[i] == c) {
      return i;
    }
  }
  const int id = int(chains_.size());
  chains_.append(c);
  same_hash_.append(last);
  hashed_.add_overwrite(h, id);
  alone_.append(-2);
  first_.append(-1);
  return id;
}

int Tested::make(const Vector<int> &chains)
{
  std::unique_ptr<Shape> s = std::make_unique<Shape>();
  s->chains = chains;
  const int in = chains_[chains[0]].in;
  s->region.plane = in >= 0 ? ring_.planes[in].plane : ends_[-1 - in].plane;
  for (const int c : chains) {
    if (chains_[c].in >= 0) {
      s->region.members.append(chains_[c].in);
      s->region.plane.rim = s->region.plane.rim && ring_.planes[chains_[c].in].plane.rim;
    }
    s->region.chains.append(chains_[c]);
  }
  s->outline = std::make_unique<Outline>(ring_, points_, s->region);
  if (!s->outline->simple()) {
    s->outline.reset();
  }
  shapes_.append(std::move(s));
  next_.append(-1);
  return int(shapes_.size()) - 1;
}

int Tested::region(int chain)
{
  if (alone_[chain] == -2) {
    Vector<int> one;
    one.append(chain);
    const int s = make(one);
    alone_[chain] = shapes_[s]->outline ? s : -1;
  }
  return alone_[chain];
}

int Tested::region(const Vector<int> &chains)
{
  if (chains.size() == 1) {
    return region(chains[0]);
  }
  int s = first_[chains[0]];
  while (s >= 0 && !std::equal(chains.begin(), chains.end(), shapes_[s]->chains.begin(), shapes_[s]->chains.end())) {
    s = next_[s];
  }
  if (s < 0) {
    s = make(chains);
    next_[s] = first_[chains[0]];
    first_[chains[0]] = s;
  }
  return shapes_[s]->outline ? s : -1;
}

bool Tested::meets(int a, int b)
{
  const uint64_t key = a < b ? uint64_t(a) << 32 | uint32_t(b) : uint64_t(b) << 32 | uint32_t(a);
  if (const bool *known = meets_.lookup_ptr(key)) {
    return *known;
  }
  const bool m = shapes_[a]->outline->meets(*shapes_[b]->outline);
  meets_.add(key, m);
  return m;
}

Filler::Filler(Tested &tested, const Meetings &meetings, const Ring &ring, const Loop &loop)
    : tested_(tested), meetings_(meetings), ring_(ring), loop_(loop), m_(int(loop.size()))
{
  parts_.resize(m_ * m_);
  made_.resize(m_ * m_);
  std::fill(made_.data(), made_.data() + made_.size(), false);
}

bool Filler::fits(int chain, const int *others, int count)
{
  if (!whole(tested_[chain])) {
    return true;
  }
  const int r = tested_.region(chain);
  if (r < 0) {
    return false;
  }
  for (int i = 0; i < count; i++) {
    if (whole(tested_[others[i]]) && tested_.meets(r, tested_.region(others[i]))) {
      return false;
    }
  }
  return true;
}

int Filler::chain(int corner, const Vector<int, 16> &pts, const int *others, int count)
{
  Chain c;
  c.in = loop_[(corner + 1) % m_];
  c.out = loop_[corner];
  c.pts = Vector<int, 8>();
  put(c.pts, pts);
  const int id = tested_.chain(c);
  return fits(id, others, count) ? id : -1;
}

const Vector<Filler::Part> &Filler::parts(int a, int width)
{
  const int slot = a * m_ + width;
  Vector<Part> &out = parts_[slot];
  if (made_[slot]) {
    return out;
  }
  made_[slot] = true;
  if (width == 1) {
    out.append(Part());
    return out;
  }
  const int b = (a + width) % m_;
  for (int w = 1; w < width; w++) {
    const int x = (a + w) % m_, at = meet(a, x, b);
    if (at < 0) {
      continue;
    }
    for (const Part &p : parts(a, w)) {
      for (const Part &q : parts(x, width - w)) {
        Part n;
        n.chains = p.chains;
        bool good = true;
        for (int i = 0; i < int(q.chains.size()) && good; i++) {
          good = fits(q.chains[i], p.chains.data(), int(p.chains.size()));
        }
        if (!good) {
          continue;
        }
        Vector<int, 16> pts;
        put(pts, q.at_a);
        put(pts, at);
        put(pts, p.at_b);
        for (const int c : q.chains) {
          n.chains.append(c);
        }
        const int c = chain(x, pts, n.chains.data(), int(n.chains.size()));
        if (c < 0) {
          continue;
        }
        n.chains = p.chains;
        n.chains.append(c);
        for (const int o : q.chains) {
          n.chains.append(o);
        }
        n.at_a = p.at_a;
        put(n.at_a, at);
        put(n.at_b, at);
        put(n.at_b, q.at_b);
        /* if points fall together, several triangulations can be the same */
        for (int i = 0; meetings_.merged() && i < int(out.size()) && good; i++) {
          good = !(equal(out[i].chains, n.chains) && equal(out[i].at_a, n.at_a) && equal(out[i].at_b, n.at_b));
        }
        if (good) {
          out.append(std::move(n));
        }
      }
    }
  }
  return out;
}

void Filler::plain(Vector<Filling> &out)
{
  for (const Part &p : parts(0, m_ - 1)) {
    Vector<int, 16> a, b;
    put(a, p.at_a);
    put(b, p.at_b);
    Filling f;
    f.chains.append(chain(0, a, p.chains.data(), int(p.chains.size())));
    if (f.chains[0] < 0) {
      continue;
    }
    for (const int c : p.chains) {
      f.chains.append(c);
    }
    const int last = chain(m_ - 1, b, f.chains.data(), int(f.chains.size()));
    if (last < 0) {
      continue;
    }
    f.chains.append(last);
    if (std::find(out.begin(), out.end(), f) == out.end()) {
      out.append(std::move(f));
    }
  }
}

void Filler::with_end(int end, Vector<Filling> &out)
{
  Walk w;
  w.end = end;
  w.out = &out;
  for (int first = 0; first + 2 < m_; first++) {
    w.corners.append(first);
    walk(w);
    w.corners.pop_back();
  }
}

/** Goes on from the last corner in the walk. */
void Filler::walk(Walk &w)
{
  const int t = w.corners.last(), first = w.corners[0], step = int(w.corners.size()) - 1;
  const int had = int(w.chains.size());
  for (int u = t + 1; u <= m_; u++) {
    const bool closes = u == m_;
    if (closes && w.corners.size() < 3) {
      break;
    }
    const int to = closes ? first : u;
    const int at = meetings_.of_end(w.end, plane(t), plane(to));
    if (at < 0) {
      continue;
    }
    for (const Part &p : parts(t, closes ? first + m_ - t : u - t)) {
      bool good = true;
      const auto take = [&](int chain, int owner) {
        w.chains.append(chain);
        w.owners.append(owner);
      };
      if (step > 0) {
        /* the corner is complete */
        Vector<int, 16> pts;
        put(pts, p.at_a);
        put(pts, at);
        put(pts, w.points.last());
        put(pts, w.parts.last()->at_b);
        const int c = chain(t, pts, w.chains.data(), had);
        good = c >= 0;
        take(c, t);
      }
      for (int i = 0; i < int(p.chains.size()) && good; i++) {
        good = fits(p.chains[i], w.chains.data(), int(w.chains.size()));
        take(p.chains[i], (t + 1 + i) % m_);
      }
      if (good) {
        w.parts.append(&p);
        w.points.append(at);
        if (closes) {
          close(w);
        }
        else {
          w.corners.append(u);
          walk(w);
          w.corners.pop_back();
        }
        w.parts.pop_back();
        w.points.pop_back();
      }
      w.chains.resize(had);
      w.owners.resize(had);
    }
  }
}

/** The walk is back at its first corner: this one and the end face are still missing. */
void Filler::close(Walk &w)
{
  Chain e;
  e.in = e.out = -1 - w.end;
  put(e.pts, w.points.last());
  for (int i = 0; i + 1 < int(w.points.size()); i++) {
    put(e.pts, w.points[i]);
  }
  while (e.pts.size() > 1 && e.pts.last() == e.pts[0]) {
    e.pts.pop_back();
  }
  if (e.pts.size() < 3) {
    return;
  }
  std::rotate(e.pts.data(), std::min_element(e.pts.data(), e.pts.data() + e.pts.size()), e.pts.data() + e.pts.size());

  Vector<int, 16> pts;
  put(pts, w.parts[0]->at_a);
  put(pts, w.points[0]);
  put(pts, w.points.last());
  put(pts, w.parts.last()->at_b);
  const int first = chain(w.corners[0], pts, w.chains.data(), int(w.chains.size()));
  if (first < 0) {
    return;
  }
  const int end = tested_.chain(e);
  if (!fits(end, w.chains.data(), int(w.chains.size())) || !fits(end, &first, 1)) {
    return;
  }
  Filling f;
  f.end = end;
  f.chains.resize(m_);
  f.chains[w.corners[0]] = first;
  for (int i = 0; i < int(w.chains.size()); i++) {
    f.chains[w.owners[i]] = w.chains[i];
  }
  if (std::find(w.out->begin(), w.out->end(), f) == w.out->end()) {
    w.out->append(std::move(f));
  }
}

} // namespace ubertopo::ops::corner_detail
