#include "npb/Signals.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace npb
{
Sweep makeLogSweep(double fs, double f1, double f2, double seconds, double amplitudeDbfs)
{
  Sweep s{{}, {}, f1, f2, seconds, fs};
  const auto n = static_cast<std::size_t>(seconds * fs);
  const double L = seconds / std::log(f2 / f1);
  const double a = dbToGain(amplitudeDbfs);
  s.signal.resize(n);
  s.inverse.resize(n);
  const std::size_t fade = static_cast<std::size_t>(0.005 * fs);
  for (std::size_t i = 0; i < n; ++i)
  {
    const double t = i / fs;
    double env = 1.0;
    if (i < fade)
      env = 0.5 - 0.5 * std::cos(kPi * i / fade);
    else if (i > n - fade)
      env = 0.5 - 0.5 * std::cos(kPi * (n - i) / fade);
    s.signal[i] = static_cast<float>(a * env * std::sin(2 * kPi * f1 * L * (std::exp(t / L) - 1.0)));
  }
  // Inverse: time reversed, amplitude compensated by -6 dB/oct (exp(-t/L)).
  double norm = 0;
  for (std::size_t i = 0; i < n; ++i)
  {
    const double t = i / fs;
    const double v = s.signal[n - 1 - i] / a * std::exp(-t / L);
    s.inverse[i] = static_cast<float>(v);
    norm += v * s.signal[n - 1 - i] / a; // rough normalisation; exact ratio handled by reference deconvolution
  }
  (void)norm;
  return s;
}

Signal makeSine(double fs, double freq, double seconds, double amplitudeDbfs, double fadeMs)
{
  const auto n = static_cast<std::size_t>(seconds * fs);
  const auto fade = static_cast<std::size_t>(fadeMs * fs / 1000.0);
  const double a = dbToGain(amplitudeDbfs);
  Signal x(n);
  for (std::size_t i = 0; i < n; ++i)
  {
    double env = 1.0;
    if (fade && i < fade)
      env = 0.5 - 0.5 * std::cos(kPi * i / fade);
    if (fade && i >= n - fade)
      env = 0.5 - 0.5 * std::cos(kPi * (n - 1 - i) / fade);
    x[i] = static_cast<float>(a * env * std::sin(2 * kPi * freq * i / fs));
  }
  return x;
}

Signal makeSilence(double fs, double seconds) { return Signal(static_cast<std::size_t>(seconds * fs), 0.0f); }

Signal makePinkNoise(double fs, double seconds, double rmsDbfs, unsigned seed)
{
  std::mt19937 rng(seed);
  std::normal_distribution<double> nd(0.0, 1.0);
  const auto n = static_cast<std::size_t>(seconds * fs);
  Signal x(n);
  // Paul Kellet's refined pink filter
  double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
  for (std::size_t i = 0; i < n; ++i)
  {
    const double w = nd(rng);
    b0 = 0.99886 * b0 + w * 0.0555179;
    b1 = 0.99332 * b1 + w * 0.0750759;
    b2 = 0.96900 * b2 + w * 0.1538520;
    b3 = 0.86650 * b3 + w * 0.3104856;
    b4 = 0.55000 * b4 + w * 0.5329522;
    b5 = -0.7616 * b5 - w * 0.0168980;
    x[i] = static_cast<float>(b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362);
    b6 = w * 0.115926;
  }
  const double g = dbToGain(rmsDbfs) / std::max(1e-12, rms(x));
  for (auto& v : x)
    v = static_cast<float>(v * g);
  return x;
}

namespace
{
// Karplus-Strong plucked string with a pick-noise burst, optional palm-mute damping.
void addPluck(Signal& out, std::size_t at, double fs, double freq, double velocity, double decaySec, bool palmMute,
              std::mt19937& rng)
{
  const auto period = static_cast<std::size_t>(std::max(2.0, fs / freq));
  std::uniform_real_distribution<double> ud(-1.0, 1.0);
  std::vector<double> line(period);
  // Pick position comb + lowpassed excitation: brighter for harder picking.
  double lp = 0;
  const double bright = 0.35 + 0.6 * velocity;
  for (auto& v : line)
  {
    lp += bright * (ud(rng) - lp);
    v = lp;
  }
  const double fb = palmMute ? 0.90 : std::pow(10.0, -3.0 / (decaySec * freq)); // -60 dB in decaySec
  const auto length = static_cast<std::size_t>((palmMute ? 0.18 : decaySec) * fs);
  const double damp = palmMute ? 0.35 : 0.5; // loss filter mix
  std::size_t idx = 0;
  double prev = 0;
  for (std::size_t i = 0; i < length && at + i < out.size(); ++i)
  {
    const double cur = line[idx];
    const double next = line[(idx + 1) % period];
    const double avg = (1 - damp) * cur + damp * next;
    line[idx] = fb * avg;
    double s = cur;
    // body/pickup: gentle one-pole low-pass, darker for palm mutes
    prev += (palmMute ? 0.25 : 0.6) * (s - prev);
    s = prev;
    double env = 1.0;
    const std::size_t fadeOut = static_cast<std::size_t>(0.01 * fs);
    if (i + fadeOut > length)
      env = static_cast<double>(length - i) / fadeOut;
    out[at + i] += static_cast<float>(s * velocity * env * 0.5);
    idx = (idx + 1) % period;
  }
}
} // namespace

TestProgramme makeSyntheticGuitarProgramme(double fs, unsigned seed)
{
  std::mt19937 rng(seed);
  TestProgramme p;
  p.fs = fs;
  const double total = 24.0;
  p.signal.assign(static_cast<std::size_t>(total * fs), 0.0f);
  auto at = [&](double sec) { return static_cast<std::size_t>(sec * fs); };
  auto hz = [](int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); };

  // 1. clean single notes, soft->medium (0-4 s)
  {
    const int notes[] = {52, 55, 57, 59, 62, 64, 67, 69};
    for (int i = 0; i < 8; ++i)
      addPluck(p.signal, at(0.2 + i * 0.45), fs, hz(notes[i]), 0.25 + 0.04 * i, 1.6, false, rng);
    p.segments.push_back({"single notes (soft to medium)", at(0.0), at(4.0)});
  }
  // 2. open chords strummed (4-9 s): E major, A major, D major, G major
  {
    const int chords[4][6] = {{40, 47, 52, 56, 59, 64}, {45, 52, 57, 61, 64, 0}, {50, 57, 62, 66, 0, 0}, {43, 47, 50, 55, 59, 67}};
    for (int c = 0; c < 4; ++c)
      for (int s = 0; s < 6; ++s)
        if (chords[c][s])
          addPluck(p.signal, at(4.1 + c * 1.2) + static_cast<std::size_t>(s * 0.012 * fs), fs, hz(chords[c][s]), 0.45,
                   2.2, false, rng);
    p.segments.push_back({"chords", at(4.0), at(9.0)});
  }
  // 3. palm-muted chugs on low E/A (9-13 s), eighth notes at 140 bpm
  {
    const double step = 60.0 / 140.0 / 2.0;
    for (int i = 0; i < 16; ++i)
    {
      const std::size_t t = at(9.05 + i * step);
      addPluck(p.signal, t, fs, hz(40), 0.75, 0.2, true, rng);
      addPluck(p.signal, t, fs, hz(47), 0.65, 0.2, true, rng);
    }
    p.segments.push_back({"palm muting", at(9.0), at(13.0)});
  }
  // 4. heavy picking, alternating dynamics (13-18 s): 16th notes, accents every 4th
  {
    const double step = 60.0 / 120.0 / 4.0;
    const int riff[] = {40, 52, 55, 52, 40, 52, 57, 52};
    for (int i = 0; i < 36; ++i)
      addPluck(p.signal, at(13.05 + i * step), fs, hz(riff[i % 8]), (i % 4 == 0) ? 1.0 : 0.55, 0.6, false, rng);
    p.segments.push_back({"heavy picking / dynamics", at(13.0), at(18.0)});
  }
  // 5. sustained power chords + lead line, high-gain style (18-24 s)
  {
    const int pc[] = {40, 47, 52};
    for (int s = 0; s < 3; ++s)
      addPluck(p.signal, at(18.1) + static_cast<std::size_t>(s * 0.008 * fs), fs, hz(pc[s]), 0.9, 3.0, false, rng);
    const int lead[] = {76, 79, 81, 83, 84, 83, 81, 79};
    for (int i = 0; i < 8; ++i)
      addPluck(p.signal, at(21.2 + i * 0.3), fs, hz(lead[i]), 0.7, 0.8, false, rng);
    p.segments.push_back({"sustained / high-gain playing", at(18.0), at(24.0)});
  }
  // normalise to -6 dBFS peak
  const double pk = peakAbs(p.signal);
  if (pk > 0)
  {
    const double g = dbToGain(-6.0) / pk;
    for (auto& v : p.signal)
      v = static_cast<float>(v * g);
  }
  return p;
}

Signal makeClickTrain(double fs, int clicks, double intervalSec, double amplitudeDbfs)
{
  const auto interval = static_cast<std::size_t>(intervalSec * fs);
  Signal x(interval * static_cast<std::size_t>(clicks + 1), 0.0f);
  const double a = dbToGain(amplitudeDbfs);
  for (int c = 0; c < clicks; ++c)
  {
    const std::size_t at = interval / 2 + c * interval;
    // band-limited click: 1 ms Hann-windowed 2 kHz burst (survives AC coupling)
    const auto len = static_cast<std::size_t>(0.001 * fs);
    for (std::size_t i = 0; i < len; ++i)
      x[at + i] = static_cast<float>(a * (0.5 - 0.5 * std::cos(2 * kPi * i / len)) * std::sin(2 * kPi * 2000.0 * i / fs));
  }
  return x;
}
} // namespace npb
