/* water.river */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/water/river_fill.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using namespace proc;
using terrain::append_metres;
using terrain::Terrain;

namespace {

struct River {
  enum : int { kTerrain, kBefore, kCurve, kReach };
  OpCall &call;
  const Terrain &terrain;
  const Water *before;

  explicit River(OpCall &c)
      : call(c), terrain(c.object<Terrain>(kTerrain)), before(c.given(kBefore) ? &c.object<Water>(kBefore) : nullptr)
  {
  }

  /* In whole millimetres. */
  static void append_height(string &out, double metres)
  {
    append_float(out, std::floor(metres * 1000 + 0.5) / 1000);
    append(out, " m");
  }
  static void append_at(string &out, const RiverFault &fault)
  {
    append(out, "at x ");
    append_metres(out, fault.x);
    append(out, " and y ");
    append_metres(out, fault.y);
  }

  /* What is wrong, and which input it is about. */
  int say(const RiverFault &fault, string &out) const
  {
    using Kind = RiverFault::Kind;
    const auto source = [&](int mark) {
      before && mark <= int(before->sources().size()) ? append_source(out, *before, mark) :
                                                       append(out, "the river");
    };
    switch (fault.kind) {
    case Kind::Rises:
      append(out, "the line rises: ");
      append_at(out, fault);
      append(out, " it is ");
      append_height(out, fault.height);
      append(out, " high, and before that it was at ");
      append_height(out, fault.other);
      append(out, ". A river has to fall from its start to its end. ground.descend gives a line such heights");
      return kCurve;
    case Kind::BeginsInWater:
      append(out, "the river begins ");
      append_at(out, fault);
      if (fault.height != 0 || fault.other != 0) {
        append(out, ", ");
        append_height(out, fault.height);
        append(out, " high, and that isn't above ");
        source(fault.source);
        append(out, ", in which it ends (level ");
        append_height(out, fault.other);
        append(out, ")");
      }
      else {
        append(out, ", in ");
        source(fault.source);
      }
      append(out, ". A river can flow into a lake, but not out of one, as the lake would run out through its bed");
      return kCurve;
    case Kind::EndsOnLand:
      append(out, "the river ends ");
      append_at(out, fault);
      append(out, ", inside the tile and not in a lake. It has to go on to the edge of the tile, or to a lake of the "
                  "water in `before`");
      return kCurve;
    case Kind::EndsInRiver:
      append(out, "the river ends ");
      append_at(out, fault);
      append(out, " in ");
      source(fault.source);
      append(out, ". Two rivers can't meet. Each of them can flow into the same lake");
      return kCurve;
    case Kind::Dry:
      append(out, "the line has no water ");
      append_at(out, fault);
      append(out, ": it is ");
      append_height(out, fault.height);
      append(out, " high there, and the ground ");
      append_height(out, fault.other);
      append(out, ". It needs a bed, which terrain.channel digs along the same line");
      return kCurve;
    case Kind::Narrow:
      append(out, "the river is too narrow for the samples ");
      append_at(out, fault);
      append(out, ": its water is narrower than ");
      append_metres(out, terrain.spacing() / kFine);
      append(out, ", a quarter of the distance between two samples");
      return kTerrain;
    case Kind::Step:
      append(out, "the river comes to ");
      source(fault.source);
      append(out, " ");
      append_metres(out, fault.height - fault.other);
      append(out, " too high ");
      append_at(out, fault);
      append(out, ": it is at ");
      append_height(out, fault.height);
      append(out, ", and the lake at ");
      append_height(out, fault.other);
      append(out, ". At most 0.5 m are possible. Let the line come down to the level of the lake before the open "
                  "water");
      return kCurve;
    case Kind::NotJoined:
      append(out, "the river doesn't get to ");
      source(fault.source);
      append(out, ", in which it ends: the water stops ");
      append_at(out, fault);
      append(out, ", where the ground is ");
      append_height(out, fault.height);
      append(out, " high and the lake has a level of ");
      append_height(out, fault.other);
      append(out, ". The bed has to go on into the lake, and be wider than a quarter of the distance between samples");
      return kCurve;
    case Kind::LakeGone:
      append(out, "the river covers all of ");
      source(fault.source);
      append(out, ". A lake that a river flows into has to be larger, or `reach` smaller");
      return kReach;
    case Kind::Meets:
      append(out, "the river and ");
      source(fault.source);
      append(out, " cover the same ground ");
      append_at(out, fault);
      append(out, ". A river can only meet the lake in which it ends, and there it stops");
      return kCurve;
    case Kind::TooFar:
      append(out, "the river leaves its bed on the ");
      append(out, fault.left ? "left" : "right");
      append(out, " side ");
      append_at(out, fault);
      append(out, ": its water gets more than ");
      append_metres(out, call.number(kReach));
      append(out, " (`reach`) from the line. It has to be ");
      append_metres(out, fault.height);
      append(out, " lower there, or the ground higher");
      return kReach;
    case Kind::Jumps:
      append(out, "the river has a bend that is too tight ");
      append_at(out, fault);
      append(out, ": the water at one place is nearest to two parts of the line, whose heights are ");
      append_metres(out, fault.height);
      append(out, " apart, and at most 0.1 m are possible. Make the bend wider, the bed narrower or the fall smaller");
      return kCurve;
    case Kind::TooClose:
      source(fault.own);
      append(out, " and ");
      source(fault.source);
      append(out, " are only about ");
      append_metres(out, fault.height);
      append(out, " apart ");
      append_at(out, fault);
      append(out, ". They need about ");
      append_metres(out, fault.other);
      append(out, fault.other > 2 * terrain.spacing() ?
                      " of land between them, 6 times the distance between two samples" :
                      " of land between them, 7 quarters of the distance between two samples");
      return kCurve;
    case Kind::None:
      break;
    }
    return kCurve;
  }

  void run()
  {
    if (!check_size(call, kTerrain, terrain) || (before && !check_ground(call, kBefore, terrain))) {
      return;
    }
    const double reach = call.number(kReach);
    if (!(reach > 0)) {
      string message = op_says(call) + "the reach is ";
      append_float(message, reach);
      return call.fail(message + ", but has to be more than 0", kReach);
    }
    if (before && int(before->sources().size()) == kMostSources) {
      return call.fail(op_says(call) + "there are 65000 lakes and rivers already", kBefore);
    }
    const shape::Measured along(call.object<shape::Path>(kCurve));
    terrain::Crossing part;
    string why;
    if (!terrain::find_stretch(terrain, along, part, why)) {
      return call.fail(op_says(call) + why, kCurve);
    }
    RiverMade made;
    RiverFault fault;
    {
      const RiverLine line(terrain, along, river_search(terrain, reach));
      if (!fill_river(terrain, before, line, part, reach, made, fault)) {
        string message = op_says(call);
        const int input = say(fault, message);
        return call.fail(std::move(message), input);
      }
    }
    Vector<WaterSource> sources;
    if (before) {
      sources = before->sources();
    }
    WaterSource river;
    river.id = call.make_id("river");
    river.kind = WaterKind::River;
    sources.append(std::move(river));
    const curves::Heightfield &field = terrain.field();
    curves::Heightfield surface;
    if (const char *error = curves::Heightfield::make(field.x0, field.y0, field.h, field.nx, field.ny,
                                                      std::move(made.heights), surface))
    {
      return call.fail(op_says(call) + error);
    }
    call.give(0, make_object(Water(std::move(surface), terrain.margin(), ground_hash(terrain), std::move(sources),
                                   std::move(made.marks))));
    call.give_number(1, made.widest);
  }
};

} // namespace

void water_river(OpCall &call)
{
  River(call).run();
}

} // namespace ubertopo::water
