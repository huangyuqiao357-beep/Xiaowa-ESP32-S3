import pathlib
import re
import unittest
import subprocess
import tempfile
import os

ROOT = pathlib.Path(__file__).resolve().parents[2]

class DisplayLockContractTests(unittest.TestCase):
    def test_runtime_guards_fail_closed(self):
        for name in ('main/display/lcd_display.cc', 'main/display/lvgl_display/lvgl_display.cc'):
            text = (ROOT / name).read_text(encoding='utf-8')
            for match in re.finditer(r'DisplayLockGuard lock\([^;]+;', text):
                following = re.sub(r'//[^\n]*', '', text[match.end():]).lstrip()
                self.assertRegex(following, r'^if \(!lock(?:\s*\|\|[^)]*)?\)\s*\{(?:\s*\(void\)esp_timer_start_once\([^;]+;)?\s*return(?: false)?;',
                                 f'{name}: unchecked guard at offset {match.start()}')

    def test_bounded_runtime_wait(self):
        text = (ROOT / 'main/display/display.h').read_text(encoding='utf-8')
        self.assertIn('int timeout_ms = 30000', text)
        self.assertIn('display_->Lock(timeout_ms)', text)
        self.assertNotIn('Lock(30000)', text)
        for name in ('main/display/lcd_display.cc', 'main/display/lvgl_display/lvgl_display.cc'):
            runtime = (ROOT / name).read_text(encoding='utf-8')
            waits = re.findall(r'DisplayLockGuard lock\((?:this|display), (\d+)\)', runtime)
            self.assertTrue(waits)
            self.assertTrue(all(int(wait) in (1, 1000) for wait in waits))
            self.assertNotRegex(runtime, r'DisplayLockGuard lock\((?:this|display)\)')

    def test_actual_guard_compile_time_failure_and_success(self):
        # Compile-time execution of the extracted production guard, with only
        # constexpr qualifiers added. This is not an RTOS/timing simulation.
        compiler = os.environ.get('DISPLAY_TEST_CXX',
            __import__('shutil').which('xtensa-esp32s3-elf-g++') or 'xtensa-esp32s3-elf-g++')
        if not pathlib.Path(compiler).exists():
            self.skipTest('Set DISPLAY_TEST_CXX to a C++20 compiler')
        text = (ROOT / 'main/display/display.h').read_text(encoding='utf-8')
        guard = text.split('class DisplayLockGuard {', 1)[1].split('class NoDisplay', 1)[0]
        guard = 'class DisplayLockGuard {' + guard
        guard = guard.replace('explicit DisplayLockGuard(', 'constexpr explicit DisplayLockGuard(')
        guard = guard.replace('~DisplayLockGuard()', 'constexpr ~DisplayLockGuard()')
        guard = guard.replace('explicit operator bool()', 'constexpr explicit operator bool()')
        source = r"""
#define ESP_LOGD(...) ((void)0)
struct Display {
    bool outcome; int waits = -1; int unlocks = 0; int locks = 0;
    constexpr bool Lock(int timeout) { ++locks; waits = timeout; return outcome; }
    constexpr void Unlock() { ++unlocks; }
};
""" + guard + r"""
constexpr bool check(bool success, int timeout) {
    Display display{success};
    { DisplayLockGuard guard(&display, timeout);
      if (static_cast<bool>(guard) != success || display.unlocks != 0) return false;
    }
    return display.waits == timeout && display.locks == 1 && display.unlocks == int(success);
}
constexpr bool check_default() {
    Display display{false};
    { DisplayLockGuard guard(&display); if (guard) return false; }
    return display.waits == 30000 && display.unlocks == 0;
}
static_assert(check(false, 1));
static_assert(check(true, 1));
static_assert(check(false, 1000));
static_assert(check(true, 1000));
static_assert(check_default());
"""
        with tempfile.TemporaryDirectory() as directory:
            src = pathlib.Path(directory) / 'guard.cc'
            src.write_text(source, encoding='utf-8')
            result = subprocess.run([compiler, '-std=c++20', '-fsyntax-only', str(src)],
                                    capture_output=True, text=True)
            self.assertEqual(0, result.returncode, result.stdout + result.stderr)

    def test_preview_expiry_retries_actual_callback(self):
        compiler = os.environ.get('DISPLAY_TEST_CXX',
            __import__('shutil').which('xtensa-esp32s3-elf-g++') or 'xtensa-esp32s3-elf-g++')
        if not pathlib.Path(compiler).exists():
            self.skipTest('Set DISPLAY_TEST_CXX to a C++20 compiler')
        text = (ROOT / 'main/display/lcd_display.cc').read_text(encoding='utf-8')
        callback = text.split('esp_timer_create_args_t preview_timer_args = {', 1)[1]
        callback = callback.split('[](void* arg) {', 1)[1].split('            },', 1)[0]
        source = r"""
struct Timer { bool active = false; int delay = 0; int calls = 0; };
constexpr int esp_timer_start_once(Timer* timer, int delay) {
    ++timer->calls;
    if (timer->active) return -1; // Already-active timer must keep its new deadline.
    timer->active = true; timer->delay = delay; return 0;
}
struct LcdDisplay {
    Timer timer; Timer* preview_timer_ = &timer;
    bool lock_ok = false; int hidden = 0; int waits = 0;
    constexpr void SetPreviewImage(decltype(nullptr)) { ++hidden; }
};
struct DisplayLockGuard {
    LcdDisplay* display;
    constexpr DisplayLockGuard(LcdDisplay* value, int wait) : display(value) { value->waits = wait; }
    constexpr explicit operator bool() const { return display->lock_ok; }
};
constexpr void expire(void* arg) {
""" + callback + r"""
}
constexpr bool retry_then_hide() {
    LcdDisplay display;
    expire(&display);
    if (display.hidden || !display.timer.active || display.timer.delay != 20000 || display.waits != 1) return false;
    display.timer.active = false; // One-shot callback fires again.
    display.lock_ok = true;
    expire(&display);
    return display.hidden == 1 && display.timer.calls == 1;
}
constexpr bool already_active() {
    LcdDisplay display;
    display.timer.active = true; display.timer.delay = 5000000;
    expire(&display);
    return display.hidden == 0 && display.timer.calls == 1 && display.timer.delay == 5000000;
}
static_assert(retry_then_hide());
static_assert(already_active());
"""
        with tempfile.TemporaryDirectory() as directory:
            src = pathlib.Path(directory) / 'preview_expiry.cc'
            src.write_text(source, encoding='utf-8')
            result = subprocess.run([compiler, '-std=c++26', '-fsyntax-only', str(src)],
                                    capture_output=True, text=True)
            self.assertEqual(0, result.returncode, result.stdout + result.stderr)

    def test_setup_marked_only_after_lock(self):
        text = (ROOT / 'main/display/lcd_display.cc').read_text(encoding='utf-8')
        bodies = text.split('void LcdDisplay::SetupUI() {')[1:]
        self.assertEqual(2, len(bodies))
        for body in bodies:
            body = body.split('\nvoid ', 1)[0]
            self.assertLess(body.index('if (!lock)'), body.index('Display::SetupUI()'))
            self.assertLess(body.index('lv_label_set_text'), body.index('Display::SetupUI()'))

if __name__ == '__main__':
    unittest.main()
