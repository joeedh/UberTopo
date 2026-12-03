/* ut_uvlab: the UV runner's command line (lab.h; usage: ut_uvlab --help). */

#include <cstdio>
#include <cstring>

#include "lab.h"

int main(int argc, char **argv)
{
  using namespace ubertopo::test::uvlab;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
      usage();
      return 0;
    }
  }
  Options o;
  litestl::util::string err;
  if (!parse_args(argc, argv, o, err)) {
    fprintf(stderr, "ut_uvlab: %s\n", err.c_str());
    usage();
    return 2;
  }
  return run_lab(o);
}
