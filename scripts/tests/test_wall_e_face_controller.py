"""Compile and inspect the actual pure UI controller; never changes device state."""
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_wall_e_expressions import ROOT, TOOLS


class DisplayControllerTests(unittest.TestCase):
    def test_turn_priority_tail_drain_sleep_and_repeated_switches(self):
        header=ROOT/'main/boards/wall-e-s3/wall_e_face_controller.h'
        self.assertTrue(header.is_file(), 'Display-layer controller missing')
        driver=r'''
#include <array>
#include "wall_e_face_controller.h"
using A=DisplayActivity;
using E=WallEFace::Expression;
constexpr bool Scenario() {
    WallEFace::Controller c;
    if(c.Current()!=E::Normal) return false;
    c.OnActivity(A::PlaybackStarted); // A popup is not a TTS reply.
    if(c.Current()!=E::Normal) return false;
    c.OnActivity(A::Listening); c.SetMood(E::Angry);
    if(c.Current()!=E::Listening) return false;
    c.OnActivity(A::Thinking);
    if(c.Current()!=E::Thinking) return false;
    c.OnActivity(A::ReplyQueued); c.SetMood(E::Happy);
    if(c.Current()!=E::Thinking) return false;
    c.OnActivity(A::PlaybackStarted);
    if(c.Current()!=E::Happy) return false;
    c.SetMood(E::Surprised);
    if(c.Current()!=E::Surprised) return false;
    c.SetMood(E::Angry);
    if(c.Current()!=E::Angry) return false;
    c.SetMood(E::Normal);
    if(c.Current()!=E::Speaking) return false;
    c.OnActivity(A::ReplyStopped); c.OnActivity(A::Listening);
    if(c.Current()!=E::Speaking) return false; // TTS-stop must keep queued tail.
    c.OnActivity(A::PlaybackDrained);
    if(c.Current()!=E::Listening) return false;
    c.OnActivity(A::Idle); c.OnActivity(A::Sleep);
    if(c.Current()!=E::Sleepy) return false;
    c.OnActivity(A::Listening);
    if(c.Current()!=E::Listening) return false;
    c.OnActivity(A::Cancel); c.OnActivity(A::PlaybackStarted);
    if(c.Current()!=E::Normal) return false; // A stale playback bit is harmless.
    c.SetMood(E::Angry);
    if(c.Current()!=E::Normal) return false; // Ignore a late out-of-turn mood.
    c.OnActivity(A::ReplyQueued); c.OnActivity(A::ReplyStopped); c.OnActivity(A::Idle);
    if(c.Current()!=E::Thinking) return false; // PCM queued, not output yet.
    c.OnActivity(A::PlaybackStarted);
    if(c.Current()!=E::Speaking) return false;
    c.OnActivity(A::PlaybackDrained);
    if(c.Current()!=E::Normal) return false;
    for(int i=0;i<10000;++i) {
        c.OnActivity(A::Thinking); c.OnActivity(A::ReplyQueued);
        c.OnActivity(A::PlaybackStarted); c.OnActivity(A::ReplyStopped);
        c.OnActivity(A::Idle); c.OnActivity(A::PlaybackDrained);
        if(c.Current()!=E::Normal) return false;
    }
    return true;
}
static_assert(Scenario(), "UI event priority/drain contract failed");
static_assert(!ShouldReportUiPlayback(true,0), "notification popup is not reply content");
static_assert(ShouldReportUiPlayback(true,42), "tagged notification content must be shown");
static_assert(ShouldReportUiPlayback(false,0), "ordinary TTS uses playback id zero");
extern "C" __attribute__((used,section(".ui_result"))) const unsigned char passed=0xA5;
'''
        with tempfile.TemporaryDirectory() as directory:
            folder=Path(directory);cpp=folder/'controller.cc';obj=folder/'controller.o';raw=folder/'result.bin'
            cpp.write_text(driver,encoding='utf-8')
            result=subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-g++.exe'),'-std=c++17','-O2',
                                   '-Wall','-Wextra','-Werror','-c',str(cpp),'-I',str(header.parent),
                                   '-I',str(ROOT/'main'),'-o',str(obj)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
            subprocess.run([str(TOOLS/'xtensa-esp32s3-elf-objcopy.exe'),'-O','binary',
                            '--only-section=.ui_result',str(obj),str(raw)],check=True)
            self.assertEqual(raw.read_bytes(),b'\xA5')


if __name__=='__main__': unittest.main()
