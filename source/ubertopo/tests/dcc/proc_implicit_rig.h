#pragma once

/* A document with implicit models, for the tests of their commands. */

#include "proc_generated_rig.h"

#include "ubertopo/dcc/proc/implicit_commands.h"

namespace {

const std::string kBall = "def sdf(p):\n    return part(sphere(p, 40), 'ball', 'steel')\n";
const std::string kBox = "def sdf(p):\n    return part(box(p, 60, 60, 60), 'box', 'oak')\n";
/* It can be read, but the mesher finds no surface. */
const std::string kNothing = "def sdf(p):\n    return sphere(p, 40) + 500\n";

using Args = std::initializer_list<Doc::Arg>;

cd::PropValue str_value(const std::string &s)
{
  return cd::PropValue::ofString(s);
}

struct Models : World {
  Shown ball()
  {
    return outputs(run(dcc::kNewImplicitCommand, {{"name", str_value("ball")},
                                                  {"text", str_value(kBall)},
                                                  {"unit", cd::PropValue::ofEnum(1)},
                                                  {"low", cd::PropValue::ofVec3(-50, -50, -50)},
                                                  {"high", cd::PropValue::ofVec3(50, 50, 50)},
                                                  {"detail", number(15)},
                                                  {"location", cd::PropValue::ofVec3(1, 2, 3)}}));
  }
  /* What a command that may be refused answers. */
  cd::Status tries(const char *command, Args args)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(command);
    UT_CHECK(def != nullptr);
    cd::PropertyBag in = def->newInputs();
    for (const Arg &a : args) {
      UT_CHECK(ok(in.set(a.name, a.value)));
    }
    return executor.run(ctx, *def, std::move(in)).status();
  }
  bool refuses(const char *command, Args args, const std::string &part)
  {
    const uint64_t serial = history.state().serial;
    const cd::Status s = tries(command, args);
    const bool good = !s.ok() && str(s.message()).find(part) != std::string::npos && history.state().serial == serial;
    if (!good) {
      fprintf(stderr, "it says: %s\n  wanted: %s\n", s.ok() ? "ok" : s.message(), part.c_str());
    }
    return good;
  }
  bool change(const Shown &s, const char *name, const cd::PropValue &v)
  {
    return ok(tries(dcc::kSetImplicitCommand, {{"object", any(s.object)}, {name, v}}));
  }
  /* The member `texts`, a line `name: text` for each. */
  std::string texts(const Shown &s)
  {
    std::string out;
    const cd::PropValue list = member(s, "texts");
    for (size_t i = 0; i < list.listSize(); i++) {
      const cd::PropValue one = list.listItem(i);
      out += str(one.field("name")->asString()) + ": " + str(one.field("text")->asString()) + "\n";
    }
    return out;
  }
  bool reports(const Shown &s, const std::string &part)
  {
    const std::string all = texts(s);
    const bool found = all.find(part) != std::string::npos;
    if (!found) {
      fprintf(stderr, "the texts are:\n%s", all.c_str());
    }
    return found;
  }
};

/* How often an update runs a graph. */
int64_t runs_of(World &w, dcc::Generators &gens)
{
  const int64_t before = gens.counts().runs;
  update(w, gens);
  return gens.counts().runs - before;
}

} // namespace
