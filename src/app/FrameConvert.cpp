// Copyright (c) MakeDecisionWorth and Claude Opus 5.
#include "FrameConvert.h"

#include <algorithm>
#include <string.h>

namespace tobiicam {
namespace {

// BT.601 studio range, which is what NV12 implies for standard-definition
// capture. Black is Y=16, neutral chroma is 128.
constexpr uint8_t kBlackLuma = 16;
constexpr uint8_t kNeutralChroma = 128;

inline uint8_t Luma(int r, int g, int b) {
    return static_cast<uint8_t>(std::clamp(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16, 16, 235));
}

inline uint8_t ChromaU(int r, int g, int b) {
    return static_cast<uint8_t>(std::clamp(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128, 16, 240));
}

inline uint8_t ChromaV(int r, int g, int b) {
    return static_cast<uint8_t>(std::clamp(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128, 16, 240));
}

} // namespace

bool IsUnlit(const uint8_t* gray, uint32_t width, uint32_t height, uint32_t stride) {
    if (!gray || !width || !height) return true;

    // Every 4th pixel on both axes: 1/16 of the frame separates the two
    // populations with a wide margin and costs almost nothing per frame.
    uint32_t samples = 0, above = 0;
    for (uint32_t y = 0; y < height; y += 4) {
        const uint8_t* row = gray + static_cast<size_t>(y) * stride;
        for (uint32_t x = 0; x < width; x += 4) {
            ++samples;
            if (row[x] >= 32) ++above;
        }
    }
    return samples == 0 || (above * 100u) < (samples * 2u);
}

FrameConverter::FrameConverter() : m_frame(kFrameBytes) {
    memset(m_frame.data(), kBlackLuma, kYPlaneBytes);
    memset(m_frame.data() + kYPlaneBytes, kNeutralChroma, kFrameBytes - kYPlaneBytes);
}

// Walks the destination in 2x2 blocks: NV12 carries one chroma pair per block,
// so the four source pixels are averaged for it while each contributes its own
// luma sample.
void FrameConverter::Fill(PixelLayout layout, uint32_t destWidth, uint32_t destHeight,
                          uint32_t offsetX, uint32_t offsetY,
                          const uint8_t* pixels, uint32_t stride,
                          const int* columns, const int* rows) {
    uint8_t* yPlane = m_frame.data();
    uint8_t* uvPlane = m_frame.data() + kYPlaneBytes;
    const bool grayscale = (layout == PixelLayout::Gray8);
    const uint32_t pixelBytes = grayscale ? 1u : 4u;

    for (uint32_t dy = 0; dy < destHeight; dy += 2) {
        for (uint32_t dx = 0; dx < destWidth; dx += 2) {
            int sumR = 0, sumG = 0, sumB = 0;

            for (uint32_t j = 0; j < 2; ++j) {
                const uint8_t* row = pixels + static_cast<size_t>(rows[dy + j]) * stride;
                uint8_t* target = yPlane + static_cast<size_t>(dy + j + offsetY) * kFrameStride
                                  + offsetX + dx;
                for (uint32_t i = 0; i < 2; ++i) {
                    const uint8_t* pixel = row + static_cast<size_t>(columns[dx + i]) * pixelBytes;
                    const int b = pixel[0];
                    const int g = grayscale ? b : pixel[1];
                    const int r = grayscale ? b : pixel[2];
                    target[i] = Luma(r, g, b);
                    sumR += r; sumG += g; sumB += b;
                }
            }

            uint8_t* chroma = uvPlane + static_cast<size_t>((dy + offsetY) / 2) * kFrameStride
                              + offsetX + dx;
            if (grayscale) {
                // Neutral chroma keeps a grayscale source grey rather than
                // tinting it; averaging r=g=b would land here anyway.
                chroma[0] = kNeutralChroma;
                chroma[1] = kNeutralChroma;
            } else {
                const int r = sumR / 4, g = sumG / 4, b = sumB / 4;
                chroma[0] = ChromaU(r, g, b);
                chroma[1] = ChromaV(r, g, b);
            }
        }
    }
}

void FrameConverter::Convert(PixelLayout layout, const uint8_t* pixels,
                             uint32_t width, uint32_t height, uint32_t stride) {
    if (!pixels || !width || !height) return;

    // Even dimensions throughout: a 2x2 chroma block must not straddle the edge
    // of the letterboxed region.
    uint32_t destWidth = kFrameWidth, destHeight = kFrameHeight, offsetX = 0, offsetY = 0;
    const bool exact = (width == kFrameWidth && height == kFrameHeight);

    if (!exact) {
        const uint32_t scaled = std::min(kFrameWidth * height, kFrameHeight * width);
        destWidth  = std::max(2u, (scaled / height) & ~1u);
        destHeight = std::max(2u, (scaled / width) & ~1u);
        offsetX = ((kFrameWidth  - destWidth)  / 2) & ~1u;
        offsetY = ((kFrameHeight - destHeight) / 2) & ~1u;
    }

    // The bars never change once laid down, and the active region is fully
    // overwritten every frame, so this only has to run when the layout shifts.
    const bool needsPadding = !exact;
    if (needsPadding && (!m_padded || m_cachedDestWidth != destWidth ||
                         m_cachedDestHeight != destHeight)) {
        memset(m_frame.data(), kBlackLuma, kYPlaneBytes);
        memset(m_frame.data() + kYPlaneBytes, kNeutralChroma, kFrameBytes - kYPlaneBytes);
    }
    m_padded = needsPadding;

    if (m_cachedWidth != width || m_cachedDestWidth != destWidth) {
        m_columns.resize(destWidth);
        for (uint32_t x = 0; x < destWidth; ++x)
            m_columns[x] = static_cast<int>(static_cast<uint64_t>(x) * width / destWidth);
        m_cachedWidth = width;
        m_cachedDestWidth = destWidth;
    }
    if (m_cachedHeight != height || m_cachedDestHeight != destHeight) {
        m_rows.resize(destHeight);
        for (uint32_t y = 0; y < destHeight; ++y)
            m_rows[y] = static_cast<int>(static_cast<uint64_t>(y) * height / destHeight);
        m_cachedHeight = height;
        m_cachedDestHeight = destHeight;
    }

    Fill(layout, destWidth, destHeight, offsetX, offsetY,
         pixels, stride, m_columns.data(), m_rows.data());
}

} // namespace tobiicam
