#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

namespace vpe
{

// ---------------------------------------------------------------- audio source
struct AudioSourceData
{
    double sampleRate = 44100.0;
    int numChannels = 1;
    juce::int64 numSamples = 0;
    std::vector<std::vector<float>> ch;          // one vector per channel

    double duration() const noexcept { return sampleRate > 0.0 ? (double) numSamples / sampleRate : 0.0; }
    void clear() { ch.clear(); numSamples = 0; numChannels = 1; sampleRate = 44100.0; }
};

// ---------------------------------------------------------------- f0 track
struct F0Track
{
    std::vector<double> f0;                       // Hz, 0 = unvoiced
    std::vector<float> rms;
    double framePeriod = 0.005;                   // seconds
    double sampleRate = 44100.0;
    int hopSamples = 220;
    int fftSize = 2048;

    int frameCount() const noexcept { return (int) f0.size(); }
    double frameTime (int i) const noexcept { return (double) i * framePeriod; }
    int frameForSample (juce::int64 s) const noexcept { return (int) (s / hopSamples); }
    juce::int64 sampleForFrame (int f) const noexcept { return (juce::int64) f * (juce::int64) hopSamples; }
    void clear() { f0.clear(); rms.clear(); }
};

// Runs WORLD (DIO+StoneMask or Harvest) on the mono downmix of src.
// progress goes 0..1 (coarse). Returns false when cancelled.
bool analyzeF0 (const AudioSourceData& src, F0Track& out, bool useHarvest,
                std::atomic<float>& progress, std::atomic<bool>& cancel);

// Render audio samples [startSample, startSample + numSamples) with WORLD synthesis.
// targetF0 must have frameCount() entries (Hz). The signal is rendered with the
// spectral envelope / aperiodicity of the original audio (formant preserving).
// outCh must be 1 or 2; out[0] (and out[1]) receive numSamples floats.
bool renderChunk (const AudioSourceData& src, const F0Track& track,
                  const std::vector<double>& targetF0,
                  juce::int64 startSample, int numSamples,
                  int outChannels, float* const* out,
                  int padFrames);

} // namespace vpe
