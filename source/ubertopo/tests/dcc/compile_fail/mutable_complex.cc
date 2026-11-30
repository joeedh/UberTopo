/* Must not compile: the held complex is private. */
#include "ubertopo/dcc/complex_block.h"

ubertopo::topo::Complex<double> &grab(ubertopo::dcc::ComplexBlock<double> &b)
{
  return b.k;
}
