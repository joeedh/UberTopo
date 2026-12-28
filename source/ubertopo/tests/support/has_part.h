#pragma once

#include <cstdio>
#include <string>

namespace ubertopo::test {

/** Whether @p text has @p part in it. Prints both if not. For messages of errors. */
inline bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}

} // namespace ubertopo::test
