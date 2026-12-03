// A UV role used on a domain it doesn't live on must not compile: coord lives
// on coedges, not edges.
#include "ubertopo/uv/layout.h"
using namespace ubertopo;
int main()
{
  topo::Complex<double> k;
  return uv::ensure<"coord">(k.edges, "main") != nullptr;
}
