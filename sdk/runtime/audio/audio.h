#pragma once
#include <cstdint>
#include <functional>

namespace audio {

constexpr uint32_t kRate = 48000;

// 2 (stereo) or 6 (5.1: front left, front right, centre, sub, rear left, rear right, the Xbox's first six mix bins
// in order): [audio] speakers, auto asking Windows' sound device. Decided once; the games are told the same
// (XC_AUDIO_FLAGS, DirectSound's speaker config)
uint32_t Channels();

// the platform output pulls interleaved float frames of Channels() channels from render
void StartOutput(std::function<void(float* out, uint32_t frames)> render);

}  // namespace audio
