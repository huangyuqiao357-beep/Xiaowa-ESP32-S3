"""Board background source contracts; not panel/LVGL rendering validation."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class WallEBackgroundTests(unittest.TestCase):
    def test_background_is_applied_after_face_ownership(self):
        source = (ROOT / 'main/boards/wall-e-s3/wall_e_display.cc').read_text()
        setup = source.split('void WallEDisplay::SetupUI() {')[1].split('void WallEDisplay::SetEmotion')[0]
        self.assertLess(setup.index('face_ready_.store(true)'), setup.index('ApplyFaceBackground();'))
        helper = source.split('void WallEDisplay::ApplyFaceBackground() {')[1].split('void WallEDisplay::SetTheme')[0]
        self.assertIn('if (!face_ready_.load()) return;', helper)
        for surface in ('lv_screen_active()', 'container_', 'top_bar_', 'bottom_bar_'):
            self.assertIn(surface, helper)
        self.assertIn('lv_obj_set_style_bg_image_src(object, nullptr, 0)', helper)
        self.assertIn('lv_color_black()', helper)
        self.assertIn('chat_message_label_', helper)
        self.assertIn('lv_color_white()', helper)
        for forbidden in ('Settings', 'SetTheme(', 'RenderAnimated', 'heap_caps_malloc', 'xTaskCreate'):
            self.assertNotIn(forbidden, helper)

    def test_theme_refresh_reapplies_board_surround_on_owner(self):
        source = (ROOT / 'main/boards/wall-e-s3/wall_e_display.cc').read_text()
        direct = source.split('if (service_task_.load() == xTaskGetCurrentTaskHandle()) {')[1].split('return;')[0]
        self.assertLess(direct.index('SpiLcdDisplay::SetTheme(theme)'), direct.index('ApplyFaceBackground()'))
        self.assertIn('if (lock) ApplyFaceBackground();', direct)
        queued = source.split('if (theme_dirty && theme) {')[1].split('}')[0]
        self.assertLess(queued.index('SpiLcdDisplay::SetTheme(theme)'), queued.index('ApplyFaceBackground()'))

    def test_shared_theme_palette_is_not_replaced(self):
        source = (ROOT / 'main/display/lcd_display.cc').read_text()
        self.assertIn('settings.GetString("theme", "light")', source)
        self.assertIn('light_theme->set_background_color(lv_color_hex(0xFFFFFF))', source)
