"""Evaluate real LVGL function bodies with bounded typed allocation models.
This is compile-time fault simulation, NOT a linked/runtime LVGL integration test.
"""
from pathlib import Path
import importlib.util
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
COMPILER = Path(__import__('shutil').which('xtensa-esp32s3-elf-g++') or 'xtensa-esp32s3-elf-g++')

def function(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return 'constexpr ' + source[start:end]

PRELUDE = r'''
#define NULL nullptr
#define LV_USE_EXT_DATA 0
#define LV_TRACE_OBJ_CREATE(...) do {} while(0)
#define LV_LOG_WARN(...) do {} while(0)
#define LV_ASSERT_OBJ(...) do {} while(0)
#define LV_ASSERT_MALLOC(p) do { if(!(p)) ++assert_failures; } while(0)
using uint32_t = unsigned;
using size_t = unsigned;
struct lv_obj_class_t {};
struct lv_obj_t;
struct Attr { unsigned child_cnt=0; lv_obj_t **children=nullptr; };
struct Coords { int x1=0,y1=0,x2=0,y2=0; };
struct lv_obj_t { const lv_obj_class_t *class_p=nullptr; lv_obj_t *parent=nullptr; Attr *spec_attr=nullptr; Coords coords; };
struct lv_display_t { lv_obj_t **screens=nullptr; unsigned screen_cnt=0; };
using lv_timer_cb_t = void (*)();
constexpr void callback() {}
struct lv_timer_t { unsigned period=0; lv_timer_cb_t timer_cb=nullptr; int repeat_count=0; bool paused=true; unsigned last_run=0; void *user_data=nullptr; bool auto_delete=false; };
struct Harness {
 bool fail_object=false,fail_attr=false,fail_realloc=false,fail_timer=false,missing_display=false;
 unsigned assert_failures=0,freed=0,resumes=0;
 lv_obj_t object,existing,parent;
 lv_obj_t *old_children[1]={&existing};
 lv_obj_t *grown[2]={&existing,nullptr};
 Attr attr{1,old_children};
 lv_display_t display{old_children,1};
 lv_timer_t timer;
 int timer_ll_p=0;
 struct { bool timer_created=false; } state;
 constexpr unsigned get_instance_size(const lv_obj_class_t *) { return sizeof(lv_obj_t); }
 constexpr lv_obj_t *lv_malloc_zeroed(size_t) { return fail_object ? nullptr : &object; }
 constexpr void lv_free(lv_obj_t *p) { if(p==&object) ++freed; }
 constexpr void lv_obj_allocate_spec_attr(lv_obj_t *p) { if(!fail_attr) p->spec_attr=&attr; }
 constexpr lv_obj_t **lv_realloc(lv_obj_t **, size_t) { return fail_realloc ? nullptr : grown; }
 constexpr lv_display_t *lv_display_get_default() { return missing_display ? nullptr : &display; }
 constexpr int lv_display_get_horizontal_resolution(void *) { return 240; }
 constexpr int lv_display_get_vertical_resolution(void *) { return 240; }
 constexpr lv_timer_t *lv_ll_ins_head(int) { return fail_timer ? nullptr : &timer; }
 constexpr unsigned lv_tick_get() { return 1234; }
 constexpr void lv_timer_handler_resume() { ++resumes; }
'''
SCENARIOS = r'''
};
constexpr bool object_failures() {
 lv_obj_class_t cls;
 { Harness h; h.fail_object=true;
   if(h.lv_obj_class_create_obj(&cls,&h.parent)!=nullptr || h.freed!=0) return false; }
 { Harness h; h.fail_attr=true;
   if(h.lv_obj_class_create_obj(&cls,&h.parent)!=nullptr || h.freed!=1 || h.parent.spec_attr!=nullptr || h.assert_failures) return false; }
 { Harness h; h.parent.spec_attr=&h.attr; h.fail_realloc=true;
   if(h.lv_obj_class_create_obj(&cls,&h.parent)!=nullptr || h.freed!=1 || h.attr.child_cnt!=1 || h.attr.children!=h.old_children || h.old_children[0]!=&h.existing || h.assert_failures) return false; }
 { Harness h; h.parent.spec_attr=&h.attr;
   if(h.lv_obj_class_create_obj(&cls,&h.parent)!=&h.object || h.freed || h.attr.child_cnt!=2 || h.attr.children!=h.grown || h.grown[0]!=&h.existing || h.grown[1]!=&h.object || h.object.parent!=&h.parent || h.object.class_p!=&cls) return false; }
 { Harness h; h.fail_realloc=true;
   if(h.lv_obj_class_create_obj(&cls,nullptr)!=nullptr || h.freed!=1 || h.display.screen_cnt!=1 || h.display.screens!=h.old_children || h.assert_failures) return false; }
 { Harness h; h.missing_display=true;
   if(h.lv_obj_class_create_obj(&cls,nullptr)!=nullptr || h.freed!=1) return false; }
 return true;
}
constexpr bool timer_failures() {
 { Harness h; h.fail_timer=true;
   if(h.lv_timer_create(callback,33,nullptr)!=nullptr || h.assert_failures || h.resumes || h.state.timer_created) return false; }
 { Harness h; auto *t=h.lv_timer_create(callback,33,&h.parent);
   if(t!=&h.timer || h.assert_failures || h.resumes!=1 || !h.state.timer_created || t->period!=33 || t->timer_cb!=callback || t->repeat_count!=-1 || t->paused || t->last_run!=1234 || t->user_data!=&h.parent || !t->auto_delete) return false; }
 return true;
}
static_assert(object_failures(), "object allocation transaction failed");
static_assert(timer_failures(), "timer allocation recovery failed");
'''

class LvglAllocationSimulationTests(unittest.TestCase):
    def test_real_function_bodies_under_typed_allocation_failure_model(self):
        self.assertTrue(COMPILER.is_file(), 'required cross compiler missing; test cannot silently skip')
        spec = importlib.util.spec_from_file_location('overlay', ROOT/'scripts/generate_wall_e_lvgl_oom_overlay.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        vendor = ROOT/'managed_components/lvgl__lvgl'
        patched = module.patched_sources(vendor)
        names = [('src/core/lv_obj_class.c','lv_obj_t * lv_obj_class_create_obj('),
                 ('src/misc/lv_timer.c','lv_timer_t * lv_timer_create(')]
        with tempfile.TemporaryDirectory() as directory:
            for label, texts in [('baseline', {name:(vendor/name).read_text() for name,_ in names}), ('overlay',patched)]:
                source = PRELUDE + '\n'.join(function(texts[name],signature) for name,signature in names) + SCENARIOS
                cpp = Path(directory)/(label+'.cc')
                cpp.write_text(source)
                result = subprocess.run([str(COMPILER),'-std=c++20','-Wall','-Wextra','-Werror','-fsyntax-only',str(cpp)],capture_output=True,text=True)
                if label=='baseline':
                    self.assertNotEqual(result.returncode,0,'unfixed real bodies must fail the same fault scenarios')
                    self.assertIn('static assertion failed: timer allocation recovery failed',result.stderr)
                    self.assertIn('dereferencing a null pointer',result.stderr)
                else:
                    self.assertEqual(result.returncode,0,result.stderr)

if __name__ == '__main__': unittest.main()
