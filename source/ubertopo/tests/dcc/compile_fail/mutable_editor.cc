/* Must not compile: the block's editor is private. */
#include "ubertopo/dcc/complex_block.h"

ubertopo::topo::Editor<double> &grab(ubertopo::dcc::ComplexBlock<double> &b)
{
  return b.ed;
}
