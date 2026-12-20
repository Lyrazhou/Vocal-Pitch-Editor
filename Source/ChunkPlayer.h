#pragma once
#include "ChunkRenderer.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

namespace vpe
{

// Streams the chunks produced by ChunkRenderer to the audio device.
//
// v261220A fixes:
//  - the renderer pointer is required (v261218A never bound it, so the app
//    played pure silence while the test tone, mixed in later, was audible);
//  - chunks are re-fetched on every audio block (a chunk that was still being
//    rendered when playback entered it used to stay silent for its whole length);
//  - when the next chunk is not ready the position is held (no silent skipping);
//  - output peak level / starvation counters for diagnostics.
class ChunkPlayer : public juce::AudioSource
{
public:
    void setRenderer (ChunkRenderer* r) { renderer = r; }
    ChunkRenderer* getRenderer() const { return renderer; }
    void setSourceInfo (juce::int64 lengthSamples, double srcSampleRate, int channels);
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;

    void play();
    void stop();
    bool isPlaying() const { return playing.load(); }
    void setPosition (juce::int64 srcSample);
    juce::int64 getPosition() const { return pos.load(); }
    juce::int64 getLength() const { return length; }

    void setLoop (bool on, juce::int64 a, juce::int64 b);
    bool isLooping() const { return loopEnabled.load(); }
    juce::int64 getLoopStart() const { return loopStart.load(); }
    juce::int64 getLoopEnd() const { return loopEnd.load(); }
    double getSourceSampleRate() const { return srcSr; }
    double getDeviceSampleRate() const { return devSr; }
    double getResampleRatio() const { return ratio; }

    // true when every chunk needed to play from 'srcSample' has been rendered
    bool isChunkReady (juce::int64 srcSample) const;

    // ---- diagnostics (GUI thread)
    float getPeak() const { return peakLevel.load(); }             // decaying peak, 0..1
    juce::int64 getStarvedBlocks() const { return starvedBlocks.load(); }
    juce::int64 getMixedBlocks() const { return mixedBlocks.load(); }
    juce::int64 getUnderrunSamples() const { return underrunSamples.load(); }

private:
    bool mixSource (int numSamples);      // returns false when starved (nothing mixed)
    void updateRatio();

    juce::CriticalSection lock;
    ChunkRenderer* renderer = nullptr;
    std::atomic<bool> playing { false };
    std::atomic<juce::int64> pos { 0 };
    juce::int64 length = 0;
    double srcSr = 44100.0, devSr = 44100.0;
    double ratio = 1.0;
    int srcChannels = 1;
    std::atomic<bool> loopEnabled { false };
    std::atomic<juce::int64> loopStart { 0 }, loopEnd { 0 };
    juce::LagrangeInterpolator interp[2];
    std::vector<float> tmp[2];
    float fade = 0.0f;
    bool fadeUp = false;

    std::atomic<float> peakLevel { 0.0f };
    std::atomic<juce::int64> starvedBlocks { 0 }, mixedBlocks { 0 }, underrunSamples { 0 };
};

} // namespace vpe
