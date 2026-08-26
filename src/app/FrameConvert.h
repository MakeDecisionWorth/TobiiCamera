// Turns a capture frame into the fixed-size NV12 frame the virtual camera
// publishes.
//
// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#pragma once

#include "../common/Protocol.h"
#include "SourceMode.h"

#include <vector>

namespace tobiicam {

// True when a frame carries essentially no signal. The eye tracker's infrared
// illuminators strobe, so every other frame off that pin is unlit; measured on
// an Eye Tracker 5, unlit frames peak at luma 17 and lit ones reach 188-255,
// with 44% or more of their pixels above 32. The threshold sits far below that
// gap on purpose.
bool IsUnlit(const uint8_t* gray, uint32_t width, uint32_t height, uint32_t stride);

class FrameConverter {
public:
    FrameConverter();

    // Scales the source to fit kFrameWidth x kFrameHeight, preserving aspect
    // ratio and padding the remainder with black. The colour pin is already
    // 640x480 and takes the straight-conversion path; the infrared pin is
    // 560x560 and ends up pillarboxed at 480x480.
    void Convert(PixelLayout layout, const uint8_t* pixels,
                 uint32_t width, uint32_t height, uint32_t stride);

    const uint8_t* Frame() const { return m_frame.data(); }

private:
    void Fill(PixelLayout layout, uint32_t destWidth, uint32_t destHeight,
              uint32_t offsetX, uint32_t offsetY,
              const uint8_t* pixels, uint32_t stride,
              const int* columns, const int* rows);

    std::vector<uint8_t> m_frame;   // NV12: Y plane then interleaved UV plane
    std::vector<int>     m_columns; // cached horizontal sample map
    std::vector<int>     m_rows;    // cached vertical sample map
    uint32_t             m_cachedWidth = 0;
    uint32_t             m_cachedHeight = 0;
    uint32_t             m_cachedDestWidth = 0;
    uint32_t             m_cachedDestHeight = 0;
    bool                 m_padded = false; // black bars already laid down
};

} // namespace tobiicam
