#pragma once

/* Editor<C>::intern_geom, which editor.h includes at its end: a template over
 * the definition's type, so callers need its body. */

#include <utility>

#include "litestl/io/bytes.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::topo {

template <geom::CoordType C>
template <typename T>
EditCode Editor<C>::intern_geom(const curves::KindOps &kind, const T &def, litestl::attr::PoolRef *out)
{
  litestl::attr::WriteScope write_scope(guard_);
  namespace attr = litestl::attr;
  rep_ = EditReport{};
  auto fail = [&](EditCode c, const char *d) {
    rep_.code = c;
    rep_.detail = d;
    return c;
  };
  if (k_.frozen()) {
    return fail(EditCode::Frozen, nullptr);
  }
  using P = attr::InternPool<T>;
  const uint32_t pool = curves::pool_id(kind);
  if (pool == 0 || pool > k_.geom.pool_count() || k_.geom.pool_any(pool).class_tag() != P::static_tag()) {
    return fail(EditCode::BadArgument, "the definition's type is not the kind's");
  }
  bool inner_ok = true;
  attr::PoolTraits<T>::for_each_ref(def, [&](attr::PoolRef r) {
    attr::RefSite site;
    site.kind = attr::RefSite::Inner;
    site.a = pool;
    if (!attr::well_formed(r) || (!r.none() && (!k_.geom.live(r) || !accept_geom_ref(k_.geom, site, r)))) {
      inner_ok = false;
    }
  });
  if (!inner_ok) {
    return fail(EditCode::BadArgument, "an inner ref is dead or of a kind the holder refuses");
  }
  litestl::io::ByteWriter w;
  def.write(w);
  litestl::io::ByteReader r(w.data(), w.size());
  T v;
  if (!T::read(r, v, attr::PoolReadLimits{})) { /* every kind's read re-runs make: canonical and valid */
    return fail(EditCode::BadArgument, "the definition is not canonical or not valid");
  }
  const attr::PoolRef ref = k_.geom.template intern<P>(pool, std::move(v));
  const bool builds = kind.as_surface()                    ? bool(curves::surface(k_.geom, ref))
                      : curves::curve_dim(k_.geom, ref) == 3 ? bool(curves::curve3(k_.geom, ref))
                                                             : bool(curves::curve2(k_.geom, ref));
  if (!builds) {
    /* the entry stays until the next collect; nothing references it */
    return fail(EditCode::BadArgument, "the definition's evaluator does not build");
  }
  if (out) {
    *out = ref;
  }
  return EditCode::Ok;
}

} // namespace ubertopo::topo
