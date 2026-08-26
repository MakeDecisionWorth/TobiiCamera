// Which pin of the Tobii Hello camera to publish.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include <stdint.h>

namespace tobiicam {

enum class SourceMode : uint32_t {
    Colour   = 0, // YUY2 640x480 @8fps - the default
    Infrared = 1, // L8 560x560 @16fps, of which half the frames are unlit
};

// How the capture layer hands a frame over. The colour pin is normalised to
// BGRA; the infrared pin stays 8-bit grayscale, which avoids a conversion that
// SoftwareBitmap does not reliably support anyway.
enum class PixelLayout {
    Bgra8,
    Gray8,
};

} // namespace tobiicam
