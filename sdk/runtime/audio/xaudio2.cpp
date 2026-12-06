// mixer output through XAudio2
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmreg.h>
#include <xaudio2.h>

#include <algorithm>
#include <thread>
#include <vector>

#include "app/app.h"
#include "audio/audio.h"
#include "core/log.h"

namespace audio {

namespace {
// what the default sound device takes: its channel mask, 0 when there is no sound
DWORD DeviceMask() {
    DWORD mask = 0;
    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    if (SUCCEEDED(XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR)) && SUCCEEDED(xa->CreateMasteringVoice(&master)))
        master->GetChannelMask(&mask);
    if (master) master->DestroyVoice();
    if (xa) xa->Release();
    return mask;
}
}  // namespace

uint32_t Channels() {
    static const uint32_t n = [] {
        uint32_t want = app::Get().speakers;  // 0 auto, 1 stereo, 2 5.1
        if (want == 1) {
            LOGR("audio: stereo (the Speakers setting)");
            return 2u;
        }
        if (want == 2) {
            LOGR("audio: 5.1 surround (the Speakers setting)");
            return 6u;
        }
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        DWORD mask = DeviceMask();
        if (SUCCEEDED(co)) CoUninitialize();
        // centre and a pair behind or beside: 5.1 or more (7.1 plays the rear pair at the back)
        constexpr DWORD kCentre = SPEAKER_FRONT_CENTER, kBack = SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT,
                        kSide = SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT;
        bool surround = (mask & kCentre) && ((mask & kBack) == kBack || (mask & kSide) == kSide);
        LOGR("audio: Windows' sound device is set up as channel mask %08lX: %s (Speakers: auto)", mask,
             surround ? "5.1 surround" : "stereo");
        return surround ? 6u : 2u;
    }();
    return n;
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::thread([render] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IXAudio2* xa = nullptr;
        IXAudio2MasteringVoice* master = nullptr;
        IXAudio2SourceVoice* voice = nullptr;
        const uint32_t ch = Channels();
        // 5.1 as its own channels (XAudio2 folds them down if the device turns out to have fewer)
        WAVEFORMATEXTENSIBLE wfe{};
        WAVEFORMATEX& wf = wfe.Format;
        wf.wFormatTag = ch == 2 ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_EXTENSIBLE;
        wf.nChannels = WORD(ch);
        wf.nSamplesPerSec = kRate;
        wf.wBitsPerSample = 32;
        wf.nBlockAlign = WORD(4 * ch);
        wf.nAvgBytesPerSec = kRate * 4 * ch;
        if (ch != 2) {
            wf.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
            wfe.Samples.wValidBitsPerSample = 32;
            wfe.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY |
                                SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
            // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, spelled out (its header wants INITGUID in one file)
            wfe.SubFormat = GUID{0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
        }
        // the failing call's code in the log (upstream XboxXBE-Recomp 1cfc8b1): a problem report then says why
        HRESULT hr = XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (SUCCEEDED(hr)) hr = xa->CreateMasteringVoice(&master);
        if (SUCCEEDED(hr)) hr = xa->CreateSourceVoice(&voice, &wf);
        if (SUCCEEDED(hr)) LOGR("audio: output %u channels", ch);
        if (FAILED(hr)) {
            LOGE("audio: XAudio2 unavailable (%08X), no sound", unsigned(hr));
            return;
        }
        if (FAILED(hr = voice->Start())) LOGE("audio: XAudio2 voice wouldn't start (%08X)", unsigned(hr));
        constexpr uint32_t kFrames = kRate / 100;
        constexpr uint32_t kMinQueued = 3;
        constexpr uint32_t kMaxQueued = 10;
        // one slot more than can be queued, so the one rendered is never one XAudio2 still reads
        constexpr uint32_t kSlots = kMaxQueued + 1;
        std::vector<float> bufs(kSlots * kFrames * ch);
        uint32_t depth = kMinQueued;
        for (uint32_t n = 0;;) {
            XAUDIO2_VOICE_STATE st;
            voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            // a starved voice crackles: one buffer more queued each time it runs dry, up to kMaxQueued (100 ms), so
            // a PC that can't keep 30 ms ahead settles on what it can (upstream XboxXBE-Recomp 05c551b)
            if (n && !st.BuffersQueued && depth < kMaxQueued) {
                depth++;
                LOGR("audio: output ran dry, queueing %u ms from now", depth * 10);
            }
            if (st.BuffersQueued >= depth) {
                Sleep(2);
                continue;
            }
            float* b = &bufs[(n % kSlots) * kFrames * ch];
            // paused (app::Held): the mixer takes no time, so the game's sounds and music wait where they were;
            // muted, they play on unheard
            if (app::Held()) std::fill(b, b + kFrames * ch, 0.0f);
            else {
                render(b, kFrames);
                if (app::Muted()) std::fill(b, b + kFrames * ch, 0.0f);
            }
            XAUDIO2_BUFFER xb{};
            xb.AudioBytes = kFrames * 4 * ch;
            xb.pAudioData = reinterpret_cast<const BYTE*>(b);
            HRESULT sub = voice->SubmitSourceBuffer(&xb);
            if (FAILED(sub)) {
                // refused (the sound device gone, say): the slot stays free, and no tight loop mixing ahead while
                // nothing is queued (to-do 1.9.3)
                static bool told = false;
                if (!told) {
                    told = true;
                    LOGE("audio: XAudio2 refused a buffer (%08X)", unsigned(sub));
                }
                Sleep(10);
                continue;
            }
            n++;  // only a submitted buffer takes a slot, XAudio2 still reads the queued ones
        }
    }).detach();
}

}  // namespace audio
