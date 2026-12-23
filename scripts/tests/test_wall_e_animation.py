"""Offline production-header animation checks; no hardware claims."""
import subprocess
import tempfile
import unittest
from pathlib import Path
from test_wall_e_expressions import TOOLS, reference

ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / 'main/boards/wall-e-s3/wall_e_face_animation.h'
DRIVER = r'''
#include "wall_e_face_animation.h"
#include <array>
using namespace WallEFace;
constexpr bool Timeline() {
 Animator a(42), b(42);
 bool blink=false, left=false, right=false, mouth_open=false, mouth_closed=false;
 for (uint64_t t=0;t<60000;t+=10) {
   auto p=a.Sample(Expression::Normal,t,false);
   if(p!=b.Sample(Expression::Normal,t,false)) return false;
   if(p.closure==255) blink=true;
   if(p.gaze<0) left=true;
   if(p.gaze>0) right=true;
   if(p.gaze < -8 || p.gaze > 8 || p.mouth) return false;
 }
 if(!blink || !left || !right) return false;
 for(uint64_t t=60000;t<62000;t+=10) {
   auto p=a.Sample(Expression::Speaking,t,true);
   if(p.mouth==255) mouth_open=true;
   if(p.mouth==0) mouth_closed=true;
 }
 if(!mouth_open || !mouth_closed) return false;
 if(a.Sample(Expression::Speaking,62000,false).mouth!=0) return false;
 if(a.Sample(Expression::Happy,62010,true)!=AnimationPose{}) return false;
 if(a.Sample(Expression::Normal,62020,false)!=AnimationPose{}) return false;
 auto delayed=a.Sample(Expression::Normal,UINT64_MAX-1000,false);
 if(delayed.gaze || delayed.closure) return false;
 return a.Sample(Expression::Normal,1,false)==AnimationPose{};
}
static_assert(Timeline(), "deterministic bounded animation timeline");
static_assert(animation_detail::Ease(0,100)==0);
static_assert(animation_detail::Ease(50,100)==127);
static_assert(animation_detail::Ease(100,100)==255);
static_assert(animation_detail::Ease(UINT64_MAX,100)==255);
constexpr bool ResetAndSmooth() {
 Animator a(42), b(43);
 bool different=false;
 auto previous=a.Sample(Expression::Normal,0,false);
 b.Sample(Expression::Normal,0,false);
 for(uint64_t t=1;t<12000;++t) {
  auto p=a.Sample(Expression::Normal,t,false);
  auto q=b.Sample(Expression::Normal,t,false);
  if(p!=q) different=true;
  int closure_delta=static_cast<int>(p.closure)-previous.closure;
  int gaze_delta=p.gaze-previous.gaze;
  if(closure_delta>5 || closure_delta< -5 || gaze_delta>1 || gaze_delta< -1) return false;
  previous=p;
 }
 a.ResetSeed(42);
 Animator c(42);
 for(uint64_t t=0;t<12000;t+=33)
  if(a.Sample(Expression::Normal,t,false)!=c.Sample(Expression::Normal,t,false)) return false;
 // A prohibited mouth closes in the very same sample; restart begins closed.
 a.Sample(Expression::Speaking,12000,true);
 if(a.Sample(Expression::Speaking,12200,true).mouth!=255) return false;
 if(a.Sample(Expression::Speaking,12201,false).mouth!=0) return false;
 if(a.Sample(Expression::Speaking,12202,true).mouth!=0) return false;
 return different;
}
static_assert(ResetAndSmooth(), "seed/reset and smoothness");
constexpr bool Invalid() {
 uint16_t p=0xCAFE;
 return !RenderAnimated(Expression::Normal,{},nullptr,kPixelCount) &&
 !RenderAnimated(Expression::Speaking,{},&p,1) && p==0xCAFE &&
 !RenderAnimated(static_cast<Expression>(99),{},&p,kPixelCount) && p==0xCAFE;
}
static_assert(Invalid());
constexpr auto Frames() {
 std::array<std::array<uint16_t,kPixelCount+2>,15> frames{};
 for(size_t i=0;i<15;++i) {
   frames[i].front()=0x1234; frames[i].back()=0x5678;
   Expression e=i<8?static_cast<Expression>(i):Expression::Normal;
   AnimationPose p{};
   if(i>0 && i<7) p={255,-8,255};
   if(i==7) p.mouth=255;
   if(i==8) p.closure=255;
   if(i==9) p.gaze=-8;
   if(i==10) p.gaze=8;
   if(i==11) p={128,4,0};
   if(i>=12) {e=Expression::Speaking;p.mouth=static_cast<uint8_t>((i-12)*127);}
   RenderAnimated(e,p,frames[i].data()+1,kPixelCount);
 }
 return frames;
}
extern "C" __attribute__((used,section(".animation"))) const auto frames=Frames();
extern "C" AnimationPose runtime_sample(Animator& a,Expression e,uint64_t t,bool s) {return a.Sample(e,t,s);}
extern "C" bool runtime_render(Expression e,const AnimationPose& p,uint16_t* b,size_t n) {return RenderAnimated(e,p,b,n);}
'''

class AnimationTests(unittest.TestCase):
 def test_production_timelines_and_framebuffers(self):
  with tempfile.TemporaryDirectory() as d:
   d=Path(d); cpp=d/'test.cc'; obj=d/'test.o'; raw=d/'test.bin'
   cpp.write_text(DRIVER)
   result=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-O2','-Wall','-Wextra','-Werror','-fconstexpr-ops-limit=200000000','-c',str(cpp),'-I',str(HEADER.parent),'-o',str(obj)],capture_output=True,text=True)
   self.assertEqual(result.returncode,0,result.stderr)
   subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-objcopy.exe'),'-O','binary','--only-section=.animation',str(obj),str(raw)],check=True)
   data=raw.read_bytes()
   symbols=subprocess.check_output([str(TOOLS/'xtensa-esp32s3-elf-nm.exe'),'-u',str(obj)],text=True)
  self.assertEqual(len(data),15*32596)
  frames=[]
  for i in range(15):
   f=data[i*32596:(i+1)*32596]
   self.assertEqual(f[:2],b'\x34\x12'); self.assertEqual(f[-2:],b'\x78\x56')
   frames.append(f[2:-2])
  for i,name in enumerate(('NORMAL','HAPPY','SURPRISED','ANGRY','SLEEPY','THINKING','LISTENING','SPEAKING')):
   self.assertEqual(frames[i],reference(name),name)
  self.assertNotEqual(frames[8],frames[0]);self.assertNotEqual(frames[9],frames[10])
  self.assertNotEqual(frames[12],frames[7]);self.assertNotEqual(frames[12],frames[13])
  import struct
  for f in frames: self.assertLessEqual(set(struct.unpack('<16296H',f)),{0,0xFFFF,0x07FF,0xF800,0xFFE0})
  for name in ('malloc','calloc','realloc','free','_Zn','delay','vTaskDelay'): self.assertNotIn(name,symbols)

if __name__=='__main__': unittest.main()


