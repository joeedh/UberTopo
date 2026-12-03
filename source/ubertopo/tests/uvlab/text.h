#pragma once

/* Text output helpers for uvlab: an append buffer with printf and HTML
 * escaping, directory creation, and path slugs. */

#include <cstdarg>
#include <cstdio>
#include <string_view>

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace ubertopo::test::uvlab {

namespace util = litestl::util;

/** An append-only text buffer. */
struct Text {
  util::Vector<char> &b;

  Text &operator<<(std::string_view s)
  {
    for (const char c : s) {
      b.append(c);
    }
    return *this;
  }
  Text &operator<<(const char *s)
  {
    return *this << std::string_view(s ? s : "");
  }
  Text &operator<<(const util::string &s)
  {
    return *this << std::string_view(s);
  }
  Text &f(const char *fmt, ...)
  {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
      *this << std::string_view(buf, size_t(n < int(sizeof(buf)) ? n : int(sizeof(buf)) - 1));
    }
    return *this;
  }
  /** @p s escaped for HTML text and attribute values. */
  Text &esc(std::string_view s)
  {
    for (const char c : s) {
      switch (c) {
        case '&': *this << "&amp;"; break;
        case '<': *this << "&lt;"; break;
        case '>': *this << "&gt;"; break;
        case '"': *this << "&quot;"; break;
        case '\'': *this << "&#39;"; break;
        default: b.append(c);
      }
    }
    return *this;
  }
};

inline util::string to_string(std::string_view v)
{
  util::string s;
  for (const char c : v) {
    s += c;
  }
  return s;
}

/** Creates @p path and its parents ('/' or '\\' separated). */
inline bool make_dirs(std::string_view path)
{
  util::string cur;
  for (size_t i = 0; i < path.size(); i++) {
    const char c = path[i];
    cur += c;
    const bool sep = c == '/' || c == '\\';
    if ((sep && i > 0 && path[i - 1] != ':') || i + 1 == path.size()) {
#ifdef _WIN32
      _mkdir(cur.c_str());
#else
      mkdir(cur.c_str(), 0777);
#endif
    }
  }
  /* whether it exists now: try to open a file in it */
  util::string probe = cur;
  probe += "/.uvlab_probe";
  FILE *f = nullptr;
#ifdef _MSC_VER
  if (fopen_s(&f, probe.c_str(), "wb") != 0) {
    f = nullptr;
  }
#else
  f = fopen(probe.c_str(), "wb");
#endif
  if (!f) {
    return false;
  }
  fclose(f);
  remove(probe.c_str());
  return true;
}

/** @p s with every byte other than [A-Za-z0-9.-] replaced by '_'. */
inline util::string slug(std::string_view s)
{
  util::string o;
  for (const char c : s) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
    o += ok ? c : '_';
  }
  return o;
}

} // namespace ubertopo::test::uvlab
