"""Check the actual freestanding C++ raster without a device or host C++ runtime."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / 'main/boards/wall-e-s3/wall_e_face_renderer.h'
TOOLS = Path(os.environ.get(
    'XZ_GCC_ROOT',
    '.')) / 'bin'


def v4_normal_reference():
    """V4's default geometry, rasterized using the GFX midpoint reference rules."""
    pixels = [0] * (194 * 84)

    def vertical(x, y, length, color):
        for row in range(max(0, y), min(84, y + length)):
            if 0 <= x < 194:
                pixels[row * 194 + x] = color

    def circle_sides(cx, cy, radius, sides, delta, color):
        f, ddx, ddy = 1 - radius, 1, -2 * radius
        x, y, px, py = 0, radius, 0, radius
        delta += 1
        while x < y:
            if f >= 0:
                y -= 1
                ddy += 2
                f += ddy
            x += 1
            ddx += 2
            f += ddx
            if x < y + 1:
                if sides & 1:
                    vertical(cx + x, cy - y, 2 * y + delta, color)
                if sides & 2:
                    vertical(cx - x, cy - y, 2 * y + delta, color)
            if y != py:
                if sides & 1:
                    vertical(cx + py, cy - px, 2 * px + delta, color)
                if sides & 2:
                    vertical(cx - py, cy - px, 2 * px + delta, color)
                py = y
            px = x

    for center in (39, 155):
        # fillRoundRect(cx - 39, 0, 78, 84, 20, WHITE).
        for x in range(center - 19, center + 19):
            vertical(x, 0, 84, 0xFFFF)
        circle_sides(center + 18, 20, 20, 1, 43, 0xFFFF)
        circle_sides(center - 19, 20, 20, 2, 43, 0xFFFF)
        for radius, color in ((22, 0x07FF), (11, 0)):
            vertical(center, 42 - radius, 2 * radius + 1, color)
            circle_sides(center, 42, radius, 3, 0, color)
    return struct.pack('<' + 'H' * len(pixels), *pixels)


class WallENormalRasterTests(unittest.TestCase):
    def test_normal_pixels_match_v4_and_stay_within_buffer(self):
        self.assertTrue(HEADER.is_file(), 'NORMAL rasterizer is not implemented')
        compiler = TOOLS / 'xtensa-esp32s3-elf-g++.exe'
        objcopy = TOOLS / 'xtensa-esp32s3-elf-objcopy.exe'
        self.assertTrue(compiler.is_file())
        self.assertTrue(objcopy.is_file())
        driver = r'''
#include <array>
#include "wall_e_face_renderer.h"
constexpr auto Frame() {
    std::array<uint16_t, WallEFace::kPixelCount + 2> frame{};
    frame.front() = 0x1234;
    frame.back() = 0x5678;
    if (!WallEFace::RenderNormal(frame.data() + 1, WallEFace::kPixelCount)) {
        frame.front() = 0;
    }
    return frame;
}
constexpr bool RejectsBadInput() {
    uint16_t marker = 0x4321;
    return !WallEFace::RenderNormal(nullptr, WallEFace::kPixelCount) &&
           !WallEFace::RenderNormal(&marker, 1) && marker == 0x4321;
}
static_assert(RejectsBadInput(), "invalid capacity must not modify memory");
static_assert(WallEFace::kWidth == 194 && WallEFace::kHeight == 84);
static_assert(WallEFace::kLeft == 23 && WallEFace::kTop == 73);
static_assert(Frame().front() == 0x1234 && Frame().back() == 0x5678);
extern "C" __attribute__((used, section(".face_pixels")))
const auto actual_face = Frame();
'''
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            cpp, obj, raw = (folder / name for name in ('test.cc', 'test.o', 'pixels.bin'))
            cpp.write_text(driver, encoding='utf-8')
            subprocess.run([str(compiler), '-std=c++17', '-O2', '-Wall', '-Wextra',
                            '-Werror', '-c', str(cpp), '-I', str(HEADER.parent),
                            '-o', str(obj)], check=True, capture_output=True, text=True)
            subprocess.run([str(objcopy), '-O', 'binary', '--only-section=.face_pixels',
                            str(obj), str(raw)], check=True, capture_output=True, text=True)
            actual = raw.read_bytes()
        self.assertEqual(len(actual), 32596)
        self.assertEqual(actual[:2], b'\x34\x12')
        self.assertEqual(actual[-2:], b'\x78\x56')
        self.assertEqual(actual[2:-2], v4_normal_reference())
        self.assertEqual(set(struct.unpack('<16296H', actual[2:-2])), {0, 0x07FF, 0xFFFF})


if __name__ == '__main__':
    unittest.main()
