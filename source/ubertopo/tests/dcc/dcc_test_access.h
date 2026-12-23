#pragma once

/* Test-only backdoor into a ComplexBlock (plan 2026-11-30-datapath-undo
 * §3.3.8). Host code gets only const views of a held complex; tests that
 * simulate an outside write, or an uncommanded commit through the editor, use
 * these. Each returns a handle that holds the block's write guard open while
 * the test writes, so the write gets past the guard and the adapter's version
 * checks (the thing under test) still see it. Only tests include this header. */

#include "ubertopo/dcc/complex_block.h"

namespace ubertopo::dcc::test_access {

struct Access {
  template <geom::CoordType C> static topo::Complex<C> &complex(ComplexBlock<C> &b)
  {
    return b.k;
  }
  template <geom::CoordType C> static topo::Editor<C> &editor(ComplexBlock<C> &b)
  {
    return b.ed;
  }
  template <geom::CoordType C> static litestl::attr::WriteGuard &guard(ComplexBlock<C> &b)
  {
    return b.guard;
  }
  /** What the last repeated save kept, or null. */
  template <geom::CoordType C> static KeptStream *kept(const ComplexBlock<C> &b)
  {
    return b.kept.get();
  }
};

/** A mutable reference that holds a write scope open for its lifetime. */
template <typename T> class Opened {
public:
  Opened(T &ref, litestl::attr::WriteGuard &g) : scope_(&g), ref_(ref) {}
  Opened(const Opened &) = delete;
  Opened &operator=(const Opened &) = delete;
  T &operator*()
  {
    return ref_;
  }
  T *operator->()
  {
    return &ref_;
  }

private:
  litestl::attr::WriteScope scope_;
  T &ref_;
};

template <geom::CoordType C> Opened<topo::Complex<C>> mutable_complex(ComplexBlock<C> &b)
{
  return Opened<topo::Complex<C>>(Access::complex(b), Access::guard(b));
}
template <geom::CoordType C> Opened<topo::Editor<C>> mutable_editor(ComplexBlock<C> &b)
{
  return Opened<topo::Editor<C>>(Access::editor(b), Access::guard(b));
}

} // namespace ubertopo::dcc::test_access
