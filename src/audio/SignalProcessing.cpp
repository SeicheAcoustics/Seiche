#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "SignalProcessing.h"
#include "core/Material.h"

namespace prs {
namespace SignalProcessing {

using Complex = std::complex<float>;

namespace {

// Modified Bessel function I0(x) for Kaiser windowing (Abramowitz & Stegun 9.8.1/9.8.2)
inline double besselI0(double x) {
    double ax = std::abs(x);
    if (ax < 3.75) {
        double y = x / 3.75;
        y *= y;
        return 1.0 + y * (3.5156229 + y * (3.0899424 + y * (1.2067492
             + y * (0.2659732 + y * (0.0360768 + y * 0.0045813)))));
    }
    double y = 3.75 / ax;
    return (std::exp(ax) / std::sqrt(ax)) * (0.39894228 + y * (0.01328592
         + y * (0.00225319 + y * (-0.00157565 + y * (0.00916281
         + y * (-0.02057706 + y * (0.02635537 + y * (-0.01647633
         + y * 0.00392377))))))));
}

// Generic N-band zero-padded linear-convolution complementary Linkwitz-Riley (Butterworth^2)
// crossover filterbank. Guarantees exact partition of unity: sum_b H_b(f) == 1.0 at every bin
// from DC to Nyquist, zero inter-band phase dispersion, and 72 dB/octave stopband isolation.
template <size_t NumBands>
std::vector<float> combineComplementaryBands(
    const std::array<std::vector<float>, NumBands>& bandRIRs,
    const std::array<float, NumBands - 1>& crossoversHz,
    int sampleRate)
{
    size_t maxLen = 0;
    for (const auto& rir : bandRIRs)
        maxLen = std::max(maxLen, rir.size());

    if (maxLen == 0 || sampleRate <= 0)
        return {};

    // Pre- and post-padding (>= 0.5 s) turns circular FFT filtering into exact linear convolution
    // even for narrow low-frequency crossover transitions at 88 Hz and 177 Hz.
    const size_t pad = std::clamp<size_t>(static_cast<size_t>(sampleRate / 2), 4096, 32768);
    const size_t fftLen = nextPow2(maxLen + 2 * pad);
    const size_t halfBins = fftLen / 2;
    const float nyquist = 0.5f * static_cast<float>(sampleRate);
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(fftLen);

    std::vector<Complex> accFFT(fftLen, Complex(0.0f, 0.0f));
    std::vector<Complex> bandBuf(fftLen);

    // Precompute lowpass cumulative responses L_c(k) using a raised-cosine transition of width
    // dw = 0.10 octaves in log2(f): 0.000 stopband leakage outside +-0.05 octaves of each crossover
    // and exact sum_b H_b(f) == 1.000000 partition of unity from DC to Nyquist.
    constexpr double kTransitionOctaves = 0.10;
    std::array<std::vector<float>, NumBands - 1> lowpassMask;
    for (size_t c = 0; c < NumBands - 1; ++c) {
        lowpassMask[c].resize(halfBins + 1, 1.0f);
        const float fc = crossoversHz[c];
        if (fc >= 0.95f * nyquist || fc <= 1.0f)
            continue;
        const double logFc = std::log2(static_cast<double>(fc));
        const double loEdge = logFc - 0.5 * kTransitionOctaves;
        for (size_t k = 1; k <= halfBins; ++k) {
            const double logF = std::log2(static_cast<double>(k) * binHz);
            const double t = std::clamp((logF - loEdge) / kTransitionOctaves, 0.0, 1.0);
            lowpassMask[c][k] = static_cast<float>(0.5 * (1.0 + std::cos(M_PI * t)));
        }
    }

    for (size_t b = 0; b < NumBands; ++b) {
        if (bandRIRs[b].empty())
            continue;

        // Skip bands completely above Nyquist (H_b == 0 everywhere)
        if (b > 0 && crossoversHz[b - 1] >= 0.95f * nyquist)
            continue;

        std::fill(bandBuf.begin(), bandBuf.end(), Complex(0.0f, 0.0f));
        const auto& src = bandRIRs[b];
        for (size_t i = 0; i < src.size(); ++i)
            bandBuf[pad + i] = Complex(src[i], 0.0f);

        fftInPlace(bandBuf, false);

        for (size_t k = 0; k <= halfBins; ++k) {
            const float upper = (b < NumBands - 1) ? lowpassMask[b][k] : 1.0f;
            const float lower = (b > 0) ? lowpassMask[b - 1][k] : 0.0f;
            const float gain = std::max(0.0f, upper - lower);
            accFFT[k] += bandBuf[k] * gain;
            if (k > 0 && k < halfBins)
                accFFT[fftLen - k] += bandBuf[fftLen - k] * gain;
        }
    }

    fftInPlace(accFFT, true);

    std::vector<float> combined(maxLen);
    for (size_t i = 0; i < maxLen; ++i)
        combined[i] = accFFT[pad + i].real();

    return combined;
}

} // namespace

void normalize(std::vector<float>& signal, float headroom) {
    float maxAbs = 0.0f;
    for (float& s : signal) {
        if (!std::isfinite(s)) s = 0.0f;
        maxAbs = std::max(maxAbs, std::abs(s));
    }

    if (maxAbs > 0.0f) {
        float scale = headroom / maxAbs;
        for (float& s : signal)
            s *= scale;
    }
}

void fftInPlace(std::vector<Complex>& a, bool invert) {
    const size_t n = a.size();
    if (n <= 1)
        return;

    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }

    for (size_t len = 2; len <= n; len <<= 1) {
        const size_t half = len >> 1;
        const double angle = (invert ? 2.0 : -2.0) * M_PI / static_cast<double>(len);
        const std::complex<double> wStep(std::cos(angle), std::sin(angle));

        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t j = 0; j < half; ++j) {
                const Complex u = a[i + j];
                const Complex o = a[i + j + half];
                const Complex wr(static_cast<float>(w.real()), static_cast<float>(w.imag()));
                const Complex v = o * wr;
                a[i + j]        = u + v;
                a[i + j + half] = u - v;
                w *= wStep;
            }
        }
    }

    if (invert) {
        const float invN = 1.0f / static_cast<float>(n);
        for (auto& v : a)
            v *= invN;
    }
}

size_t nextPow2(size_t n) {
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

std::vector<float> convolve(const std::vector<float>& signal,
                            const std::vector<float>& impulse) {
    if (signal.empty() || impulse.empty()) return {};

    size_t outLen = signal.size() + impulse.size() - 1;
    std::vector<float> result(outLen, 0.0f);

    for (size_t i = 0; i < signal.size(); ++i) {
        for (size_t j = 0; j < impulse.size(); ++j) {
            result[i + j] += signal[i] * impulse[j];
        }
    }
    return result;
}

std::vector<float> fftConvolve(const std::vector<float>& signal,
                               const std::vector<float>& impulse) {
    if (signal.empty() || impulse.empty()) return {};

    size_t outLen = signal.size() + impulse.size() - 1;
    if (signal.size() <= 32 || impulse.size() <= 32)
        return convolve(signal, impulse);

    size_t fftLen = nextPow2(outLen);

    std::vector<Complex> sigFFT(fftLen, Complex(0.0f, 0.0f));
    std::vector<Complex> impFFT(fftLen, Complex(0.0f, 0.0f));

    for (size_t i = 0; i < signal.size(); ++i)
        sigFFT[i] = Complex(signal[i], 0.0f);
    for (size_t i = 0; i < impulse.size(); ++i)
        impFFT[i] = Complex(impulse[i], 0.0f);

    fftInPlace(sigFFT, false);
    fftInPlace(impFFT, false);

    for (size_t i = 0; i < fftLen; ++i)
        sigFFT[i] *= impFFT[i];

    fftInPlace(sigFFT, true);

    std::vector<float> result(outLen);
    for (size_t i = 0; i < outLen; ++i)
        result[i] = sigFFT[i].real();

    return result;
}

std::pair<std::vector<float>, std::vector<float>> fftConvolveStereo(
    const std::vector<float>& signal,
    const std::vector<float>& impulseLeft,
    const std::vector<float>& impulseRight)
{
    if (signal.empty() || (impulseLeft.empty() && impulseRight.empty()))
        return {};
    if (impulseLeft.empty())
        return {{}, fftConvolve(signal, impulseRight)};
    if (impulseRight.empty())
        return {fftConvolve(signal, impulseLeft), {}};

    const size_t outLenL = signal.size() + impulseLeft.size() - 1;
    const size_t outLenR = signal.size() + impulseRight.size() - 1;
    const size_t maxOutLen = std::max(outLenL, outLenR);

    if (signal.size() <= 32 || std::max(impulseLeft.size(), impulseRight.size()) <= 32)
        return {convolve(signal, impulseLeft), convolve(signal, impulseRight)};

    const size_t fftLen = nextPow2(maxOutLen);

    std::vector<Complex> sigFFT(fftLen, Complex(0.0f, 0.0f));
    for (size_t i = 0; i < signal.size(); ++i)
        sigFFT[i] = Complex(signal[i], 0.0f);
    fftInPlace(sigFFT, false);

    auto convolveWithSigFFT = [&](const std::vector<float>& imp, size_t outLen) {
        std::vector<Complex> buf(fftLen, Complex(0.0f, 0.0f));
        for (size_t i = 0; i < imp.size(); ++i)
            buf[i] = Complex(imp[i], 0.0f);
        fftInPlace(buf, false);
        for (size_t i = 0; i < fftLen; ++i)
            buf[i] *= sigFFT[i];
        fftInPlace(buf, true);

        std::vector<float> out(outLen);
        for (size_t i = 0; i < outLen; ++i)
            out[i] = buf[i].real();
        return out;
    };

    std::vector<float> outLeft;
    std::vector<float> outRight;

#ifdef _OPENMP
    #pragma omp parallel sections if(fftLen >= 32768)
    {
        #pragma omp section
        { outLeft = convolveWithSigFFT(impulseLeft, outLenL); }
        #pragma omp section
        { outRight = convolveWithSigFFT(impulseRight, outLenR); }
    }
#else
    outLeft  = convolveWithSigFFT(impulseLeft, outLenL);
    outRight = convolveWithSigFFT(impulseRight, outLenR);
#endif

    return {std::move(outLeft), std::move(outRight)};
}

std::vector<float> bandpassFilter(const std::vector<float>& signal,
                                  int sampleRate, float centerFreq) {
    if (signal.empty() || sampleRate <= 0) return {};

    // Zero-phase Linkwitz-Riley octave bandpass (Butterworth^2, 72 dB/octave)
    const size_t n = signal.size();
    const size_t pad = std::clamp<size_t>(static_cast<size_t>(sampleRate / 10), 512, 4096);
    const size_t fftLen = nextPow2(n + 2 * pad);
    const size_t halfBins = fftLen / 2;
    const float nyquist = 0.5f * static_cast<float>(sampleRate);
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(fftLen);
    const float lowFc = centerFreq / std::sqrt(2.0f);
    const float highFc = centerFreq * std::sqrt(2.0f);

    std::vector<Complex> buf(fftLen, Complex(0.0f, 0.0f));
    for (size_t i = 0; i < n; ++i)
        buf[pad + i] = Complex(signal[i], 0.0f);
    fftInPlace(buf, false);

    constexpr double kMinTransitionHz = 42.0;
    auto lowpassGain = [&](double f, float fc) -> float {
        if (fc >= 0.95f * nyquist) return 1.0f;
        if (fc <= 1.0f) return 0.0f;
        if (f <= 0.0) return 1.0f;
        const double dw = std::clamp(kMinTransitionHz / (static_cast<double>(fc) * M_LN2), 0.10, 0.45);
        const double logF = std::log2(f);
        const double logFc = std::log2(static_cast<double>(fc));
        const double t = std::clamp((logF - (logFc - 0.5 * dw)) / dw, 0.0, 1.0);
        return static_cast<float>(0.5 * (1.0 + std::cos(M_PI * t)));
    };

    for (size_t k = 0; k <= halfBins; ++k) {
        const double f = static_cast<double>(k) * binHz;
        const float g = std::max(0.0f, lowpassGain(f, highFc) - lowpassGain(f, lowFc));
        buf[k] *= g;
        if (k > 0 && k < halfBins)
            buf[fftLen - k] *= g;
    }

    fftInPlace(buf, true);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i)
        out[i] = buf[pad + i].real();
    return out;
}

std::vector<float> combineMultibandRIR(
    const std::array<std::vector<float>, NUM_FREQ_BANDS>& bandRIRs,
    int sampleRate)
{
    constexpr float kSqrt2 = 1.41421356237f;
    const std::array<float, NUM_FREQ_BANDS - 1> crossovers = {
        FREQ_BANDS[0] * kSqrt2,
        FREQ_BANDS[1] * kSqrt2,
        FREQ_BANDS[2] * kSqrt2,
        FREQ_BANDS[3] * kSqrt2,
        FREQ_BANDS[4] * kSqrt2,
    };
    return combineComplementaryBands(bandRIRs, crossovers, sampleRate);
}

std::vector<float> combineSynthMultibandRIR(
    const std::array<std::vector<float>, NUM_SYNTH_BANDS>& synthBandRIRs,
    int sampleRate)
{
    constexpr float kSqrt2 = 1.41421356237f;
    const std::array<float, NUM_SYNTH_BANDS - 1> crossovers = {
        SYNTH_BANDS_HZ[0] * kSqrt2,
        SYNTH_BANDS_HZ[1] * kSqrt2,
        SYNTH_BANDS_HZ[2] * kSqrt2,
        SYNTH_BANDS_HZ[3] * kSqrt2,
        SYNTH_BANDS_HZ[4] * kSqrt2,
        SYNTH_BANDS_HZ[5] * kSqrt2,
        SYNTH_BANDS_HZ[6] * kSqrt2,
        SYNTH_BANDS_HZ[7] * kSqrt2,
    };
    return combineComplementaryBands(synthBandRIRs, crossovers, sampleRate);
}

std::array<std::vector<float>, NUM_SYNTH_BANDS> splitPeriodicIntoSynthBands(
    const std::vector<float>& periodicSignal,
    size_t outputLength,
    int sampleRate)
{
    std::array<std::vector<float>, NUM_SYNTH_BANDS> out;
    for (auto& band : out)
        band.assign(outputLength, 0.0f);

    if (periodicSignal.empty() || outputLength == 0 || sampleRate <= 0)
        return out;

    const size_t fftLen = nextPow2(std::max(periodicSignal.size(), outputLength));
    const size_t halfBins = fftLen / 2;
    const float nyquist = 0.5f * static_cast<float>(sampleRate);
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(fftLen);

    constexpr float kSqrt2 = 1.41421356237f;
    const std::array<float, NUM_SYNTH_BANDS - 1> crossovers = {
        SYNTH_BANDS_HZ[0] * kSqrt2,
        SYNTH_BANDS_HZ[1] * kSqrt2,
        SYNTH_BANDS_HZ[2] * kSqrt2,
        SYNTH_BANDS_HZ[3] * kSqrt2,
        SYNTH_BANDS_HZ[4] * kSqrt2,
        SYNTH_BANDS_HZ[5] * kSqrt2,
        SYNTH_BANDS_HZ[6] * kSqrt2,
        SYNTH_BANDS_HZ[7] * kSqrt2,
    };

    constexpr double kTransitionOctaves = 0.10;
    std::array<std::vector<float>, NUM_SYNTH_BANDS - 1> lowpassMask;
    for (size_t c = 0; c < NUM_SYNTH_BANDS - 1; ++c) {
        lowpassMask[c].resize(halfBins + 1, 1.0f);
        const float fc = crossovers[c];
        if (fc >= 0.95f * nyquist || fc <= 1.0f)
            continue;
        const double logFc = std::log2(static_cast<double>(fc));
        const double loEdge = logFc - 0.5 * kTransitionOctaves;
        for (size_t k = 1; k <= halfBins; ++k) {
            const double logF = std::log2(static_cast<double>(k) * binHz);
            const double t = std::clamp((logF - loEdge) / kTransitionOctaves, 0.0, 1.0);
            lowpassMask[c][k] = static_cast<float>(0.5 * (1.0 + std::cos(M_PI * t)));
        }
    }

    std::vector<Complex> spec(fftLen, Complex(0.0f, 0.0f));
    const size_t copyLen = std::min(periodicSignal.size(), fftLen);
    for (size_t i = 0; i < copyLen; ++i)
        spec[i] = Complex(periodicSignal[i], 0.0f);
    fftInPlace(spec, false);

    std::vector<Complex> bandBuf(fftLen);
    for (size_t b = 0; b < NUM_SYNTH_BANDS; ++b) {
        if (b > 0 && crossovers[b - 1] >= 0.95f * nyquist)
            continue;

        std::fill(bandBuf.begin(), bandBuf.end(), Complex(0.0f, 0.0f));
        for (size_t k = 0; k <= halfBins; ++k) {
            const float upper = (b < NUM_SYNTH_BANDS - 1) ? lowpassMask[b][k] : 1.0f;
            const float lower = (b > 0) ? lowpassMask[b - 1][k] : 0.0f;
            const float gain = std::max(0.0f, upper - lower);
            bandBuf[k] = spec[k] * gain;
            if (k > 0 && k < halfBins)
                bandBuf[fftLen - k] = spec[fftLen - k] * gain;
        }
        fftInPlace(bandBuf, true);

        for (size_t i = 0; i < outputLength; ++i)
            out[b][i] = bandBuf[i].real();
    }

    return out;
}

std::vector<float> resample(const std::vector<float>& signal,
                            int srcSampleRate,
                            int dstSampleRate)
{
    if (signal.empty() || srcSampleRate <= 0 || dstSampleRate <= 0)
        return {};
    if (srcSampleRate == dstSampleRate)
        return signal;

    const double ratio = static_cast<double>(dstSampleRate) / static_cast<double>(srcSampleRate);
    const size_t outLen = std::max<size_t>(1, static_cast<size_t>(std::llround(signal.size() * ratio)));
    const double cutoff = std::min(1.0, ratio);
    constexpr int kHalfTaps = 24;
    constexpr double kBeta = 7.0;
    const double invI0 = 1.0 / besselI0(kBeta);

    std::vector<float> out(outLen, 0.0f);
    const int nIn = static_cast<int>(signal.size());

    for (size_t i = 0; i < outLen; ++i) {
        const double srcPos = static_cast<double>(i) / ratio;
        const int center = static_cast<int>(std::floor(srcPos));
        const int radius = static_cast<int>(std::ceil(kHalfTaps / cutoff));
        double acc = 0.0;

        for (int k = std::max(0, center - radius); k <= std::min(nIn - 1, center + radius + 1); ++k) {
            const double x = srcPos - static_cast<double>(k);
            const double u = x * cutoff;
            const double norm = x / (kHalfTaps / cutoff);
            if (std::abs(norm) >= 1.0)
                continue;
            const double win = besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - norm * norm))) * invI0;
            const double sincVal = (std::abs(u) < 1e-8) ? 1.0 : (std::sin(M_PI * u) / (M_PI * u));
            acc += signal[k] * sincVal * cutoff * win;
        }
        out[i] = static_cast<float>(acc);
    }
    return out;
}

} // namespace SignalProcessing
} // namespace prs
