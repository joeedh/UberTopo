// Positive control for uv_role_domain: each role on its own domain compiles.
#include "ubertopo/uv/layout.h"
using namespace ubertopo;
int main()
{
  topo::Complex<double> k;
  return uv::ensure<"coord">(k.coedges, "main") != nullptr && uv::ensure<"seam">(k.edges, "main") != nullptr &&
         uv::ensure<"chart">(k.faces, "main") != nullptr;
}
