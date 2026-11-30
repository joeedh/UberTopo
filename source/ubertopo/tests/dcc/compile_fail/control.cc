/* Must compile: the const views a host gets from a ComplexBlock (the other
 * snippets in this directory must not). */
#include "ubertopo/dcc/complex_block.h"

uint64_t view(const ubertopo::dcc::ComplexBlock<double> &b)
{
  const ubertopo::topo::Complex<double> &k = b.complex();
  return k.version() + b.editor().depth() + b.journal_cell().last_issued;
}
