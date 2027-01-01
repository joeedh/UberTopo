#pragma once

/* A graph with one node body.implicit, for the tests of that op. */

#include "support/proc_graph_maker.h"

#include "ubertopo/shape/all_ops.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/implicit/implicit_ops.h"

#include <array>

namespace ubertopo::test {

using namespace ubertopo::proc;

inline const OpTable &product_table()
{
  static const OpTable table = [] {
    OpTable t;
    string why;
    if (!shape::add_all_ops(t, why)) {
      fprintf(stderr, "%s\n", why.c_str());
      exit(1);
    }
    return t;
  }();
  return table;
}

inline Value text_value(const std::string &s)
{
  Value v;
  v.type = kString;
  v.s = s.c_str();
  return v;
}

struct ImplicitNode {
  std::string text;
  int unit = 0;
  std::array<double, 3> low{-1, -1, -1}, high{1, 1, 1};
  double detail = 0.15;
};

/* A graph with the one node. Its id is 1. */
struct NodeBench : Bench {
  explicit NodeBench(const ImplicitNode &s)
  {
    table = &product_table();
    DefMaker d(*table, "d1");
    const std::string body = d.add(shape::kImplicitOp, {{"text", text_value(s.text)},
                                                        {"unit", whole(s.unit)},
                                                        {"low", vector(s.low)},
                                                        {"high", vector(s.high)},
                                                        {"detail", number(s.detail)}});
    d.out("body", body);
    d.out("string", other_output(body, "report"));
    use_defs(*this, {&d});
  }
  static Value vector(const std::array<double, 3> &at)
  {
    Value v;
    v.type = kVec3;
    std::copy(at.begin(), at.end(), v.f);
    return v;
  }
  void set_text(const std::string &text)
  {
    set("d1", 1, text_value(text), ValueSlot::Kind::Param, 0);
  }
  const shape::Body &body() const
  {
    return static_cast<const shape::Body &>(*r.outputs[0].object());
  }
  std::string report() const
  {
    return r.outputs[1].value().s.c_str();
  }
  bool refuses(const char *part)
  {
    return fails(ErrorCode::OpFailed, part);
  }
};

} // namespace ubertopo::test
