#include "npb/Convolver.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "npb/AudioFile.h"
#include "npb/Resampler.h"

namespace npb
{
void Convolver::load(const Signal& ir, int blockSize)
{
  mB = blockSize;
  mParts.clear();
  const std::size_t n2 = static_cast<std::size_t>(2 * mB);
  for (std::size_t off = 0; off < ir.size(); off += mB)
  {
    std::vector<std::complex<double>> p(n2);
    for (std::size_t i = 0; i < static_cast<std::size_t>(mB) && off + i < ir.size(); ++i)
      p[i] = ir[off + i];
    fft(p, false);
    mParts.push_back(std::move(p));
  }
  reset();
}

void Convolver::reset()
{
  const std::size_t n2 = static_cast<std::size_t>(2 * mB);
  mFdl.assign(mParts.size(), std::vector<std::complex<double>>(n2));
  mFdlPos = 0;
  mInBlock.assign(n2, 0.0);
  mX.assign(n2, {});
  mAcc.assign(n2, {});
  mInBuf.assign(static_cast<std::size_t>(mB), 0.0f);
  mOutBuf.assign(static_cast<std::size_t>(mB), 0.0f);
  mCount = 0;
}

void Convolver::processPartition()
{
  const std::size_t B = static_cast<std::size_t>(mB), n2 = 2 * B;
  std::copy(mInBlock.begin() + static_cast<long>(B), mInBlock.end(), mInBlock.begin());
  for (std::size_t i = 0; i < B; ++i)
    mInBlock[B + i] = mInBuf[i];
  for (std::size_t i = 0; i < n2; ++i)
    mX[i] = mInBlock[i];
  fft(mX, false);
  mFdlPos = (mFdlPos + mFdl.size() - 1) % mFdl.size();
  std::copy(mX.begin(), mX.end(), mFdl[mFdlPos].begin());
  std::fill(mAcc.begin(), mAcc.end(), std::complex<double>{});
  for (std::size_t p = 0; p < mParts.size(); ++p)
  {
    const auto& xs = mFdl[(mFdlPos + p) % mFdl.size()];
    const auto& hs = mParts[p];
    for (std::size_t k = 0; k < n2; ++k)
      mAcc[k] += xs[k] * hs[k];
  }
  fft(mAcc, true);
  for (std::size_t i = 0; i < B; ++i) // overlap-save: the last B samples are valid
    mOutBuf[i] = static_cast<float>(mAcc[B + i].real());
}

void Convolver::process(const float* in, float* out, int n)
{
  if (!loaded())
  {
    std::copy(in, in + n, out);
    return;
  }
  for (int i = 0; i < n; ++i)
  {
    mInBuf[static_cast<std::size_t>(mCount)] = in[i];
    out[i] = mOutBuf[static_cast<std::size_t>(mCount)];
    if (++mCount == mB)
    {
      processPartition();
      mCount = 0;
    }
  }
}

Signal loadImpulseResponse(const std::string& path, double fs)
{
  AudioFile f = readWav(path);
  Signal ir = Resampler::resampleOffline(f.mono(), f.sampleRate, fs);
  // trim trailing silence below -90 dB of peak, cap at 1 s
  const double pk = peakAbs(ir);
  std::size_t end = ir.size();
  while (end > 1 && std::fabs(ir[end - 1]) < pk * 3e-5)
    --end;
  ir.resize(std::min<std::size_t>(end, static_cast<std::size_t>(fs)));
  // energy normalise (unit L2 norm keeps broadband level roughly unchanged)
  double e = 0;
  for (float v : ir)
    e += v * v;
  if (e > 0)
    for (auto& v : ir)
      v = static_cast<float>(v / std::sqrt(e));
  return ir;
}
} // namespace npb
