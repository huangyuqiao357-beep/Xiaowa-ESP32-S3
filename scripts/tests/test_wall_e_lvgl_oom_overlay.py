"""Structural regression for pinned LVGL OOM overlay; not a runtime LVGL test."""
from pathlib import Path
import importlib.util
import shutil
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[2]

class LvglOomOverlayTests(unittest.TestCase):
    def test_create_preserves_parent_until_allocations_succeed(self):
        script = ROOT / 'scripts/generate_wall_e_lvgl_oom_overlay.py'
        self.assertTrue(script.exists(), 'reproducible LVGL OOM overlay missing')
        spec = importlib.util.spec_from_file_location('oom_overlay', script)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        patches = module.patched_sources(ROOT / 'managed_components/lvgl__lvgl')
        obj = patches['src/core/lv_obj_class.c']
        self.assertIn('if(children == NULL)', obj)
        self.assertLess(obj.index('if(children == NULL)'), obj.index('parent->spec_attr->child_cnt++;'))
        self.assertIn('if(parent->spec_attr == NULL) {\n            lv_free(obj);', obj)
        timer = patches['src/misc/lv_timer.c']
        self.assertLess(timer.index('if(new_timer == NULL) return NULL;'), timer.index('LV_ASSERT_MALLOC(new_timer);'))
        attr = patches['src/core/lv_obj.c']
        self.assertLess(attr.index('if(obj->spec_attr == NULL) return;'), attr.index('LV_ASSERT_MALLOC(obj->spec_attr);'))

    def test_unreviewed_dependency_bytes_rejected(self):
        script = ROOT / 'scripts/generate_wall_e_lvgl_oom_overlay.py'
        spec = importlib.util.spec_from_file_location('oom_overlay', script)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory() as directory:
            copy = Path(directory)
            for relative in module.json.loads(module.PIN_FILE.read_text()):
                target = copy / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / 'managed_components/lvgl__lvgl' / relative, target)
            with (copy / 'src/core/lv_obj.c').open('ab') as file:
                file.write(b'\n/* unreviewed drift */\n')
            with self.assertRaisesRegex(ValueError, 'Unreviewed LVGL source'):
                module.patched_sources(copy)

if __name__ == '__main__': unittest.main()
