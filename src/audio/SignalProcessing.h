#pragma once

#include "acoustics/AirAbsorption.h"
#include "core/Material.h"

#include <array>
#include <complex>
#include <utility>
#include <vector>

namespace prs {

namespace SignalProcessing {

void normalize(std::vector<float>& signal, float headroom = 0.95f);

void fftInPlace(std::vector<std::complex<float>>& a, bool invert);
size_t nextPow2(size_t n);

std::vector<float> convolve(const std::vector<float>& signal,
                            const std::vector<float>& impulse);

std::vector<float> fftConvolve(const std::vector<float>& signal,
                               const std::vector<float>& impulse);

std::pair<std::vector<float>, std::vector<float>> fftConvolveStereo(
    const std::vector<float>& signal,
    const std::vector<float>& impulseLeft,
    const std::vector<float>& impulseRight);

std::vector<float> bandpassFilter(const std::vector<float>& signal,
                                  int sampleRate, float centerFreq);

std::vector<float> combineMultibandRIR(
    const std::array<std::vector<float>, NUM_FREQ_BANDS>& bandRIRs,
    int sampleRate);

std::vector<float> combineSynthMultibandRIR(
    const std::array<std::vector<float>, NUM_SYNTH_BANDS>& synthBandRIRs,
    int sampleRate);

std::array<std::vector<float>, NUM_SYNTH_BANDS> splitPeriodicIntoSynthBands(
    const std::vector<float>& periodicSignal,
    size_t outputLength,
    int sampleRate);

std::vector<float> resample(const std::vector<float>& signal,
                            int srcSampleRate,
                            int dstSampleRate);

} // namespace SignalProcessing

} // namespace prs
