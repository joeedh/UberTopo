/* The tests' small JSON reader and writer (tests/support/json.h), which the
 * .blend mesh reader and uvlab use: values of every kind, escapes and
 * surrogate pairs, number edge cases (blendex writes NaN as the string
 * "NaN"), nesting, malformed input with its error offset, and a writer
 * round trip. */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "support/json.h"
#include "ut_test.h"

using namespace ubertopo::test;
namespace util = litestl::util;

namespace {

void test_values()
{
  json::Doc d;
  const char *text = R"({"a": 1, "b": [true, false, null, -2.5e3, "x"], "c": {"d": {}}, "e": [], "a": 2})";
  UT_CHECK(d.parse(text));
  const json::Ref r = d.root();
  UT_CHECK(r.is_object() && r.size() == 5);
  UT_CHECK(r.get("a").number_or(0) == 1.0); /* the first member of a repeated key */
  const json::Ref b = r.get("b");
  UT_CHECK(b.is_array() && b.size() == 5);
  UT_CHECK(b.at(0).boolean() == true && b.at(1).boolean(true) == false);
  UT_CHECK(b.at(2).is_null() && b.at(2).valid());
  UT_CHECK(b.at(3).number_or(0) == -2500.0);
  UT_CHECK(b.at(4).str() == "x");
  UT_CHECK(!b.at(5).valid() && b.at(5).is_null());
  UT_CHECK(r.get("c").get("d").is_object() && r.get("c").get("d").size() == 0);
  UT_CHECK(r.get("e").is_array() && r.get("e").size() == 0 && !r.get("e").first().valid());
  UT_CHECK(!r.get("missing").valid() && r.get("missing").str().empty());
  /* order of members and their keys */
  const char *keys[] = {"a", "b", "c", "e", "a"};
  int i = 0;
  for (json::Ref m = r.first(); m.valid(); m = m.next(), i++) {
    UT_CHECK(i < 5 && m.key() == keys[i]);
  }
  UT_CHECK(i == 5);
}

void test_strings()
{
  json::Doc d;
  UT_CHECK(d.parse(R"(["a\"b\\c\/d\b\f\n\r\t", "é中", "😀", ""])"));
  const json::Ref r = d.root();
  UT_CHECK(r.at(0).str() == std::string_view("a\"b\\c/d\b\f\n\r\t"));
  UT_CHECK(r.at(1).str() == std::string_view("\xc3\xa9\xe4\xb8\xad"));
  UT_CHECK(r.at(2).str() == std::string_view("\xf0\x9f\x98\x80"));
  UT_CHECK(r.at(3).is_string() && r.at(3).str().empty());
  /* a lone surrogate and a control character are errors */
  UT_CHECK(!d.parse(R"(["\ud83d"])"));
  UT_CHECK(!d.parse("[\"a\x01\"]"));
  UT_CHECK(!d.parse(R"(["\x"])"));
}

void test_numbers()
{
  json::Doc d;
  UT_CHECK(d.parse(R"([0, -0, 1e308, 1e400, 5e-324, 1e-400, 0.1, 123456789012345678, "NaN", "Infinity", "-Infinity", "nope"])"));
  const json::Ref r = d.root();
  UT_CHECK(r.at(0).number_or(1) == 0.0);
  UT_CHECK(r.at(1).number_or(1) == 0.0 && std::signbit(r.at(1).number_or(1)));
  UT_CHECK(r.at(2).number_or(0) == 1e308);
  UT_CHECK(std::isinf(r.at(3).number_or(0))); /* out of range: strtod's inf */
  UT_CHECK(r.at(4).number_or(0) == 5e-324);
  UT_CHECK(r.at(5).number_or(1) == 0.0);
  UT_CHECK(r.at(6).number_or(0) == 0.1);
  UT_CHECK(r.at(7).number_or(0) == 123456789012345678.0);
  UT_CHECK(std::isnan(r.at(8).number_or(0)));
  UT_CHECK(r.at(9).number_or(0) == INFINITY && r.at(10).number_or(0) == -INFINITY);
  UT_CHECK(r.at(11).number_or(7) == 7.0);
  const char *bad[] = {"[01]", "[1.]", "[.5]", "[-]", "[1e]", "[+1]", "[NaN]", "[0x10]"};
  for (const char *b : bad) {
    UT_CHECK(!d.parse(b));
  }
}

void test_errors()
{
  json::Doc d;
  json::ParseError e;
  UT_CHECK(!d.parse("", &e));
  UT_CHECK(!d.parse("{\"a\": 1,}", &e));
  UT_CHECK(!d.parse("[1, 2", &e));
  UT_CHECK(!d.parse("{\"a\" 1}", &e));
  UT_CHECK(!d.parse("[1] x", &e) && e.what != nullptr);
  UT_CHECK(!d.parse("[tru]", &e));
  UT_CHECK(!d.parse("{1: 2}", &e));
  UT_CHECK(!d.parse("[1,\n 2,\n ]", &e) && e.offset >= 7);
  /* nesting is bounded rather than recursing without limit */
  util::Vector<char> deep;
  for (int i = 0; i < 100000; i++) {
    deep.append('[');
  }
  UT_CHECK(!d.parse(std::string_view(deep.data(), size_t(deep.size())), &e));
  /* after a failure the Doc parses again */
  UT_CHECK(d.parse(" \t\r\n[1]\n") && d.root().at(0).number_or(0) == 1.0);
}

void test_writer()
{
  util::Vector<char> out;
  json::Writer w(out);
  w.begin_object();
  w.field("pi", 3.141592653589793);
  w.field("tiny", 5e-324);
  w.field("nan", NAN);
  w.field("inf", -INFINITY);
  w.field_int("big", int64_t(1) << 53);
  w.field_bool("t", true);
  w.field_str("s", "q\"\\\n\x01");
  w.field_cstr("none", nullptr);
  w.key("arr");
  w.begin_array(true);
  w.number(1);
  w.number(0.1);
  w.end_array();
  w.key("objs");
  w.begin_array();
  w.begin_object(true);
  w.field_int("x", 1);
  w.end_object();
  w.end_array();
  w.end_object();
  w.finish();
  json::Doc d;
  json::ParseError e;
  const bool ok = d.parse(std::string_view(out.data(), size_t(out.size())), &e);
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "%.*s\nerror at %zu: %s\n", int(out.size()), out.data(), e.offset, e.what);
    return;
  }
  const json::Ref r = d.root();
  UT_CHECK(r.get("pi").number_or(0) == 3.141592653589793); /* shortest round trip */
  UT_CHECK(r.get("tiny").number_or(0) == 5e-324);
  UT_CHECK(std::isnan(r.get("nan").number_or(0)) && r.get("nan").is_string());
  UT_CHECK(r.get("inf").number_or(0) == -INFINITY);
  UT_CHECK(r.get("big").number_or(0) == 9007199254740992.0);
  UT_CHECK(r.get("t").boolean());
  UT_CHECK(r.get("s").str() == std::string_view("q\"\\\n\x01"));
  UT_CHECK(r.get("none").is_null() && r.get("none").valid());
  UT_CHECK(r.get("arr").size() == 2 && r.get("arr").at(1).number_or(0) == 0.1);
  UT_CHECK(r.get("objs").at(0).get("x").number_or(0) == 1.0);
}

} // namespace

int main()
{
  test_values();
  test_strings();
  test_numbers();
  test_errors();
  test_writer();
  return ut_test_end();
}
