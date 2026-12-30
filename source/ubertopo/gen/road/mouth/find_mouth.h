#pragma once

/* Where the last straight piece of a drive meets the edge of a lane that gets wider for it. */

#include "ubertopo/gen/road/mouth/mouth.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::road {

/** What road.mouth is asked for, in metres. */
struct MouthSettings {
  double width = 5;
  /** On the side nearer to the beginning of the road's line, and on the other one. */
  double radius_before = 4, radius_after = 4;
  double depth = 3;
  double apron_length = 5;
  /** The key of the lane, or empty for the outermost one of the class `lane`. */
  string lane;
};

struct MouthFault {
  enum class About { Lanes, Road, Drive, Depth, ApronLength, Lane };
  string text;
  About about = About::Drive;
};

struct FoundMouth {
  Mouth mouth;
  /** With the wider lane. The lanes further out are narrow there. */
  Lanes lanes;
  /** The drive's line up to the edge, and up to the end of its body. They have no profile. */
  proc::ObjectPtr line, drive;
};

/** The numbers of @p settings have been checked, but not the paths and the lanes. If false, @p fault says what to
 * change. */
bool find_mouth(const Lanes &lanes, const shape::Path &road, const shape::Path &drive, const MouthSettings &settings,
                FoundMouth &out, MouthFault &fault);

} // namespace ubertopo::road
