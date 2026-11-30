/* Must not compile: complex() is a const view. */
#include "ubertopo/dcc/complex_block.h"

ubertopo::topo::Complex<double> &grab(ubertopo::dcc::ComplexBlock<double> &b)
{
  return b.complex();
}
