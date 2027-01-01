#pragma once

/** \file
 * Nodes of procedural graphs in a C++ plugin: what a plugin's setup function calls. How plugins are written, built and
 * loaded is in coredcc's docs/plugins.md. This is a whole plugin with one node:
 *
 *     #include "coredcc/plugin/plugin.h"
 *     #include "ubertopo/dcc/plugin_nodes.h"
 *     #include "ubertopo/shape/faces/shape_maker.h"
 *     #include "ubertopo/shape/units.h"
 *
 *     namespace COREDCC_PLUGIN_NAMESPACE {
 *
 *     using namespace ubertopo;
 *
 *     // Numbers of the inputs, the parameters and the outputs, each in the order in which setup() adds them.
 *     enum Input { kSpan, kHeight, kWidth };
 *     enum Param { kMaterial };
 *     enum Output { kShape };
 *
 *     // An upright fin: a triangle in the plane x, z that is kWidth thick.
 *     void fin(proc::OpCall &call)
 *     {
 *       const double span = call.number(kSpan), height = call.number(kHeight), width = call.number(kWidth);
 *       for (const int i : {kSpan, kHeight, kWidth}) {
 *         if (!(call.number(i) >= 0.01 && call.number(i) <= 1000)) {
 *           return call.fail("the sizes of a fin have to be from 0.01 to 1000 m", i);
 *         }
 *       }
 *       shape::ShapeMaker maker;
 *       const proc::PersistentId inside = call.make_id("inside");
 *       maker.add_space(inside, {}, {.name = "fin"});
 *
 *       // two triangles: points 0 to 2 at y = 0, and 3 to 5 at y = width
 *       const double corners[3][2] = {{0, 0}, {span, 0}, {0, height}};
 *       for (int i = 0; i < 6; i++) {
 *         const auto steps = [](double metres) { return int32_t(shape::to_steps(metres)); };
 *         maker.point(call.make_id("point", i),
 *                     {steps(corners[i % 3][0]), steps(i < 3 ? 0 : width), steps(corners[i % 3][1])});
 *       }
 *       // counter-clockwise when seen from outside
 *       const litestl::util::Vector<int> faces[] = {{0, 1, 2}, {3, 5, 4}, {0, 3, 4, 1}, {1, 4, 5, 2}, {2, 5, 3, 0}};
 *       const char *const names[] = {"side", "side", "bottom", "slope", "back"};
 *       for (int i = 0; i < 5; i++) {
 *         shape::FaceValues values;
 *         values.name = names[i];
 *         values.material = call.param(kMaterial).s;
 *         values.side[1] = inside; // side[0], the front, stays outside
 *         maker.add_face(call.make_id("face", i), {}, values, shape::one_loop(faces[i]));
 *       }
 *       proc::string why;
 *       proc::ObjectPtr made = maker.finish(why);
 *       if (!made) {
 *         return call.fail(why);
 *       }
 *       call.give(kShape, std::move(made));
 *     }
 *
 *     coredcc::Status setup(coredcc::PluginSetup &p)
 *     {
 *       return dcc::plugin_node(p, dcc::PluginNode("mytools.fin", fin)
 *                                      .input("span", "float", 4)
 *                                      .input("height", "float", 2.5)
 *                                      .input("width", "float", 0.3)
 *                                      .param("material", "string", "concrete")
 *                                      .output("shape", "shape"));
 *     }
 *
 *     } // namespace COREDCC_PLUGIN_NAMESPACE
 *     COREDCC_PLUGIN("mytools", setup)
 *
 * The node's type in a graph is `proc.plugin.mytools.fin`. Its output goes into a `proc.body.finish`, whose output
 * `body` an object can show.
 *
 * What a node's function has to keep to (proc/run/op_call.h has the class OpCall and more about it):
 * - It gives every output, or calls fail() and returns. fail() doesn't return by itself.
 * - Equal inputs and parameters give equal outputs, because results are kept. So it reads no file, clock or global
 *   variable, and random numbers come from a seed that is an input.
 * - Every id comes from make_id() with something that names the element, such as a word and a number, or from an input.
 *   The same names give the same ids, so what refers to a face still finds it after the function was corrected.
 * - A mistake in what it makes is found by the ops that read it: `body.finish` names faces that don't close a room.
 *
 * Reading values: an enum is the number of its item, as in `call.param(k).i` or `call.input(k).value().i`. A text is
 * compared as `proc::view(call.param(k).s) == "brick"`.
 *
 * Headers for what a function makes or reads. They come on top of this one, which includes proc/run/op_call.h:
 *
 *     shape           ubertopo/shape/faces/shape_maker.h, and shape.h beside it for reading one
 *     profile         ubertopo/shape/profile/profile.h (make_profile)
 *     body            ubertopo/shape/body/body.h (build_body). A shape and `body.finish` are simpler, and the errors better
 *     coll, column    ubertopo/proc/nodes/columns/column_call.h and collection.h beside it
 *     metres to steps ubertopo/shape/units.h: points of shapes and bodies are whole steps
 *
 * When the plugin is loaded again, graphs in open documents get the new nodes. Values and links stay with the inputs
 * and parameters that have the same name, and a warning names a value that has no place any more. A renamed input is a
 * new one.
 */

#include "ubertopo/proc/run/op_call.h"

#include "coredcc/plugin/plugin.h"

#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ubertopo::dcc {

/** The default of an input or a parameter, written as in C++: `true`, `3`, `2.5`, `"concrete"`, or `{0, 0, 1}` for a
 * vector. An item of an enum is its name, as in `"gable"`. A float accepts a whole-number default, but an integer
 * does not accept a fractional default. */
class PluginValue {
public:
  enum class Kind : uint8_t { Bool, Int, Numbers, Text };

  template <std::same_as<bool> T> PluginValue(T v) : kind(Kind::Bool), whole(v) {}
  template <std::integral T>
    requires(!std::same_as<T, bool>)
  PluginValue(T v) : kind(Kind::Int), whole(int64_t(v)), numbers{double(v)}
  {}
  template <std::floating_point T> PluginValue(T v) : kind(Kind::Numbers), numbers{double(v)} {}
  PluginValue(double x, double y) : kind(Kind::Numbers), count(2), numbers{x, y} {}
  PluginValue(double x, double y, double z) : kind(Kind::Numbers), count(3), numbers{x, y, z} {}
  PluginValue(double x, double y, double z, double w) : kind(Kind::Numbers), count(4), numbers{x, y, z, w} {}
  PluginValue(const char *v) : kind(Kind::Text), text(v) {}
  PluginValue(std::string v) : kind(Kind::Text), text(std::move(v)) {}

  Kind kind;
  /** How many of `numbers` there are. */
  int count = 1;
  /** Bool (0 or 1) and Int. */
  int64_t whole = 0;
  /** Numbers, and Int too. */
  double numbers[4] = {0, 0, 0, 0};
  std::string text;
};

/**
 * A node of a plugin: its name, its function, and its sockets. Give it to plugin_node(), which finds every mistake. The
 * functions here only write down what they get.
 *
 * - **The name** starts with the plugin's id and a dot, as those of its commands do: `mytools.fin`.
 * - **Types are named by a text:** `bool`, `int`, `float`, `string`, `vec2`, `vec3`, `vec4`, an enum such as
 *   `roof_kind`, or something that graphs hand on, such as `profile`, `shape`, `body`, `curve`, `frame`, `column` and
 *   `coll` (a table). A plugin can't add types. The error for a name that isn't one says which there are.
 * - **The function finds inputs, parameters and outputs by number.** Each of the three counts from 0, in the order in
 *   which they are added here. All parameters count together, structural ones too.
 * - **Inputs and parameters share their names,** so there can't be an input and a parameter `width`. The names `length`
 *   and `active` are coredcc's.
 */
class PluginNode {
public:
  PluginNode(std::string_view name, proc::OpFn function);

  /** An input, which a link or a value in the node gives. An input of a type with values (a number, a text, a vector,
   * an enum) has the default if it has neither: @p default_value, or else 0, false, "" or the enum's first item. One of
   * any other type needs a link, and has no default. */
  PluginNode &input(std::string_view name, std::string_view type);
  PluginNode &input(std::string_view name, std::string_view type, PluginValue default_value);
  /** An input that can stay without a value. The function has to ask OpCall::given() before it reads it. */
  PluginNode &optional_input(std::string_view name, std::string_view type);

  /** The function gives every output a value of exactly this type. */
  PluginNode &output(std::string_view name, std::string_view type);

  /** A parameter: a value in the node that no link can give. Besides the types with values, it can be a list such as
   * `corner`, which starts empty (OpCall::records()), or a grid, which names a block (OpCall::grid()). Neither has a
   * default. Prefer an input for whatever a graph could work out. */
  PluginNode &param(std::string_view name, std::string_view type);
  PluginNode &param(std::string_view name, std::string_view type, PluginValue default_value);
  /** A parameter that says what the node does, such as an operation or the name of a column, and seldom changes. It
   * counts as a part of the graph, as a link does. Only for types with values. If in doubt, use param(). */
  PluginNode &structural_param(std::string_view name, std::string_view type);
  PluginNode &structural_param(std::string_view name, std::string_view type, PluginValue default_value);

  /** Promises the same bits on every machine: the function only uses integers, + - * /, std::sqrt, std::floor and the
   * like on doubles, and no std::sin, std::pow or float. Without the promise, a strict run refuses the node. */
  PluginNode &exact();

  /** For a node that puts copies on the rows of a table: @p input is the input with that table, a `coll`. The output
   * then needs the column `copy_of`, which names the row of each copied part, as `assembly.place` gives it. */
  PluginNode &copies_rows_of(std::string_view input);

  /** What the functions above wrote down. */
  struct Socket {
    enum class Role : uint8_t { Input, OptionalInput, Output, Param, StructuralParam };
    Role role;
    std::string name, type;
    /** None or one. */
    std::vector<PluginValue> default_value;
  };
  struct Description {
    std::string name;
    proc::OpFn function = nullptr;
    /** In the order in which they were added. */
    std::vector<Socket> sockets;
    bool exact = false;
    std::string copy_rows_input;
  };
  const Description &description() const
  {
    return description_;
  }

private:
  PluginNode &add(Socket::Role role, std::string_view name, std::string_view type, const PluginValue *default_value);
  Description description_;
};

/**
 * Adds the node to the plugin. For the setup function, once for each node:
 *
 *     CDCC_TRY(dcc::plugin_node(p, dcc::PluginNode("mytools.fin", fin).input(...).output(...)));
 *     return dcc::plugin_node(p, ...);
 *
 * - The host's kit `ubertopo.procedural` has to be loaded, or the plugin isn't.
 * - An error names the node and the socket. The plugin isn't loaded then, even if the setup function ignores the error,
 *   and what was loaded before stays. Some mistakes are found here, and those about types and defaults right after the
 *   setup function has returned.
 * - Loading is Busy while a graph runs.
 */
coredcc::Status plugin_node(coredcc::PluginSetup &p, PluginNode node);

} // namespace ubertopo::dcc
