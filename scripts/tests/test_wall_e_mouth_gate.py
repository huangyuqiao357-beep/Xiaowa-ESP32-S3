"""Production value policy compile-time test, not audio/session/hardware proof."""
from pathlib import Path
import tempfile,subprocess,unittest
from test_wall_e_expressions import ROOT,TOOLS
class MouthGateTests(unittest.TestCase):
 def test_conservative_playback_policy(self):
  code=r'''
#include "wall_e_mouth_gate.h"
using G=WallEFace::MouthGate; using A=DisplayActivity;
constexpr bool policy(){
 G g; g.Observe(A::PlaybackStarted); if(g.Allowed()) return false;
 g.Observe(A::ReplyQueued); if(g.Allowed()) return false;
 // Decoder reset/empty queue may report drain before the first TTS sample.
 g.Observe(A::PlaybackDrained); if(g.Allowed()) return false;
 g.Observe(A::PlaybackStarted); if(!g.Allowed()) return false;
 g.Observe(A::ReplyStopped); if(g.Allowed()) return false;
 g.Observe(A::PlaybackStarted); if(g.Allowed()) return false;
 g.Observe(A::PlaybackDrained); g.Observe(A::ReplyQueued);
 g.Observe(A::PlaybackStarted); if(!g.Allowed()) return false;
 g.Observe(A::Cancel); g.Observe(A::ReplyQueued); g.Observe(A::PlaybackStarted);
 if(g.Allowed()) return false;
 g.Observe(A::PlaybackDrained); g.Observe(A::PlaybackStarted); if(g.Allowed())return false;
 g.Observe(A::ReplyQueued);g.Observe(A::PlaybackStarted);if(!g.Allowed())return false;
 g.Observe(A::ReplyQueued);g.Observe(A::PlaybackStarted);if(g.Allowed())return false;
 g.Observe(A::Sleep);return !g.Allowed();
}
static_assert(policy(),"unconfirmed, stopped, cancelled or overlapping playback animated");
'''
  with tempfile.TemporaryDirectory() as d:
   p=Path(d)/'gate.cc';p.write_text(code)
   c=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-Wall','-Wextra','-Werror','-c',str(p),'-I',str(ROOT/'main'),'-I',str(ROOT/'main/boards/wall-e-s3'),'-o',str(p.with_suffix('.o'))],capture_output=True,text=True)
   self.assertEqual(c.returncode,0,c.stderr)
