#pragma once

#include <cstddef>
#include <cstdint>

/*
 * Midpoint fill rules adapted from Adafruit_GFX to preserve V4's raster exactly.
 * Software License Agreement (BSD License)
 * Copyright (c) 2012 Adafruit Industries. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 * - Redistributions of source code must retain the above copyright notice,
 *   this list of conditions and the following disclaimer.
 * - Redistributions in binary form must reproduce the above copyright notice,
 *   this list of conditions and the following disclaimer in the documentation
 *   and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

namespace WallEFace {
inline constexpr int kWidth = 194;
inline constexpr int kHeight = 84;
inline constexpr int kLeft = 23;
inline constexpr int kTop = 73;
inline constexpr size_t kPixelCount = kWidth * kHeight;
inline constexpr size_t kBufferBytes = kPixelCount * sizeof(uint16_t);

enum class Expression : uint8_t {
    Normal, Happy, Surprised, Angry, Sleepy, Thinking, Listening, Speaking, Count
};

constexpr const char* Name(Expression expression) {
    switch (expression) {
        case Expression::Normal: return "NORMAL";
        case Expression::Happy: return "HAPPY";
        case Expression::Surprised: return "SURPRISED";
        case Expression::Angry: return "ANGRY";
        case Expression::Sleepy: return "SLEEPY";
        case Expression::Thinking: return "THINKING";
        case Expression::Listening: return "LISTENING";
        case Expression::Speaking: return "SPEAKING";
        default: return "INVALID";
    }
}

namespace detail {
constexpr void Vertical(uint16_t* pixels, int x, int top, int height, uint16_t color) {
    if (x < 0 || x >= kWidth) {
        return;
    }
    for (int y = top; y < top + height; ++y) {
        if (y >= 0 && y < kHeight) {
            pixels[y * kWidth + x] = color;
        }
    }
}

constexpr void CircleSides(uint16_t* pixels, int cx, int cy, int radius, int sides,
                           int delta, uint16_t color) {
    int error = 1 - radius;
    int dx = 1;
    int dy = -2 * radius;
    int y = radius;
    int previous_x = 0;
    int previous_y = y;
    ++delta;
    // Radius is at most 33: bounded raster work, never a timing loop.
    for (int x = 0; x < y;) {
        if (error >= 0) {
            --y;
            dy += 2;
            error += dy;
        }
        ++x;
        dx += 2;
        error += dx;
        if (x < y + 1) {
            if (sides & 1) {
                Vertical(pixels, cx + x, cy - y, 2 * y + delta, color);
            }
            if (sides & 2) {
                Vertical(pixels, cx - x, cy - y, 2 * y + delta, color);
            }
        }
        if (y != previous_y) {
            if (sides & 1) {
                Vertical(pixels, cx + previous_y, cy - previous_x,
                         2 * previous_x + delta, color);
            }
            if (sides & 2) {
                Vertical(pixels, cx - previous_y, cy - previous_x,
                         2 * previous_x + delta, color);
            }
            previous_y = y;
        }
        previous_x = x;
    }
}

constexpr void Pixel(uint16_t* pixels, int x, int y, uint16_t color) {
    if (x >= 0 && x < kWidth && y >= 0 && y < kHeight) {
        pixels[y * kWidth + x] = color;
    }
}

constexpr void Circle(uint16_t* pixels, int x, int y, int radius, uint16_t color) {
    Vertical(pixels, x, y - radius, 2 * radius + 1, color);
    CircleSides(pixels, x, y, radius, 3, 0, color);
}

constexpr void Rounded(uint16_t* pixels, int x, int y, int width, int height,
                       int radius, uint16_t color) {
    for (int col = x + radius; col < x + width - radius; ++col) {
        Vertical(pixels, col, y, height, color);
    }
    CircleSides(pixels, x + width - radius - 1, y + radius, radius, 1,
                height - 2 * radius - 1, color);
    CircleSides(pixels, x + radius, y + radius, radius, 2, height - 2 * radius - 1, color);
}

constexpr void NormalEye(uint16_t* pixels, int center, int offset = 0, bool up = false) {
    Rounded(pixels, center - 39, 0, 78, 84, 20, 0xFFFF);
    Circle(pixels, center + offset, up ? 34 : 42, 22, 0x07FF);
    Circle(pixels, center + offset, up ? 34 : 42, 11, 0x0000);
}

constexpr int Abs(int value) { return value < 0 ? -value : value; }

constexpr void Swap(int& left, int& right) {
    const int value = left;
    left = right;
    right = value;
}

constexpr void Line(uint16_t* pixels, int x0, int y0, int x1, int y1, uint16_t color) {
    const bool steep = Abs(y1 - y0) > Abs(x1 - x0);
    if (steep) {
        Swap(x0, y0);
        Swap(x1, y1);
    }
    if (x0 > x1) {
        Swap(x0, x1);
        Swap(y0, y1);
    }
    const int dx = x1 - x0;
    const int dy = Abs(y1 - y0);
    const int step = y0 < y1 ? 1 : -1;
    int error = dx / 2;
    for (int x = x0; x <= x1; ++x) {
        Pixel(pixels, steep ? y0 : x, steep ? x : y0, color);
        error -= dy;
        if (error < 0) {
            y0 += step;
            error += dx;
        }
    }
}

// Only the three V4 classic 5x7 glyphs are needed; no font engine or cache.
constexpr void Glyph(uint16_t* pixels, const uint8_t (&columns)[5], int left,
                     int top, int scale) {
    for (int col = 0; col < 5; ++col) {
        for (int row = 0; row < 8; ++row) {
            if ((columns[col] & (1 << row)) == 0) {
                continue;
            }
            for (int dx = 0; dx < scale; ++dx) {
                for (int dy = 0; dy < scale; ++dy) {
                    Pixel(pixels, left + col * scale + dx, top + row * scale + dy, 0xFFE0);
                }
            }
        }
    }
}
}  // namespace detail

// Caller owns one persistent RGB565 buffer. No Arduino API, heap or LVGL access.
constexpr bool RenderNormal(uint16_t* pixels, size_t capacity) {
    if (pixels == nullptr || capacity < kPixelCount) {
        return false;
    }
    for (size_t i = 0; i < kPixelCount; ++i) {
        pixels[i] = 0x0000;
    }
    const int centers[] = {39, 155};
    for (int center : centers) {
        // V4 NORMAL: 78x84 white eyes, corner radius 20; cyan iris 22, pupil 11.
        for (int x = center - 19; x < center + 19; ++x) {
            detail::Vertical(pixels, x, 0, kHeight, 0xFFFF);
        }
        detail::CircleSides(pixels, center + 18, 20, 20, 1, 43, 0xFFFF);
        detail::CircleSides(pixels, center - 19, 20, 20, 2, 43, 0xFFFF);
        detail::Vertical(pixels, center, 20, 45, 0x07FF);
        detail::CircleSides(pixels, center, 42, 22, 3, 0, 0x07FF);
        detail::Vertical(pixels, center, 31, 23, 0x0000);
        detail::CircleSides(pixels, center, 42, 11, 3, 0, 0x0000);
    }
    return true;
}

// All expressions share the caller's single native-endian RGB565 buffer.
constexpr bool Render(Expression expression, uint16_t* pixels, size_t capacity) {
    if (pixels == nullptr || capacity < kPixelCount || expression >= Expression::Count) {
        return false;
    }
    if (expression == Expression::Normal) {
        return RenderNormal(pixels, capacity);
    }
    for (size_t i = 0; i < kPixelCount; ++i) {
        pixels[i] = 0x0000;
    }
    const int centers[] = {39, 155};
    switch (expression) {
        case Expression::Happy:
            for (int center : centers) {
                for (int dx = -29; dx <= 29; ++dx) {
                    detail::Circle(pixels, center + dx, 49 - (841 - dx * dx) * 25 / 841,
                                   3, 0x07FF);
                }
            }
            for (int dx = -13; dx <= 13; ++dx) {
                detail::Circle(pixels, 97 + dx, 61 + (169 - dx * dx) * 8 / 169, 2, 0xFFE0);
            }
            break;
        case Expression::Surprised:
            for (int center : centers) {
                detail::Circle(pixels, center, 43, 33, 0xFFFF);
                detail::Circle(pixels, center, 43, 15, 0x07FF);
                detail::Circle(pixels, center, 43, 7, 0x0000);
            }
            detail::Circle(pixels, 97, 64, 10, 0xFFE0);
            detail::Circle(pixels, 97, 64, 6, 0x0000);
            break;
        case Expression::Angry:
            for (int center : centers) {
                detail::Rounded(pixels, center - 39, 20, 78, 60, 18, 0xFFFF);
                detail::Circle(pixels, center, 53, 17, 0xF800);
                detail::Circle(pixels, center, 53, 8, 0x0000);
            }
            for (int d = 0; d < 4; ++d) {
                detail::Line(pixels, 8, 7 + d, 66, 27 + d, 0xF800);
                detail::Line(pixels, 128, 27 + d, 186, 7 + d, 0xF800);
            }
            detail::Line(pixels, 88, 75, 105, 75, 0xF800);
            break;
        case Expression::Sleepy: {
            for (int center : centers) {
                for (int dx = -29; dx <= 29; ++dx) {
                    detail::Circle(pixels, center + dx, 47 + (841 - dx * dx) * 10 / 841,
                                   2, 0x07FF);
                }
            }
            const uint8_t capital_z[] = {0x61, 0x59, 0x49, 0x4D, 0x43};
            const uint8_t lower_z[] = {0x44, 0x64, 0x54, 0x4C, 0x44};
            detail::Glyph(pixels, capital_z, 89, 11, 1);
            detail::Glyph(pixels, lower_z, 95, 11, 1);
            break;
        }
        case Expression::Thinking: {
            for (int center : centers) {
                detail::NormalEye(pixels, center, 8, true);
            }
            const uint8_t question[] = {0x02, 0x01, 0x59, 0x09, 0x06};
            detail::Glyph(pixels, question, 90, 5, 2);
            detail::Circle(pixels, 97, 69, 4, 0xFFE0);
            break;
        }
        case Expression::Listening:
            for (int center : centers) {
                detail::NormalEye(pixels, center);
            }
            detail::Circle(pixels, 88, 25, 3, 0x07FF);
            detail::Circle(pixels, 97, 18, 4, 0xFFE0);
            detail::Circle(pixels, 106, 25, 3, 0x07FF);
            break;
        case Expression::Speaking:
            for (int center : centers) {
                detail::NormalEye(pixels, center);
            }
            detail::Rounded(pixels, 89, 56, 16, 23, 7, 0xFFE0);
            detail::Rounded(pixels, 93, 62, 8, 13, 4, 0x0000);
            break;
        default:
            break;
    }
    return true;
}
}  // namespace WallEFace
