"""Execute actual scheduled TTS callback bodies with the real pure controller.

The harness models external state/audio/Board boundaries, not application UI
logic. No ESP-IDF build or target execution is needed: constexpr assertions
are evaluated by the existing Xtensa compiler.
"""
from pathlib import Path
import re
import subprocess
import tempfile
import unittest
from test_wall_e_expressions import ROOT, TOOLS


def block_after(text, marker):
    start = text.index(marker) + len(marker)
    depth = 1
    for end in range(start, len(text)):
        depth += (text[end] == '{') - (text[end] == '}')
        if depth == 0:
            return text[start:end]
    raise AssertionError('Unclosed source block: ' + marker)


class ReplySessionTests(unittest.TestCase):
    def test_actual_tts_callbacks_survive_coalesced_state_events(self):
        source = (ROOT / 'main/application.cc').read_text(encoding='utf-8')
        tts = source[source.index('strcmp(type->valuestring, "tts")'):]
        start = block_after(tts, 'Schedule([this]() {')
        stop = block_after(tts[tts.index('strcmp(state->valuestring, "stop")'):], 'Schedule([this]() {')
        handler = source[source.index('void Application::HandleStateChangedEvent()'):]
        speaking = handler.split('case kDeviceStateSpeaking:', 1)[1].split('break;', 1)[0]
        speaking_ui = '\n'.join(re.findall(r'display->SetActivity\([^;]+;', speaking))
        playback = block_after(source, 'if (bits & MAIN_EVENT_UI_PLAYBACK_STARTED) {')
        driver = r'''
#include "wall_e_face_controller.h"
using A=DisplayActivity; using E=WallEFace::Expression;
enum State { kDeviceStateIdle, kDeviceStateListening, kDeviceStateSpeaking };
enum Mode { kListeningModeManualStop, kListeningModeAutoStop };
struct Audio { bool idle=false; constexpr bool IsPlaybackIdle() const {return idle;} };
struct Display { WallEFace::Controller c; constexpr void SetActivity(A a) {c.OnActivity(a);} };
// A local Board boundary allows constexpr evaluation of unmodified callbacks.
struct Board { Display d; constexpr Board& GetInstance(){return *this;}
    constexpr Display* GetDisplay(){return &d;} };
struct Harness {
    struct Board board;
    Audio audio_service_;
    State state=kDeviceStateListening;
    Mode listening_mode_=kListeningModeAutoStop;
    bool aborted_=false;
    constexpr State GetDeviceState() const {return state;}
    constexpr void SetDeviceState(State s){state=s;}
    constexpr void Start(){ START }
    constexpr void Stop(){ STOP }
    constexpr void HandleSpeaking(){auto* display=board.GetDisplay(); (void)display; SPEAKING }
    constexpr void Playback(){ PLAYBACK }
    constexpr E Current() const {return board.d.c.Current();}
};
constexpr bool Coalesced(bool idle, Mode mode) {
    Harness h; h.audio_service_.idle=idle; h.listening_mode_=mode;
    h.Start(); h.Stop(); // one Schedule batch: Speaking bit coalesces to Listening/Idle
    h.board.d.SetActivity(mode==kListeningModeManualStop?A::Idle:A::Listening);
    if(idle) return h.Current()==(mode==kListeningModeManualStop?E::Normal:E::Listening);
    if(h.Current()!=E::Thinking) return false;
    h.Playback(); if(h.Current()!=E::Speaking) return false;
    h.board.d.SetActivity(A::PlaybackDrained);
    return h.Current()==(mode==kListeningModeManualStop?E::Normal:E::Listening);
}
constexpr bool DelayedSpeaking() {
    Harness h; h.Start(); h.Playback();
    if(h.Current()!=E::Speaking) return false;
    h.HandleSpeaking(); // State bit received after output started must not reset playing.
    if(h.Current()!=E::Speaking) return false;
    h.Stop(); h.board.d.SetActivity(A::Listening);
    return h.Current()==E::Speaking;
}
constexpr bool ConsecutiveAndAbort() {
    Harness h;
    for(int i=0;i<100;++i){
        h.Start(); h.Playback(); h.Stop(); h.board.d.SetActivity(A::Listening);
        if(h.Current()!=E::Speaking) return false;
        h.board.d.SetActivity(A::PlaybackDrained);
        if(h.Current()!=E::Listening) return false;
    }
    h.Start(); h.board.d.SetActivity(A::Cancel); h.Playback();
    if(h.Current()!=E::Normal) return false;
    h.Start(); h.audio_service_.idle=true; h.Stop(); h.Playback();
    h.board.d.SetActivity(A::Listening);
    return h.Current()==E::Listening; // stale output bit after an empty short turn
}
static_assert(Coalesced(false,kListeningModeAutoStop), "coalesced Listening lost reply tail");
static_assert(Coalesced(false,kListeningModeManualStop), "coalesced Idle lost reply tail");
static_assert(Coalesced(true,kListeningModeAutoStop), "empty short reply stuck");
static_assert(DelayedSpeaking(), "late Speaking state resets active playback");
static_assert(ConsecutiveAndAbort(), "consecutive/cancelled replies leak state");
'''
        # Replace only the external singleton expression; all event ordering and
        # guards in these methods are the production source, not a mock model.
        for key, body in [('START', start), ('STOP', stop), ('SPEAKING', speaking_ui), ('PLAYBACK', playback)]:
            driver = driver.replace(key, body.replace('Board::GetInstance()', 'board.GetInstance()'))
        with tempfile.TemporaryDirectory() as directory:
            cpp = Path(directory) / 'reply.cc'
            cpp.write_text(driver, encoding='utf-8')
            result = subprocess.run([str(TOOLS / 'xtensa-esp32s3-elf-g++.exe'), '-std=c++17', '-O2',
                '-Wall', '-Wextra', '-Werror', '-c', str(cpp), '-I', str(ROOT / 'main'),
                '-I', str(ROOT / 'main/boards/wall-e-s3'), '-o', str(cpp.with_suffix('.o'))],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == '__main__':
    unittest.main()
