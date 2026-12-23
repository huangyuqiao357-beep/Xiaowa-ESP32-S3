"""Compile-time tests of production value reducer; not native concurrency/hardware."""
from pathlib import Path
import subprocess,tempfile,unittest
from test_wall_e_expressions import ROOT,TOOLS

class OrderedStateTests(unittest.TestCase):
    def test_actual_ordered_reducer(self):
        code=r'''
#include "wall_e_ordered_state.h"
using namespace WallEFace; using A=DisplayActivity; using E=Expression;
constexpr bool short_reply() {
 OrderedState s; E out=E::Normal;
 s.SubmitActivity(A::ReplyQueued); s.SubmitActivity(A::PlaybackStarted);
 s.SubmitActivity(A::ReplyStopped);
 if(s.Current()!=E::Speaking) return false;
 s.SubmitActivity(A::PlaybackDrained); s.SubmitActivity(A::Listening);
 return s.Consume(out) && out==E::Listening && !s.Consume(out);
}
constexpr bool generations() {
 OrderedState s; auto e=s.Epoch(); s.SubmitActivity(A::ReplyQueued); auto g=s.Generation();
 s.SubmitActivity(A::Cancel); s.SubmitActivity(A::ReplyQueued);
 if(s.SubmitStampedActivity(A::PlaybackStarted,e,g)) return false;
 if(s.SubmitStampedActivity(A::PlaybackDrained,e+1,s.Generation())) return false;
 if(!s.SubmitStampedActivity(A::PlaybackStarted,e,s.Generation())) return false;
 if(s.Current()!=E::Speaking) return false;
 s.Close(); E out=E::Normal;
 return !s.SubmitActivity(A::ReplyQueued) && !s.Consume(out);
}
constexpr bool overflow() {
 OrderedState s; E out=E::Normal;
 for(int i=0;i<100;i++) {
  s.SubmitActivity(A::ReplyQueued); s.SubmitActivity(A::PlaybackStarted);
  s.SubmitActivity(A::ReplyStopped); s.SubmitActivity(A::PlaybackDrained);
 }
 s.SubmitActivity(A::Listening);
 return s.OverflowCount()>0 && s.Sequence()==401 && s.Consume(out) && out==E::Listening && !s.Consume(out);
}
constexpr bool unified() {
 OrderedState s; E out=E::Normal;
 s.SubmitActivity(A::Thinking); s.SubmitMood(E::Happy); s.SubmitExpression(E::Angry);
 if(s.Sequence()!=3 || !s.Consume(out) || out!=E::Angry) return false;
 s.SubmitActivity(A::Listening);
 return s.Consume(out) && out==E::Listening;
}
static_assert(short_reply(),"reply tail or latest state lost");
static_assert(generations(),"old generation or closed entry accepted");
static_assert(overflow(),"overflow dropped semantics or replay duplicated");
static_assert(unified(),"mood/direct/activity ordering split");
static_assert(sizeof(OrderedState)<2048,"large permanent buffer");
'''
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'ordered.cc'; p.write_text(code)
            r=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-Wall','-Wextra','-Werror','-c',str(p),'-I',str(ROOT/'main'),'-I',str(ROOT/'main/boards/wall-e-s3'),'-o',str(p.with_suffix('.o'))],capture_output=True,text=True)
            self.assertEqual(r.returncode,0,r.stderr)
