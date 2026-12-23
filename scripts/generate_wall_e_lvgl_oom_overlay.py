"""Generate build-local overlays for the pinned LVGL 9.5.0 OOM fixes.
Never changes managed_components. Dependency drift fails closed for review.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re

PIN_FILE = Path(__file__).with_name('wall_e_lvgl_oom_pins.json')

def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError('LVGL patch anchor changed or ambiguous: ' + old[:80])
    return text.replace(old, new, 1)

def patched_sources(root):
    pins = json.loads(PIN_FILE.read_text())
    result = {}
    for relative, expected in pins.items():
        raw = (root / relative).read_bytes()
        if hashlib.sha256(raw).hexdigest() != expected:
            raise ValueError('Unreviewed LVGL source: ' + relative)
        result[relative] = raw.decode().replace('\r\n', '\n')
    key = 'src/core/lv_obj_class.c'
    text = result[key]
    text = replace_once(text, '        LV_ASSERT_MALLOC(screens);\n', '')
    text = replace_once(text, '        disp->screen_cnt++;',
                        '        LV_ASSERT_MALLOC(screens);\n\n        disp->screen_cnt++;')
    text = replace_once(text, '''        parent->spec_attr->child_cnt++;
        parent->spec_attr->children = lv_realloc(parent->spec_attr->children,
                                                 sizeof(lv_obj_t *) * parent->spec_attr->child_cnt);
        parent->spec_attr->children[parent->spec_attr->child_cnt - 1] = obj;''', '''        if(parent->spec_attr == NULL) {
            lv_free(obj);
            return NULL;
        }
        /*Publish only after realloc succeeds: failure preserves existing children.*/
        lv_obj_t ** children = lv_realloc(parent->spec_attr->children,
                                         sizeof(lv_obj_t *) * (parent->spec_attr->child_cnt + 1));
        if(children == NULL) {
            lv_free(obj);
            return NULL;
        }
        parent->spec_attr->children = children;
        parent->spec_attr->child_cnt++;
        children[parent->spec_attr->child_cnt - 1] = obj;''')
    result[key] = text
    for key, pointer in [('src/core/lv_obj.c', 'obj->spec_attr'), ('src/misc/lv_timer.c', 'new_timer')]:
        text = result[key]
        indent = '        ' if pointer == 'obj->spec_attr' else '    '
        check = f'{indent}if({pointer} == NULL) return' + (';' if pointer == 'obj->spec_attr' else ' NULL;')
        assertion = f'{indent}LV_ASSERT_MALLOC({pointer});'
        result[key] = replace_once(text, assertion + '\n' + check, check + '\n' + assertion)
    key = 'src/core/lv_obj_event.c'
    result[key] = replace_once(result[key],
        '    return lv_event_add(&obj->spec_attr->event_list, event_cb, filter, user_data);',
        '    if(obj->spec_attr == NULL) return NULL;\n    return lv_event_add(&obj->spec_attr->event_list, event_cb, filter, user_data);')
    # Event registration has a result; do not publish a descriptor until storage exists.
    key = 'src/misc/lv_event.c'
    text = result[key]
    text = replace_once(text, '    lv_event_dsc_t * dsc = lv_malloc(sizeof(lv_event_dsc_t));\n    LV_ASSERT_NULL(dsc);',
                        '    lv_event_dsc_t * dsc = lv_malloc(sizeof(lv_event_dsc_t));\n    if(dsc == NULL) return NULL;\n    LV_ASSERT_NULL(dsc);')
    text = replace_once(text, '        lv_array_init(&list->array, 1, sizeof(lv_event_dsc_t *));', '        lv_array_t array = {0};\n        array.element_size = sizeof(lv_event_dsc_t *);\n        array.inner_alloc = true;\n        if(!lv_array_resize(&array, 1)) {\n            lv_free(dsc);\n            return NULL;\n        }\n        list->array = array;')
    text = replace_once(text, '    lv_array_push_back(&list->array, &dsc);', '    if(lv_array_push_back(&list->array, &dsc) != LV_RESULT_OK) {\n        lv_free(dsc);\n        return NULL;\n    }')
    result[key] = text
    key = 'src/misc/lv_array.c'
    text = result[key]
    # realloc(p, 0) can free p and return NULL; commit empty state explicitly.
    text = replace_once(text, '    uint8_t * data = lv_realloc(array->data, new_capacity * array->element_size);', '    if(new_capacity == 0) {\n        lv_free(array->data);\n        array->data = NULL;\n        array->size = 0;\n        array->capacity = 0;\n        return true;\n    }\n    uint8_t * data = lv_realloc(array->data, new_capacity * array->element_size);')
    text = replace_once(text, '    LV_ASSERT_NULL(data);\n\n    if(data == NULL) return false;',
                        '    if(data == NULL) return false;\n    LV_ASSERT_NULL(data);')
    result[key] = text
    return result

def generate(root, output):
    for relative, text in patched_sources(root).items():
        source = root / relative
        # Keep quoted headers resolved against their original source directory.
        text = re.sub(r'^#include "([^"]+)"', lambda m: '#include "' + (source.parent / m[1]).resolve().as_posix() + '"', text, flags=re.M)
        target = output / source.name
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.exists() or target.read_text() != text:
            target.write_text(text, encoding='utf-8', newline='\n')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    generate(args.root, args.output)
