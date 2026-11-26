#pragma once
// WAV reading/writing (PCM 16/24/32-bit and IEEE float 32/64), multichannel aware.
#include <string>
#include <vector>

#include "npb/Dsp.h"

namespace npb
{
struct AudioFile
{
  double sampleRate = 48000.0;
  std::vector<Signal> channels; // channels[c][n]

  std::size_t numFrames() const { return channels.empty() ? 0 : channels[0].size(); }
  Signal mono() const; // average of all channels
};

enum class WavFormat
{
  Pcm16,
  Pcm24,
  Float32
};

// Throws std::runtime_error on failure with a human readable message.
AudioFile readWav(const std::string& path);
void writeWav(const std::string& path, const AudioFile& file, WavFormat fmt = WavFormat::Float32);
void writeWavMono(const std::string& path, const Signal& x, double fs, WavFormat fmt = WavFormat::Float32);
} // namespace npb
