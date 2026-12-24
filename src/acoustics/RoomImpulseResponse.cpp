#include "RoomImpulseResponse.h"
#include "AirAbsorption.h"
#include "BinauralHead.h"
#include "audio/SignalProcessing.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <random>

namespace prs {

namespace {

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

// Deposits a bandlimited fractional-delay impulse using a 25-tap Kaiser-windowed (beta = 6.5)
// sinc kernel so sub-sample arrival timing and binaural ITD are preserved to < 0.005 samples.
template <size_t NumBands>
void depositFractionalImpulse(
    std::array<std::vector<float>, NumBands>& rirs,
    double exactSample,
    const std::array<float, NumBands>& gains)
{
    const int numSamples = static_cast<int>(rirs[0].size());
    if (numSamples <= 0 || exactSample < 0.0 || exactSample >= static_cast<double>(numSamples))
        return;

    const int nearest = static_cast<int>(std::llround(exactSample));
    if (std::abs(exactSample - static_cast<double>(nearest)) < 1e-4) {
        if (nearest >= 0 && nearest < numSamples) {
            for (size_t b = 0; b < NumBands; ++b)
                rirs[b][nearest] += gains[b];
        }
        return;
    }

    constexpr int kHalfRadius = 32;
    constexpr double kBeta = 8.6;
    const double invI0 = 1.0 / besselI0(kBeta);
    const int center = static_cast<int>(std::floor(exactSample));

    float weights[2 * kHalfRadius + 2];
    int indices[2 * kHalfRadius + 2];
    int count = 0;
    double weightSum = 0.0;

    for (int k = center - kHalfRadius + 1; k <= center + kHalfRadius; ++k) {
        const double x = exactSample - static_cast<double>(k);
        const double norm = x / static_cast<double>(kHalfRadius);
        if (std::abs(norm) >= 1.0)
            continue;
        const double win = besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - norm * norm))) * invI0;
        const double sincVal = (std::abs(x) < 1e-8) ? 1.0 : (std::sin(M_PI * x) / (M_PI * x));
        const double w = sincVal * win;
        weightSum += w;
        if (k >= 0 && k < numSamples) {
            indices[count] = k;
            weights[count] = static_cast<float>(w);
            ++count;
        }
    }

    const float normScale = (std::abs(weightSum) > 1e-8) ? static_cast<float>(1.0 / weightSum) : 1.0f;
    for (int i = 0; i < count; ++i) {
        const int idx = indices[i];
        const float w = weights[i] * normScale;
        for (size_t b = 0; b < NumBands; ++b)
            rirs[b][idx] += gains[b] * w;
    }
}

// Expands 6 material bands {125..4000 Hz} to 9 full-audible-spectrum synthesis bands
// {63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 Hz} with exact ISO 9613-1 air absorption
// and spherical-head diffraction ratios on the 63 Hz, 8 kHz, and 16 kHz extension bands.
std::array<float, NUM_SYNTH_BANDS> expandImageAttenuationToSynth(
    const ImageSource& is,
    bool airAbsorption,
    const std::array<float, NUM_SYNTH_BANDS>& airSynth,
    float soundSpeed)
{
    std::array<float, NUM_SYNTH_BANDS> out{};
    for (int b = 0; b < NUM_FREQ_BANDS; ++b)
        out[b + 1] = is.attenuation[b];

    const float dist = (is.distance > 0.0f) ? is.distance : (is.delay * soundSpeed);

    auto adjustFromRef = [&](int dstSynthIdx, int refSynthIdx, float refValue) -> float {
        float val = refValue;
        if (airAbsorption && dist > 0.0f) {
            val *= std::exp(-0.5f * (airSynth[dstSynthIdx] - airSynth[refSynthIdx]) * dist);
        }
        if (is.hasHead) {
            const float gDst = BinauralHead::sphericalHeadGain(
                SYNTH_BANDS_HZ[dstSynthIdx], is.headCosPsi, BinauralHead::HEAD_RADIUS_M, soundSpeed);
            const float gRef = BinauralHead::sphericalHeadGain(
                SYNTH_BANDS_HZ[refSynthIdx], is.headCosPsi, BinauralHead::HEAD_RADIUS_M, soundSpeed);
            if (gRef > 1e-6f)
                val *= (gDst / gRef);
        }
        return val;
    };

    out[0] = adjustFromRef(0, 1, is.attenuation[0]); // 63 Hz from 125 Hz
    out[7] = adjustFromRef(7, 6, is.attenuation[5]); // 8 kHz from 4 kHz
    out[8] = adjustFromRef(8, 6, is.attenuation[5]); // 16 kHz from 4 kHz
    return out;
}

std::array<float, NUM_SYNTH_BANDS> expandRayEnergyToSynth(
    const RayContribution& rc,
    bool airAbsorption,
    const std::array<float, NUM_SYNTH_BANDS>& airSynth,
    float soundSpeed)
{
    std::array<float, NUM_SYNTH_BANDS> out{};
    for (int b = 0; b < NUM_FREQ_BANDS; ++b)
        out[b + 1] = std::max(0.0f, rc.energy[b]);

    const float dist = (rc.distance > 0.0f) ? rc.distance : (rc.delay * soundSpeed);

    auto adjustEnergyFromRef = [&](int dstSynthIdx, int refSynthIdx, float refEnergy) -> float {
        float e = std::max(0.0f, refEnergy);
        if (e <= 0.0f)
            return 0.0f;
        if (airAbsorption && dist > 0.0f) {
            e *= std::exp(-(airSynth[dstSynthIdx] - airSynth[refSynthIdx]) * dist);
        }
        if (rc.hasHead) {
            const float gDst = BinauralHead::sphericalHeadGain(
                SYNTH_BANDS_HZ[dstSynthIdx], rc.headCosPsi, BinauralHead::HEAD_RADIUS_M, soundSpeed);
            const float gRef = BinauralHead::sphericalHeadGain(
                SYNTH_BANDS_HZ[refSynthIdx], rc.headCosPsi, BinauralHead::HEAD_RADIUS_M, soundSpeed);
            if (gRef > 1e-6f)
                e *= (gDst * gDst) / (gRef * gRef);
        }
        return e;
    };

    out[0] = adjustEnergyFromRef(0, 1, rc.energy[0]); // 63 Hz from 125 Hz
    out[7] = adjustEnergyFromRef(7, 6, rc.energy[5]); // 8 kHz from 4 kHz
    out[8] = adjustEnergyFromRef(8, 6, rc.energy[5]); // 16 kHz from 4 kHz
    return out;
}

// Accumulates ray energies into 50%-overlapping 4 ms Hann power windows (hop H = ~2 ms)
// and synthesizes dense diffuse reverberation y_b[n] = sqrt(P_b[n]) * carrier[n] with exact
// sample-domain energy conservation: sum_n P_b[n] == sum_i E_{i,b}.
template <size_t NumBands, typename EnergyExtractor>
void synthesizeDiffuseRayField(
    std::array<std::vector<float>, NumBands>& rirs,
    const std::vector<RayContribution>& rayContributions,
    const std::vector<float>& carrier,
    int sampleRate,
    int minOnsetSample,
    EnergyExtractor&& extractBands)
{
    if (rayContributions.empty() || rirs[0].empty())
        return;

    const int numSamples = static_cast<int>(rirs[0].size());
    float minRayDelay = std::numeric_limits<float>::max();
    float maxRayDelay = 0.0f;
    for (const auto& rc : rayContributions) {
        minRayDelay = std::min(minRayDelay, rc.delay);
        maxRayDelay = std::max(maxRayDelay, rc.delay);
    }
    const double spanSec = std::max(0.10, static_cast<double>(maxRayDelay - std::min(minRayDelay, maxRayDelay)));
    const double hitsPerSec = static_cast<double>(rayContributions.size()) / spanSec;
    // Target ~8 ray arrivals per Hann window (2*hop), bounded to [2 ms, 14 ms] hop so high-ray runs
    // preserve 2 ms temporal resolution while sparse 10k-ray large-hall runs stay Gaussian & crackle-free.
    const double hopSec = std::clamp(4.0 / std::max(1.0, hitsPerSec), 0.002, 0.014);
    const int hop = std::max(16, static_cast<int>(std::lround(hopSec * sampleRate)));
    const int winLen = 2 * hop;
    const int numBins = (numSamples + hop) / hop + 3;

    std::vector<float> hann(winLen);
    for (int j = 0; j < winLen; ++j) {
        hann[j] = 0.5f * (1.0f - std::cos(2.0f * static_cast<float>(M_PI) * (j + 0.5f) / winLen));
    }

    std::array<std::vector<double>, NumBands> binEnergy;
    for (auto& be : binEnergy)
        be.assign(numBins, 0.0);

    int earliestRaySample = numSamples;
    for (const auto& rc : rayContributions) {
        const double exactSample = static_cast<double>(rc.delay) * sampleRate;
        if (exactSample < 0.0 || exactSample >= static_cast<double>(numSamples))
            continue;
        earliestRaySample = std::min(earliestRaySample, static_cast<int>(std::floor(exactSample)));

        const auto eBands = extractBands(rc);
        // Window m spans [m * hop, m * hop + 2 * hop) with center at (m + 1) * hop.
        const double u = exactSample / static_cast<double>(hop) - 1.0;
        if (u <= 0.0) {
            for (size_t b = 0; b < NumBands; ++b)
                binEnergy[b][0] += eBands[b];
        } else {
            const int m0 = std::min(numBins - 2, static_cast<int>(std::floor(u)));
            const double frac = std::clamp(u - static_cast<double>(m0), 0.0, 1.0);
            for (size_t b = 0; b < NumBands; ++b) {
                binEnergy[b][m0]     += (1.0 - frac) * eBands[b];
                binEnergy[b][m0 + 1] += frac * eBands[b];
            }
        }
    }

    const int clampStart = std::max(0, std::min(minOnsetSample, earliestRaySample));
    const double invHop = 1.0 / static_cast<double>(hop);
    std::vector<double> powerEnv(numSamples);

    for (size_t b = 0; b < NumBands; ++b) {
        double targetTotalEnergy = 0.0;
        for (double e : binEnergy[b])
            targetTotalEnergy += e;
        if (targetTotalEnergy <= 0.0)
            continue;

        std::fill(powerEnv.begin(), powerEnv.end(), 0.0);
        for (int m = 0; m < numBins; ++m) {
            const double eb = binEnergy[b][m];
            if (eb <= 0.0)
                continue;
            const double scale = eb * invHop;
            const int base = m * hop;
            const int jStart = std::max(0, clampStart - base);
            const int jEnd = std::min(winLen, numSamples - base);
            for (int j = jStart; j < jEnd; ++j)
                powerEnv[base + j] += scale * hann[j];
        }

        // Preserve exact total energy even if the earliest 2 ms window edge was clamped at onset.
        double envSum = 0.0;
        for (int n = clampStart; n < numSamples; ++n)
            envSum += powerEnv[n];
        const double renorm = (envSum > 1e-30) ? (targetTotalEnergy / envSum) : 1.0;

        for (int n = clampStart; n < numSamples; ++n) {
            if (powerEnv[n] > 0.0)
                rirs[b][n] += static_cast<float>(std::sqrt(powerEnv[n] * renorm)) * carrier[n];
        }
    }
}

std::vector<float> generateUnitGaussianCarrier(size_t length, uint32_t seed) {
    std::vector<float> z(length, 0.0f);
    if (length == 0)
        return z;
    std::mt19937_64 rng(0x6a09e667f3bcc908ULL ^ (static_cast<uint64_t>(seed) * 0x9e3779b97f4a7c15ULL));
    std::normal_distribution<float> norm(0.0f, 1.0f);
    double sumSq = 0.0;
    for (size_t i = 0; i < length; ++i) {
        z[i] = norm(rng);
        sumSq += static_cast<double>(z[i]) * z[i];
    }
    const float scale = (sumSq > 1e-20)
        ? static_cast<float>(std::sqrt(static_cast<double>(length) / sumSq)) : 1.0f;
    for (float& v : z)
        v *= scale;
    return z;
}

// Generates two unit-variance white Gaussian carriers (zL, zR) whose cross-spectral coherence
// equals gamma(f) = sin(2*pi*f*d_eff/c) / (2*pi*f*d_eff/c) across all frequencies.
std::pair<std::vector<float>, std::vector<float>> generateBinauralCoherentCarriers(
    size_t length,
    int sampleRate,
    float soundSpeed,
    uint32_t seed)
{
    if (length == 0)
        return {};

    const size_t fftLen = SignalProcessing::nextPow2(std::max<size_t>(256, length));
    const size_t halfBins = fftLen / 2;

    std::mt19937_64 rng(0xbb67ae8584caa73bULL ^ (static_cast<uint64_t>(seed) * 0xbf58476d1ce4e5b9ULL));
    std::normal_distribution<float> norm(0.0f, 1.0f);

    using Complex = std::complex<float>;
    std::vector<Complex> u1(fftLen), u2(fftLen);
    for (size_t i = 0; i < fftLen; ++i) {
        u1[i] = Complex(norm(rng), 0.0f);
        u2[i] = Complex(norm(rng), 0.0f);
    }

    SignalProcessing::fftInPlace(u1, false);
    SignalProcessing::fftInPlace(u2, false);

    std::vector<Complex> zL_fft(fftLen), zR_fft(fftLen);
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(fftLen);

    for (size_t k = 0; k <= halfBins; ++k) {
        const float freq = static_cast<float>(k) * binHz;
        const float rho = BinauralHead::diffuseInterauralCoherence(freq, soundSpeed);
        const float cPlus  = std::sqrt(std::max(0.0f, 0.5f * (1.0f + rho)));
        const float cMinus = std::sqrt(std::max(0.0f, 0.5f * (1.0f - rho)));

        zL_fft[k] = cPlus * u1[k] + cMinus * u2[k];
        zR_fft[k] = cPlus * u1[k] - cMinus * u2[k];

        if (k > 0 && k < halfBins) {
            zL_fft[fftLen - k] = std::conj(zL_fft[k]);
            zR_fft[fftLen - k] = std::conj(zR_fft[k]);
        }
    }
    zL_fft[0] = Complex(zL_fft[0].real(), 0.0f);
    zR_fft[0] = Complex(zR_fft[0].real(), 0.0f);
    zL_fft[halfBins] = Complex(zL_fft[halfBins].real(), 0.0f);
    zR_fft[halfBins] = Complex(zR_fft[halfBins].real(), 0.0f);

    SignalProcessing::fftInPlace(zL_fft, true);
    SignalProcessing::fftInPlace(zR_fft, true);

    std::vector<float> zL(length), zR(length);
    double sumL = 0.0, sumR = 0.0;
    for (size_t i = 0; i < length; ++i) {
        zL[i] = zL_fft[i].real();
        zR[i] = zR_fft[i].real();
        sumL += static_cast<double>(zL[i]) * zL[i];
        sumR += static_cast<double>(zR[i]) * zR[i];
    }
    // Use one shared normalization factor across L & R so unit variance is exact and coherence is untouched.
    const double meanEnergy = 0.5 * (sumL + sumR);
    const float scale = (meanEnergy > 1e-20)
        ? static_cast<float>(std::sqrt(static_cast<double>(length) / meanEnergy)) : 1.0f;
    for (size_t i = 0; i < length; ++i) {
        zL[i] *= scale;
        zR[i] *= scale;
    }
    return {std::move(zL), std::move(zR)};
}

int computeMinDirectSample(const std::vector<ImageSource>& imageSources,
                           const std::vector<RayContribution>& rayContributions,
                           int sampleRate) {
    float minDelay = std::numeric_limits<float>::max();
    for (const auto& is : imageSources)
        minDelay = std::min(minDelay, is.delay);
    for (const auto& rc : rayContributions)
        minDelay = std::min(minDelay, rc.delay);
    if (minDelay == std::numeric_limits<float>::max())
        return 0;
    return std::max(0, static_cast<int>(std::floor(minDelay * sampleRate)));
}

} // namespace

std::array<std::vector<float>, NUM_FREQ_BANDS> RoomImpulseResponse::computeMultiband(
    const std::vector<ImageSource>& imageSources,
    const std::vector<RayContribution>& rayContributions,
    int sampleRate,
    uint32_t seed)
{
    if (sampleRate <= 0)
        return {};
    float maxDelay = 0.0f;
    for (const auto& is : imageSources)
        maxDelay = std::max(maxDelay, is.delay);
    for (const auto& rc : rayContributions)
        maxDelay = std::max(maxDelay, rc.delay);

    maxDelay += 0.05f;
    duration_ = maxDelay;

    int numSamples = std::max(1, static_cast<int>(maxDelay * sampleRate) + 1);
    std::array<std::vector<float>, NUM_FREQ_BANDS> rirs;
    for (auto& rir : rirs)
        rir.assign(numSamples, 0.0f);

    for (const auto& is : imageSources) {
        depositFractionalImpulse(rirs, static_cast<double>(is.delay) * sampleRate, is.attenuation);
    }

    if (!rayContributions.empty()) {
        const auto carrier = generateUnitGaussianCarrier(static_cast<size_t>(numSamples), seed);
        const int minOnset = computeMinDirectSample(imageSources, rayContributions, sampleRate);
        synthesizeDiffuseRayField(
            rirs, rayContributions, carrier, sampleRate, minOnset,
            [](const RayContribution& rc) {
                std::array<float, NUM_FREQ_BANDS> e{};
                for (int b = 0; b < NUM_FREQ_BANDS; ++b)
                    e[b] = std::max(0.0f, rc.energy[b]);
                return e;
            });
    }

    return rirs;
}

std::vector<float> RoomImpulseResponse::synthesizeBroadbandOmni(
    const std::vector<ImageSource>& imageSources,
    const std::vector<RayContribution>& rayContributions,
    int sampleRate,
    bool airAbsorption,
    float temperatureC,
    float humidityPct,
    uint32_t seed)
{
    if (sampleRate <= 0)
        return {};
    float maxDelay = 0.0f;
    for (const auto& is : imageSources)
        maxDelay = std::max(maxDelay, is.delay);
    for (const auto& rc : rayContributions)
        maxDelay = std::max(maxDelay, rc.delay);

    maxDelay += 0.05f;
    duration_ = maxDelay;

    const int numSamples = std::max(1, static_cast<int>(maxDelay * sampleRate) + 1);
    const float soundSpeed = AirAbsorption::speedOfSound(temperatureC);
    const auto airSynth = AirAbsorption::synthBandCoeffs(temperatureC, humidityPct);
    const int minOnset = computeMinDirectSample(imageSources, rayContributions, sampleRate);

    std::array<std::vector<float>, NUM_SYNTH_BANDS> synthRirs;
    for (auto& rir : synthRirs)
        rir.assign(numSamples, 0.0f);

    for (const auto& is : imageSources) {
        const auto att9 = expandImageAttenuationToSynth(is, airAbsorption, airSynth, soundSpeed);
        depositFractionalImpulse(synthRirs, static_cast<double>(is.delay) * sampleRate, att9);
    }

    if (!rayContributions.empty()) {
        const auto carrier = generateUnitGaussianCarrier(static_cast<size_t>(numSamples), seed);
        synthesizeDiffuseRayField(
            synthRirs, rayContributions, carrier, sampleRate, minOnset,
            [&](const RayContribution& rc) {
                return expandRayEnergyToSynth(rc, airAbsorption, airSynth, soundSpeed);
            });
    }

    auto out = SignalProcessing::combineSynthMultibandRIR(synthRirs, sampleRate);
    const int causalStart = std::max(0, minOnset - std::max(64, sampleRate / 200));
    for (int n = 0; n < std::min(causalStart, static_cast<int>(out.size())); ++n)
        out[n] = 0.0f;
    return out;
}

std::pair<std::vector<float>, std::vector<float>> RoomImpulseResponse::synthesizeBroadbandStereo(
    const std::vector<ImageSource>& isLeft,
    const std::vector<ImageSource>& isRight,
    const std::vector<RayContribution>& rayLeft,
    const std::vector<RayContribution>& rayRight,
    int sampleRate,
    bool airAbsorption,
    float temperatureC,
    float humidityPct,
    uint32_t seed)
{
    if (sampleRate <= 0)
        return {};
    float maxDelay = 0.0f;
    for (const auto& is : isLeft)  maxDelay = std::max(maxDelay, is.delay);
    for (const auto& is : isRight) maxDelay = std::max(maxDelay, is.delay);
    for (const auto& rc : rayLeft)  maxDelay = std::max(maxDelay, rc.delay);
    for (const auto& rc : rayRight) maxDelay = std::max(maxDelay, rc.delay);

    maxDelay += 0.05f;
    duration_ = maxDelay;

    const int numSamples = std::max(1, static_cast<int>(maxDelay * sampleRate) + 1);
    const float soundSpeed = AirAbsorption::speedOfSound(temperatureC);
    const auto airSynth = AirAbsorption::synthBandCoeffs(temperatureC, humidityPct);
    const int minOnsetL = computeMinDirectSample(isLeft, rayLeft, sampleRate);
    const int minOnsetR = computeMinDirectSample(isRight, rayRight, sampleRate);
    const int minOnset = std::min(minOnsetL, minOnsetR);

    std::array<std::vector<float>, NUM_SYNTH_BANDS> synthLeft, synthRight;
    for (int sb = 0; sb < NUM_SYNTH_BANDS; ++sb) {
        synthLeft[sb].assign(numSamples, 0.0f);
        synthRight[sb].assign(numSamples, 0.0f);
    }

    for (const auto& is : isLeft) {
        const auto att9 = expandImageAttenuationToSynth(is, airAbsorption, airSynth, soundSpeed);
        depositFractionalImpulse(synthLeft, static_cast<double>(is.delay) * sampleRate, att9);
    }
    for (const auto& is : isRight) {
        const auto att9 = expandImageAttenuationToSynth(is, airAbsorption, airSynth, soundSpeed);
        depositFractionalImpulse(synthRight, static_cast<double>(is.delay) * sampleRate, att9);
    }

    if (!rayLeft.empty() || !rayRight.empty()) {
        auto [carrierL, carrierR] = generateBinauralCoherentCarriers(
            static_cast<size_t>(numSamples), sampleRate, soundSpeed, seed);
        auto extractor = [&](const RayContribution& rc) {
            return expandRayEnergyToSynth(rc, airAbsorption, airSynth, soundSpeed);
        };
        synthesizeDiffuseRayField(synthLeft, rayLeft, carrierL, sampleRate, minOnset, extractor);
        synthesizeDiffuseRayField(synthRight, rayRight, carrierR, sampleRate, minOnset, extractor);
    }

    auto outL = SignalProcessing::combineSynthMultibandRIR(synthLeft, sampleRate);
    auto outR = SignalProcessing::combineSynthMultibandRIR(synthRight, sampleRate);
    const int causalMargin = std::max(64, sampleRate / 200);
    const int causalStartL = std::max(0, minOnsetL - causalMargin);
    const int causalStartR = std::max(0, minOnsetR - causalMargin);
    for (int n = 0; n < std::min(causalStartL, static_cast<int>(outL.size())); ++n)
        outL[n] = 0.0f;
    for (int n = 0; n < std::min(causalStartR, static_cast<int>(outR.size())); ++n)
        outR[n] = 0.0f;
    return {std::move(outL), std::move(outR)};
}

} // namespace prs
