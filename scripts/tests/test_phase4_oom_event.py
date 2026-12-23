from pathlib import Path
import importlib.util, subprocess, tempfile, unittest
from test_wall_e_lvgl_allocation_simulation import function, COMPILER
ROOT=Path(__file__).resolve().parents[2]
PRE=r'''
#define NULL nullptr
#define LV_USE_EXT_DATA 0
#define LV_ASSERT_OBJ(...) do {} while(0)
#define LV_ARRAY_DEFAULT_CAPACITY 4
#define LV_LOG_WARN(...) do {} while(0)
#define LV_ASSERT_NULL(p) do { if(!(p)) ++assertions; } while(0)
using uint32_t=unsigned; using uint8_t=unsigned char;
using lv_event_cb_t=int; using lv_event_code_t=int;
struct lv_event_dsc_t { int cb=0,filter=0; void *user_data=nullptr; };
struct lv_array_t { uint8_t *data=nullptr; unsigned size=0,capacity=0,element_size=0; bool inner_alloc=false; };
struct lv_event_list_t { lv_array_t array; };
struct Attr { lv_event_list_t event_list; };
struct lv_obj_t { Attr *spec_attr=nullptr; };
enum lv_result_t { LV_RESULT_OK, LV_RESULT_INVALID };
struct Harness {
 int allocations=0,fail=0,freed=0,assertions=0;
 bool fail_attr=false; Attr attr;
 constexpr void lv_obj_allocate_spec_attr(lv_obj_t *p) { if(!fail_attr) p->spec_attr=&attr; }
 uint8_t old[16]{},fresh[64]{}; lv_event_dsc_t descriptor;
 constexpr lv_event_dsc_t *lv_malloc(unsigned) { return ++allocations==fail ? nullptr : &descriptor; }
 constexpr uint8_t *lv_realloc(uint8_t *,unsigned) { return ++allocations==fail ? nullptr : fresh; }
 constexpr void lv_free(lv_event_dsc_t *p) { if(p==&descriptor) ++freed; }
 constexpr void lv_free(uint8_t *) { ++freed; }
 constexpr unsigned event_array_size(lv_event_list_t *p) { return p->array.size; }
 constexpr void lv_memcpy(uint8_t *,const void *,unsigned) {}
 constexpr void lv_memzero(uint8_t *,unsigned) {}
 constexpr void lv_array_init(lv_array_t *a,unsigned c,unsigned e) { a->size=0; a->capacity=c; a->element_size=e; a->data=lv_realloc(nullptr,c*e); a->inner_alloc=true; if(!a->data) ++assertions; }
'''
POST=r'''
};
constexpr bool failures() {
 for(int fail=1;fail<=2;++fail) {
  Harness h; h.fail=fail; lv_event_list_t l;
  if(h.lv_event_add(&l,7,8,nullptr)!=nullptr || l.array.data || l.array.size || l.array.capacity || h.freed!=(fail==2) || h.assertions) return false;
  h.fail=0;
  if(h.lv_event_add(&l,7,8,nullptr)!=&h.descriptor || l.array.size!=1 || l.array.capacity!=1 || h.assertions) return false;
 }
 { Harness h; h.fail=2; lv_event_list_t l; l.array={h.old,1,1,sizeof(lv_event_dsc_t *),true};
  if(h.lv_event_add(&l,1,2,nullptr)!=nullptr || l.array.data!=h.old || l.array.size!=1 || l.array.capacity!=1 || h.freed!=1 || h.assertions) return false;
  h.fail=0;
  if(!h.lv_event_add(&l,1,2,nullptr) || l.array.size!=2 || l.array.capacity!=5 || h.assertions) return false; }
 { Harness h; lv_array_t a{h.old,1,1,4,true};
  if(!h.lv_array_resize(&a,0) || a.data || a.size || a.capacity || h.freed!=1 || h.allocations || h.assertions) return false; }
 { Harness h; h.fail_attr=true; lv_obj_t o;
  if(h.lv_obj_add_event_cb(&o,1,2,nullptr) || o.spec_attr || h.allocations) return false;
  h.fail_attr=false;
  if(h.lv_obj_add_event_cb(&o,1,2,nullptr)!=&h.descriptor || !o.spec_attr) return false; }
 return true;
}
static_assert(failures(), "event transaction must preserve old list and recover");
'''
class Phase4OomEventTests(unittest.TestCase):
 def test_actual_event_and_array_bodies(self):
  spec=importlib.util.spec_from_file_location('overlay',ROOT/'scripts/generate_wall_e_lvgl_oom_overlay.py')
  m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
  root=ROOT/'managed_components/lvgl__lvgl'; patched=m.patched_sources(root)
  names=[('src/misc/lv_array.c','bool lv_array_resize('),('src/misc/lv_array.c','lv_result_t lv_array_push_back('),('src/misc/lv_event.c','lv_event_dsc_t * lv_event_add('),('src/core/lv_obj_event.c','lv_event_dsc_t * lv_obj_add_event_cb(')]
  self.assertTrue(COMPILER.is_file())
  with tempfile.TemporaryDirectory() as d:
   for label in ['baseline','overlay']:
    texts={k:(root/k).read_text() for k,_ in names} if label=='baseline' else {k:patched.get(k,(root/k).read_text()) for k,_ in names}
    source=PRE+'\n'.join(function(texts[k],sig) for k,sig in names)+POST
    p=Path(d)/(label+'.cc'); p.write_text(source)
    r=subprocess.run([str(COMPILER),'-std=c++20','-Wall','-Wextra','-Werror','-fsyntax-only',str(p)],capture_output=True,text=True)
    print(label,'exit',r.returncode,r.stderr)
    if label=='baseline':
     self.assertNotEqual(r.returncode,0); self.assertIn('static_assert',r.stderr)
    else: self.assertEqual(r.returncode,0,r.stderr)
if __name__=='__main__': unittest.main()
