"""Offline V4 reference and tests of actual C++ raster output, not an LCD test."""
import functools
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from test_wall_e_normal import v4_normal_reference

ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / 'main/boards/wall-e-s3/wall_e_face_renderer.h'
TOOLS = Path(os.environ.get('XZ_GCC_ROOT', '.')) / 'bin'
NAMES = ('NORMAL', 'HAPPY', 'SURPRISED', 'ANGRY', 'SLEEPY', 'THINKING', 'LISTENING', 'SPEAKING')


class ReferenceCanvas:
    def __init__(self):
        self.pixels = [0] * (194 * 84)

    def pixel(self, x, y, color):
        if 0 <= x < 194 and 0 <= y < 84:
            self.pixels[y * 194 + x] = color

    def vertical(self, x, y, height, color):
        for row in range(y, y + height):
            self.pixel(x, row, color)

    def sides(self, cx, cy, radius, sides, delta, color):
        f, dx, dy, x, y, px, py = 1-radius, 1, -2*radius, 0, radius, 0, radius
        delta += 1
        while x < y:
            if f >= 0:
                y -= 1
                dy += 2
                f += dy
            x += 1
            dx += 2
            f += dx
            if x < y + 1:
                if sides & 1:
                    self.vertical(cx+x, cy-y, 2*y+delta, color)
                if sides & 2:
                    self.vertical(cx-x, cy-y, 2*y+delta, color)
            if y != py:
                if sides & 1:
                    self.vertical(cx+py, cy-px, 2*px+delta, color)
                if sides & 2:
                    self.vertical(cx-py, cy-px, 2*px+delta, color)
                py = y
            px = x

    def circle(self, x, y, radius, color):
        self.vertical(x, y-radius, radius*2+1, color)
        self.sides(x, y, radius, 3, 0, color)

    def rounded(self, x, y, width, height, radius, color):
        for col in range(x+radius, x+width-radius):
            self.vertical(col, y, height, color)
        self.sides(x+width-radius-1, y+radius, radius, 1, height-radius*2-1, color)
        self.sides(x+radius, y+radius, radius, 2, height-radius*2-1, color)

    def line(self, x0, y0, x1, y1, color):
        steep = abs(y1-y0) > abs(x1-x0)
        if steep:
            x0, y0, x1, y1 = y0, x0, y1, x1
        if x0 > x1:
            x0, x1, y0, y1 = x1, x0, y1, y0
        dx, dy, error = x1-x0, abs(y1-y0), (x1-x0)//2
        step = 1 if y0 < y1 else -1
        for x in range(x0, x1+1):
            self.pixel(y0, x, color) if steep else self.pixel(x, y0, color)
            error -= dy
            if error < 0:
                y0 += step
                error += dx

    def glyph(self, columns, left, top, scale):
        for col, value in enumerate(columns):
            for row in range(8):
                if value & (1 << row):
                    for dx in range(scale):
                        for dy in range(scale):
                            self.pixel(left+col*scale+dx, top+row*scale+dy, 0xFFE0)

    def eye(self, center, offset=0, up=False):
        self.rounded(center-39, 0, 78, 84, 20, 0xFFFF)
        self.circle(center+offset, 34 if up else 42, 22, 0x07FF)
        self.circle(center+offset, 34 if up else 42, 11, 0)


def reference(name):
    if name == 'NORMAL':
        return v4_normal_reference()
    c = ReferenceCanvas()
    if name == 'HAPPY':
        for center in (39, 155):
            for dx in range(-29, 30):
                c.circle(center+dx, 49-(841-dx*dx)*25//841, 3, 0x07FF)
        for dx in range(-13, 14):
            c.circle(97+dx, 61+(169-dx*dx)*8//169, 2, 0xFFE0)
    elif name == 'SURPRISED':
        for center in (39, 155):
            for r, color in ((33, 0xFFFF), (15, 0x07FF), (7, 0)):
                c.circle(center, 43, r, color)
        c.circle(97, 64, 10, 0xFFE0)
        c.circle(97, 64, 6, 0)
    elif name == 'ANGRY':
        for center in (39, 155):
            c.rounded(center-39, 20, 78, 60, 18, 0xFFFF)
            c.circle(center, 53, 17, 0xF800)
            c.circle(center, 53, 8, 0)
        for d in range(4):
            c.line(8, 7+d, 66, 27+d, 0xF800)
            c.line(128, 27+d, 186, 7+d, 0xF800)
        c.line(88, 75, 105, 75, 0xF800)
    elif name == 'SLEEPY':
        for center in (39, 155):
            for dx in range(-29, 30):
                c.circle(center+dx, 47+(841-dx*dx)*10//841, 2, 0x07FF)
        c.glyph((0x61, 0x59, 0x49, 0x4D, 0x43), 89, 11, 1)
        c.glyph((0x44, 0x64, 0x54, 0x4C, 0x44), 95, 11, 1)
    else:
        for center in (39, 155):
            c.eye(center, 8 if name == 'THINKING' else 0, name == 'THINKING')
        if name == 'THINKING':
            c.glyph((0x02, 0x01, 0x59, 0x09, 0x06), 90, 5, 2)
            c.circle(97, 69, 4, 0xFFE0)
        elif name == 'LISTENING':
            for x, y, r, color in ((88,25,3,0x07FF), (97,18,4,0xFFE0), (106,25,3,0x07FF)):
                c.circle(x, y, r, color)
        elif name == 'SPEAKING':
            c.rounded(89, 56, 16, 23, 7, 0xFFE0)
            c.rounded(93, 62, 8, 13, 4, 0)
    return struct.pack('<16296H', *c.pixels)


@functools.lru_cache(maxsize=1)
def actual_frames():
    driver = r'''
#include <array>
#include "wall_e_face_renderer.h"
constexpr auto Frames() {
    std::array<std::array<uint16_t, WallEFace::kPixelCount+2>, 8> all{};
    for (size_t i=0; i<all.size(); ++i) {
        all[i].front()=0x1234; all[i].back()=0x5678;
        WallEFace::Render(static_cast<WallEFace::Expression>(i), all[i].data()+1,
                         WallEFace::kPixelCount);
    }
    return all;
}
constexpr bool RejectInvalid() {
    uint16_t value=0xCAFE;
    return !WallEFace::Render(WallEFace::Expression::Normal,nullptr,WallEFace::kPixelCount) &&
           !WallEFace::Render(WallEFace::Expression::Happy,&value,1) && value==0xCAFE &&
           !WallEFace::Render(static_cast<WallEFace::Expression>(99),&value,1);
}
static_assert(RejectInvalid());
extern "C" __attribute__((used,section(".expressions"))) const auto faces=Frames();
extern "C" bool runtime_render(WallEFace::Expression e,uint16_t* p,size_t n) {
    return WallEFace::Render(e,p,n);
}
'''
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        cpp, obj, raw = [folder/name for name in ('faces.cc','faces.o','faces.bin')]
        cpp.write_text(driver, encoding='utf-8')
        result = subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'), '-std=c++17',
                                 '-O2','-Wall','-Wextra','-Werror','-c',str(cpp),
                                 '-I',str(HEADER.parent),'-o',str(obj)], capture_output=True, text=True)
        if result.returncode:
            raise AssertionError(result.stderr)
        subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-objcopy.exe'),'-O','binary',
                        '--only-section=.expressions',str(obj),str(raw)],check=True)
        symbols = subprocess.check_output([str(TOOLS/'xtensa-esp32s3-elf-nm.exe'),'-u',str(obj)],text=True)
        data = raw.read_bytes()
    return data, symbols


class EightExpressionTests(unittest.TestCase):
    def frames(self):
        self.assertIn('enum class Expression', HEADER.read_text(), 'Unified eight-face API missing')
        data, symbols = actual_frames()
        self.assertEqual(len(data), 8*32596)
        return data, symbols

    def test_all_eight_faces_match_v4_pixels(self):
        data, _ = self.frames()
        for i, name in enumerate(NAMES):
            with self.subTest(expression=name):
                self.assertEqual(data[i*32596+2:(i+1)*32596-2], reference(name))

    def test_each_face_preserves_canvas_guards(self):
        data, _ = self.frames()
        for i, name in enumerate(NAMES):
            with self.subTest(expression=name):
                self.assertEqual(data[i*32596:i*32596+2],b'\x34\x12')
                self.assertEqual(data[(i+1)*32596-2:(i+1)*32596],b'\x78\x56')

    def test_palette_and_native_rgb565_bytes(self):
        data, _ = self.frames()
        allowed={0,0xFFFF,0x07FF,0xF800,0xFFE0}
        for i, name in enumerate(NAMES):
            with self.subTest(expression=name):
                pixels=data[i*32596+2:(i+1)*32596-2]
                self.assertLessEqual(set(struct.unpack('<16296H',pixels)),allowed)
        self.assertEqual(struct.pack('<H',0xF800),b'\x00\xf8')
        self.assertEqual(struct.pack('>H',0xF800),b'\xf8\x00')
        # Native buffer order only. This does not execute the LVGL/SPI swap path.

    def test_original_canvas_position_fits_screen(self):
        self.frames()
        self.assertLessEqual(23+194,240)
        self.assertLessEqual(73+84,240)
        self.assertEqual((23+39,73+42),(62,115))

    def test_runtime_raster_has_no_heap_dependencies(self):
        _, symbols = self.frames()
        for name in ('malloc','calloc','realloc','free','_Zn'):
            self.assertNotIn(name,symbols)


@unittest.skip('No executable host C++/LVGL port; pixel tests do NOT validate full LVGL output')
class FullLvglIntegrationNotVerified(unittest.TestCase):
    def setUp(self):
        # Removing @skip must not turn an unavailable harness into false passes.
        self.fail('UNVERIFIED: implement/run a real LVGL integration harness first')

    def test_canvas_composition_and_spi_flush_byte_order(self): pass
    def test_actual_screen_clipping_and_panel_offsets(self): pass
    def test_psram_failure_retains_parent_ui(self): pass
    def test_preview_overlay_and_restore(self): pass
    def test_theme_change_and_subtitle_notification_layers(self): pass
    def test_repeated_switches_runtime_heap_and_psram_stability(self): pass


if __name__ == '__main__':
    unittest.main()
