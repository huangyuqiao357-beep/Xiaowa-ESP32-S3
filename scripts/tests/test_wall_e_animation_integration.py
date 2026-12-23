"""Source-contract checks only; not LVGL/FreeRTOS execution."""
import unittest
from test_wall_e_expressions import ROOT
class AnimationIntegrationTests(unittest.TestCase):
 def test_tick_is_guarded_single_owner_and_bounded(self):
  src=(ROOT/'main/boards/wall-e-s3/wall_e_display.cc').read_text(encoding='utf-8')
  body=src.split('void WallEDisplay::RefreshExpression() {',1)[1].split('DisplayCloseResult WallEDisplay::Shutdown',1)[0]
  self.assertIn('animator_.Sample',body)
  self.assertLess(body.index('!face_ready_.load()'),body.index('animator_.Sample'))
  self.assertIn('face_pixels_ == nullptr',body)
  self.assertIn('face_canvas_ == nullptr',body)
  self.assertIn('RenderAnimated',body)
  self.assertIn('animation_expression_',body)
  self.assertIn('LV_OBJ_FLAG_HIDDEN',body)
  for forbidden in ['heap_caps_malloc','new ','malloc(','xTaskCreate','while (','delay(','IsPlaybackIdle']:
   self.assertNotIn(forbidden,body)
  activity=src.split('void WallEDisplay::SetActivity',1)[1].split('void WallEDisplay::SetExpression',1)[0]
  self.assertIn('mouth_gate_.Observe(activity)',activity)
