from pathlib import Path
import tempfile, subprocess, unittest
from test_wall_e_expressions import ROOT, TOOLS
class DisplayDeadlineTests(unittest.TestCase):
 def test_actual_deadline(self):
  code=r'''
#include "display/display_deadline.h"
#include "display/display_intent_flags.h"
constexpr bool deadlines() {
 DisplayDeadline d;
 auto a=d.Arm(100,30); if(d.Expired(a,129)) return false;
 auto b=d.Arm(120,50);
 if(d.Expired(a,500)||d.Expired(b,169)||!d.Expired(b,170)) return false;
 d.Cancel(); return !d.Expired(b,500);
}
constexpr bool mailbox() {
 DisplayIntentFlags m;
 m.SubmitStatus(); m.SubmitNotification(); m.SubmitStatus();
 if(m.Take()!=DisplayIntentFlags::Status || m.Take()!=0) return false;
 m.SubmitPreview(); m.SubmitPreview(); // image then nullptr replaces payload, still dirty
 auto batch=m.Take(); m.SubmitStatus(); // producer races after consumer swap
 return batch==DisplayIntentFlags::Preview && m.Take()==DisplayIntentFlags::Status;
}
static_assert(mailbox(),"replacement, cancellation or consumer overlap lost intent");
static_assert(deadlines(),"stale expiry or lost deadline");
'''
  with tempfile.TemporaryDirectory() as d:
   p=Path(d)/'deadline.cc';p.write_text(code)
   c=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-Werror','-c',str(p),'-I',str(ROOT/'main'),'-o',str(p.with_suffix('.o'))],capture_output=True,text=True)
   self.assertEqual(c.returncode,0,c.stderr)
 def test_retained_shutdown_actual_body(self):
  source=(ROOT/'main/boards/wall-e-s3/wall_e_display.cc').read_text()
  marker='DisplayCloseResult WallEDisplay::Shutdown(uint32_t timeout_ms)'
  self.assertIn(marker,source)
  body=source.split(marker,1)[1].split('\n}',1)[0]+'\n}'
  code='''#include <cstdint>
enum class DisplayCloseResult { NotSupportedRetained };
struct WallEDisplay { constexpr DisplayCloseResult Shutdown(uint32_t timeout_ms); };
constexpr DisplayCloseResult WallEDisplay::Shutdown(uint32_t timeout_ms)'''+body+'''
constexpr bool retained(){ WallEDisplay d; return d.Shutdown(1)==DisplayCloseResult::NotSupportedRetained && d.Shutdown(0)==DisplayCloseResult::NotSupportedRetained; }
static_assert(retained(),"must retain in partial-init and repeated close");'''
  with tempfile.TemporaryDirectory() as d:
   p=Path(d)/'close.cc';p.write_text(code)
   c=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-Werror','-c',str(p),'-o',str(p.with_suffix('.o'))],capture_output=True,text=True)
   self.assertEqual(c.returncode,0,c.stderr)

 def test_power_clear_does_not_erase_newer_subtitle(self):
  source=(ROOT/'main/boards/wall-e-s3/wall_e_display.cc').read_text()
  body=source.split('void WallEDisplay::SetPowerSaveMode(bool on)',1)[1].split('\n}',1)[0]+'\n}'
  service=source.split('void WallEDisplay::ServiceIntents()',1)[1]
  deferred=next((line.strip() for line in service.splitlines() if 'if (power_dirty)' in line),'')
  code=r'''namespace std { struct mutex {}; template<class T> struct lock_guard { constexpr lock_guard(T&) {} }; }
struct SpiLcdDisplay { int subtitle=0; constexpr void SetChatMessage(const char*,const char* s) { subtitle=*s?1:0; } };
struct WallEDisplay : SpiLcdDisplay {
 std::mutex intent_mutex_; bool power_value_=false,power_dirty_=false;
 constexpr void SetEmotion(const char*) {}
 constexpr void SetPowerSaveMode(bool on);
 constexpr void ServicePower() { bool power_dirty=power_dirty_; bool power=power_value_;'''+deferred+r''' }
};
constexpr void WallEDisplay::SetPowerSaveMode(bool on)'''+body+r'''
constexpr bool ordering() { WallEDisplay d; d.SetChatMessage("assistant","old"); d.SetPowerSaveMode(true); d.SetChatMessage("assistant","new"); d.ServicePower(); return d.subtitle==1; }
static_assert(ordering(),"deferred power clear erased newer subtitle");
'''
  with tempfile.TemporaryDirectory() as d:
   p=Path(d)/'power.cc';p.write_text(code)
   c=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-c',str(p),'-o',str(p.with_suffix('.o'))],capture_output=True,text=True)
   self.assertEqual(c.returncode,0,c.stderr)

 def test_timer_failure_routes_to_inherited_api_before_queue(self):
  source=(ROOT/'main/boards/wall-e-s3/wall_e_display.cc').read_text()
  header=(ROOT/'main/boards/wall-e-s3/wall_e_display.h').read_text()
  self.assertIn('service_available_{false}',header)
  setup=source.split('void WallEDisplay::SetupUI()',1)[1].split('void WallEDisplay::SetEmotion',1)[0]
  self.assertLess(setup.index('if (!refresh_timer_)'),setup.index('service_available_.store(true)'))
  for name in ('SetStatus','ShowNotification','SetPreviewImage','SetHideSubtitle','UpdateStatusBar','SetTextFont','SetTheme'):
   signatures=[m for m in __import__('re').finditer(r'(?:void|bool) WallEDisplay::'+name+r'\([^\n]*\) \{',source)]
   for m in signatures:
    # String notification overload simply delegates to guarded char overload.
    if 'std::string&' in m.group(): continue
    first=source[m.end():].strip().splitlines()[0]
    self.assertIn('!service_available_.load()',first,name)
    self.assertIn('SpiLcdDisplay::'+name,first,name)
