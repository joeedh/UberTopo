#include "ubertopo/dcc/proc/implicit_commands.h"

#include "ubertopo/dcc/proc/command_parts.h"
#include "ubertopo/dcc/proc/generated_block.h"
#include "ubertopo/dcc/proc/generated_commands.h"
#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/implicit/implicit_ops.h"

#include "coredcc/graph/ops.h"
#include "coredcc/graph/provider.h"

#include <string>

namespace ubertopo::dcc {

namespace cd = coredcc;
using detail::pointer_def;
using detail::refused;
using detail::run_sub;
using proc::string;

namespace {

/* The names are those of the commands' inputs, of the node's parameters and of the node's inputs. */
constexpr const char *kParams[] = {"text", "unit"};
constexpr const char *kInputs[] = {"low", "high", "detail"};

std::string implicit_node()
{
  return std::string(kProcPrefix) + shape::kImplicitOp;
}

cd::Status check(const cd::PropValue &text, const cd::PropValue &low, const cd::PropValue &high,
                 const cd::PropValue &detail)
{
  shape::ImplicitSettings settings;
  settings.text = proc::view(text.asString());
  for (int a = 0; a < 3; a++) {
    settings.low[a] = low.component(a);
    settings.high[a] = high.component(a);
  }
  settings.detail = detail.asFloat();
  string why;
  return shape::check_implicit(settings, why) ? cd::Status()
                                              : cd::Status::error(cd::StatusCode::InvalidArgument, std::move(why));
}

struct NewImplicit : detail::CompositeCommand {
  cd::Status canRun(cd::Context &ctx) const
  {
    return detail::needs_scene(ctx);
  }
  cd::Status exec(cd::Context &ctx)
  {
    const cd::PropertyBag &in = *ctx.inputs();
    CDCC_TRY(check(*in.get("text"), *in.get("low"), *in.get("high"), *in.get("detail")));
    cd::Result<cd::PropertyBag> made = run_sub(ctx, kNewGeneratedCommand,
                                               {{"name", *in.get("name")},
                                                {"location", *in.get("location")},
                                                {"parent", *in.get("parent")},
                                                {"select", *in.get("select")}});
    CDCC_TRY(made.status());
    const cd::BlockId graph = made->get("graph")->asPointer().owner.block;
    CDCC_TRY(cd::runGraphEdit(ctx, graph, "Implicit Model", [&](cd::GraphEdit &edit) -> cd::Status {
      cd::Result<cd::NodeId> node = edit.addNode(implicit_node());
      CDCC_TRY(node.status());
      for (const char *name : kParams) {
        CDCC_TRY(edit.setParam(*node, name, *in.get(name)));
      }
      for (const char *name : kInputs) {
        CDCC_TRY(edit.setLiteral(*node, name, *in.get(name)));
      }
      cd::Result<cd::NodeId> out = edit.addNode(cd::kGraphOutputType);
      CDCC_TRY(out.status());
      CDCC_TRY(edit.setPosition(*out, 300, 0));
      for (const auto &[name, type] : {std::pair{"body", "proc.body"}, std::pair{"report", "string"}}) {
        cd::Result<int64_t> socket = edit.addInterface(cd::SocketSide::Output, name, type);
        CDCC_TRY(socket.status());
        CDCC_TRY(edit.link({*node, name}, {*out, proc::view(cd::interfaceKey(*socket))}).status());
      }
      return cd::Status();
    }));
    if (in.get("partialResults")->asBool()) {
      CDCC_TRY(detail::set_member(ctx, *made->get("block"), "partialResults", *in.get("partialResults")));
    }
    for (const char *name : {"object", "block", "graph"}) {
      CDCC_TRY(ctx.outputs()->set(name, *made->get(name)));
    }
    return cd::Status();
  }
  static cd::lbt::Struct<NewImplicit> *defineBindings()
  {
    return detail::command_slots<NewImplicit>("ubertopo::dcc::NewImplicit");
  }
};

struct SetImplicit : detail::CompositeCommand {
  struct Model {
    detail::GeneratedObject object;
    cd::BlockId graph;
    const cd::GraphDef *def = nullptr;
    const cd::GraphNode *node = nullptr;

    /* What an input or a parameter has now. */
    cd::PropValue value(const char *name) const
    {
      for (const char *param : kParams) {
        if (std::string_view(param) == name) {
          return def->paramValue(*node, name);
        }
      }
      const cd::NodeType &type = *node->type(); /* model() has looked */
      return def->literalValue(*node, name, *type.inputs[type.inputIndex(name)].type).toProp();
    }
  };
  static cd::Result<Model> model(cd::Context &ctx)
  {
    cd::Result<detail::GeneratedObject> object = detail::generated_object(ctx);
    if (!object.ok()) {
      return object.status();
    }
    const cd::Library &lib = *ctx.library();
    Model out;
    out.object = *object;
    out.graph = object->block->graph();
    if (!used_graph(lib, out.graph).live) {
      return refused("object: it has no graph");
    }
    out.def = cd::graphDefOf(lib, lib.find(out.graph));
    bool others = false;
    out.def->forEachNode([&](const cd::GraphNode &n) {
      if (!out.node && n.type() && proc::view(n.typeName()) == implicit_node()) {
        out.node = &n;
      }
      else if (proc::view(n.typeName()) != cd::kGraphOutputType) {
        others = true;
      }
    });
    if (!out.node) {
      return refused("object: its graph has no node body.implicit, so it isn't an implicit model");
    }
    if (others) {
      return refused("object: its graph has other nodes besides one body.implicit. Change the values of the graph's "
                     "nodes instead");
    }
    return out;
  }

  cd::Status canRun(cd::Context &ctx) const
  {
    return model(ctx).status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    cd::Result<Model> now = model(ctx);
    CDCC_TRY(now.status());
    const cd::PropertyBag &in = *ctx.inputs();
    const auto value = [&](const char *name) {
      return in.get(name)->isUndefined() ? now->value(name) : *in.get(name);
    };
    const auto changes = [&](const char *name) {
      return !in.get(name)->isUndefined() && *in.get(name) != now->value(name);
    };
    CDCC_TRY(check(value("text"), value("low"), value("high"), value("detail")));
    bool any = false;
    for (const char *name : {"text", "unit", "low", "high", "detail"}) {
      any = any || changes(name);
    }
    const cd::PropValue &partial = *in.get("partialResults");
    const bool switches = !partial.isUndefined() && partial.asBool() != now->object.block->partial_results;
    if (!any && !switches) {
      ctx.setChangedNothing(true);
      return cd::Status();
    }
    if (switches) {
      const cd::PropValue block = cd::detail::pointerTo(*ctx.library(), now->object.data);
      CDCC_TRY(detail::set_member(ctx, block, "partialResults", partial));
    }
    if (!any) {
      return cd::Status();
    }
    const cd::NodeId node = now->node->id();
    return cd::runGraphEdit(ctx, now->graph, "Change Implicit Model", [&](cd::GraphEdit &edit) -> cd::Status {
      for (const char *name : kParams) {
        if (changes(name)) {
          CDCC_TRY(edit.setParam(node, name, *in.get(name)));
        }
      }
      for (const char *name : kInputs) {
        if (changes(name)) {
          CDCC_TRY(edit.setLiteral(node, name, *in.get(name)));
        }
      }
      return cd::Status();
    });
  }
  static cd::lbt::Struct<SetImplicit> *defineBindings()
  {
    return detail::command_slots<SetImplicit>("ubertopo::dcc::SetImplicit");
  }
};

cd::PropertyDef text_def()
{
  return cd::PropertyDef::stringProp("text")
      .access(cd::PropAccess::NotRemembered)
      .description("The program. It defines sdf(p). docs/implicit-language.md describes the language");
}
cd::PropertyDef unit_def()
{
  cd::PropertyDef def = cd::PropertyDef::enumProp("unit").description("What the program's numbers mean");
  constexpr const char *kKeys[] = {"M", "CM", "MM"};
  for (size_t i = 0; i < std::size(kKeys); i++) {
    def.item(kKeys[i], int64_t(i)); /* in the order of shape::kImplicitUnits */
  }
  return def;
}
cd::PropertyDef corner_def(const char *name)
{
  return cd::PropertyDef::vecProp(name, 3)
      .description("A corner of the space where the surface is looked for, in the program's unit. What reaches out of "
                   "it is cut off");
}
cd::PropertyDef detail_def()
{
  return cd::PropertyDef::floatProp("detail")
      .description("The smallest thing that should show, in the program's unit. The cells of the mesh are a third of "
                   "it");
}

cd::PropertyDef partial_def()
{
  return cd::PropertyDef::boolProp("partialResults")
      .description("If the surface can't be made, show how far the mesher got, with the faulty triangles marked. The "
                   "object's state stays Failed");
}

} // namespace

cd::Status register_implicit_commands(cd::Runtime &rt)
{
  const shape::ImplicitSettings defaults;
  const auto corner = [](const double (&at)[3]) { return cd::PropValue::ofVec3(at[0], at[1], at[2]); };
  cd::CommandDef add(kNewImplicitCommand);
  add.uiName("Add Implicit Model")
      .description("Adds an object whose shape is a program that gives a distance for each point.")
      .input(text_def())
      .input(unit_def().defaultValue(cd::PropValue::ofEnum(0)))
      .input(corner_def("low").defaultValue(corner(defaults.low)))
      .input(corner_def("high").defaultValue(corner(defaults.high)))
      .input(detail_def().defaultValue(cd::PropValue::ofFloat(defaults.detail)))
      .input(partial_def().defaultValue(cd::PropValue::ofBool(false)))
      .input(cd::PropertyDef::stringProp("name").defaultValue(cd::PropValue::ofString("Implicit")))
      .input(cd::PropertyDef::vecProp("location", 3)
                 .subtype(cd::PropSubtype::Distance)
                 .unit(cd::UnitFamily::Length)
                 .defaultValue(cd::PropValue::ofVec3(0, 0, 0)))
      .input(pointer_def("parent").access(cd::PropAccess::Optional | cd::PropAccess::NotRemembered))
      .input(cd::PropertyDef::boolProp("select").defaultValue(cd::PropValue::ofBool(true)))
      .output(pointer_def("object"))
      .output(pointer_def("block", kGeneratedType))
      .output(pointer_def("graph", cd::kGraphDefType));
  CDCC_TRY(cd::addNativeCommand<NewImplicit>(rt, std::move(add)).status());

  cd::CommandDef set(kSetImplicitCommand);
  set.uiName("Change Implicit Model")
      .description("Gives an implicit model another program or other settings. What isn't given stays.")
      .input(pointer_def("object").access(cd::PropAccess::NotRemembered));
  for (cd::PropertyDef def :
       {text_def(), unit_def(), corner_def("low"), corner_def("high"), detail_def(), partial_def()}) {
    set.input(def.access(cd::PropAccess::Optional | cd::PropAccess::NotRemembered));
  }
  return cd::addNativeCommand<SetImplicit>(rt, std::move(set)).status();
}

} // namespace ubertopo::dcc
