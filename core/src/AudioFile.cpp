#include "npb/AudioFile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace npb
{
Signal AudioFile::mono() const
{
  if (channels.empty())
    return {};
  if (channels.size() == 1)
    return channels[0];
  Signal m(numFrames(), 0.0f);
  for (const auto& ch : channels)
    for (std::size_t i = 0; i < m.size(); ++i)
      m[i] += ch[i];
  const float s = 1.0f / static_cast<float>(channels.size());
  for (auto& v : m)
    v *= s;
  return m;
}

namespace
{
uint32_t le32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t le16(const unsigned char* p) { return uint16_t(p[0] | (p[1] << 8)); }

void put32(std::ofstream& o, uint32_t v)
{
  unsigned char b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  o.write(reinterpret_cast<char*>(b), 4);
}
void put16(std::ofstream& o, uint16_t v)
{
  unsigned char b[2] = {uint8_t(v), uint8_t(v >> 8)};
  o.write(reinterpret_cast<char*>(b), 2);
}
} // namespace

AudioFile readWav(const std::string& path)
{
  std::ifstream in(path, std::ios::binary);
  if (!in)
    throw std::runtime_error("Cannot open WAV file: " + path);
  std::vector<unsigned char> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0)
    throw std::runtime_error("Not a RIFF/WAVE file: " + path);

  uint16_t format = 0, channels = 0, bits = 0;
  uint32_t rate = 0;
  const unsigned char* data = nullptr;
  std::size_t dataSize = 0;
  std::size_t pos = 12;
  while (pos + 8 <= d.size())
  {
    const unsigned char* ck = d.data() + pos;
    const uint32_t sz = le32(ck + 4);
    const std::size_t body = pos + 8;
    if (body + sz > d.size() && std::memcmp(ck, "data", 4) != 0)
      throw std::runtime_error("Truncated WAV chunk in " + path);
    if (std::memcmp(ck, "fmt ", 4) == 0 && sz >= 16)
    {
      format = le16(d.data() + body);
      channels = le16(d.data() + body + 2);
      rate = le32(d.data() + body + 4);
      bits = le16(d.data() + body + 14);
      if (format == 0xFFFE && sz >= 26) // WAVE_FORMAT_EXTENSIBLE: sub-format GUID first 2 bytes
        format = le16(d.data() + body + 24);
    }
    else if (std::memcmp(ck, "data", 4) == 0)
    {
      data = d.data() + body;
      dataSize = std::min<std::size_t>(sz, d.size() - body); // tolerate streaming writers
    }
    pos = body + sz + (sz & 1u);
  }
  if (!data || channels == 0 || rate == 0)
    throw std::runtime_error("WAV file missing fmt/data chunk: " + path);
  if (!((format == 1 && (bits == 16 || bits == 24 || bits == 32)) || (format == 3 && (bits == 32 || bits == 64))))
    throw std::runtime_error("Unsupported WAV encoding (format " + std::to_string(format) + ", " +
                             std::to_string(bits) + " bit) in " + path);

  AudioFile f;
  f.sampleRate = rate;
  const std::size_t bps = bits / 8;
  const std::size_t frames = dataSize / (bps * channels);
  f.channels.assign(channels, Signal(frames));
  for (std::size_t n = 0; n < frames; ++n)
    for (std::size_t c = 0; c < channels; ++c)
    {
      const unsigned char* p = data + (n * channels + c) * bps;
      float v = 0;
      if (format == 3 && bits == 32)
      {
        std::memcpy(&v, p, 4);
      }
      else if (format == 3 && bits == 64)
      {
        double dv;
        std::memcpy(&dv, p, 8);
        v = static_cast<float>(dv);
      }
      else if (bits == 16)
        v = static_cast<int16_t>(le16(p)) / 32768.0f;
      else if (bits == 24)
      {
        int32_t s = (p[0] << 8) | (p[1] << 16) | (int32_t(p[2]) << 24);
        v = static_cast<float>((s >> 8) / 8388608.0);
      }
      else
        v = static_cast<float>(static_cast<int32_t>(le32(p)) / 2147483648.0);
      f.channels[c][n] = v;
    }
  return f;
}

void writeWav(const std::string& path, const AudioFile& f, WavFormat fmt)
{
  if (f.channels.empty())
    throw std::runtime_error("writeWav: no channels");
  const uint16_t ch = static_cast<uint16_t>(f.channels.size());
  const uint16_t bits = fmt == WavFormat::Pcm16 ? 16 : (fmt == WavFormat::Pcm24 ? 24 : 32);
  const uint16_t tag = fmt == WavFormat::Float32 ? 3 : 1;
  const std::size_t frames = f.numFrames();
  const uint32_t dataBytes = static_cast<uint32_t>(frames * ch * (bits / 8));

  std::ofstream o(path, std::ios::binary);
  if (!o)
    throw std::runtime_error("Cannot write WAV file: " + path);
  o.write("RIFF", 4);
  put32(o, 36 + dataBytes);
  o.write("WAVE", 4);
  o.write("fmt ", 4);
  put32(o, 16);
  put16(o, tag);
  put16(o, ch);
  put32(o, static_cast<uint32_t>(std::lround(f.sampleRate)));
  put32(o, static_cast<uint32_t>(std::lround(f.sampleRate)) * ch * (bits / 8));
  put16(o, uint16_t(ch * (bits / 8)));
  put16(o, bits);
  o.write("data", 4);
  put32(o, dataBytes);

  for (std::size_t n = 0; n < frames; ++n)
    for (std::size_t c = 0; c < ch; ++c)
    {
      const float v = f.channels[c][n];
      if (fmt == WavFormat::Float32)
      {
        o.write(reinterpret_cast<const char*>(&v), 4);
        continue;
      }
      const double cl = std::clamp(static_cast<double>(v), -1.0, 1.0);
      if (fmt == WavFormat::Pcm16)
      {
        const auto s = static_cast<int16_t>(std::lround(std::clamp(cl * 32768.0, -32768.0, 32767.0)));
        put16(o, static_cast<uint16_t>(s));
      }
      else
      {
        const auto s = static_cast<int32_t>(std::lround(std::clamp(cl * 8388608.0, -8388608.0, 8388607.0)));
        unsigned char b[3] = {uint8_t(s), uint8_t(s >> 8), uint8_t(s >> 16)};
        o.write(reinterpret_cast<char*>(b), 3);
      }
    }
  if (!o)
    throw std::runtime_error("Error while writing WAV file: " + path);
}

void writeWavMono(const std::string& path, const Signal& x, double fs, WavFormat fmt)
{
  AudioFile f;
  f.sampleRate = fs;
  f.channels = {x};
  writeWav(path, f, fmt);
}
} // namespace npb
