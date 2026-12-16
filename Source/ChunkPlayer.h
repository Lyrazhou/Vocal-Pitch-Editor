#pragma once
#include "ChunkRenderer.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

namespace vpe
{

class ChunkPlayer : public juce::AudioSource
{
public:
    void setRenderer (ChunkRenderer* r) { renderer = r; }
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

private:
    void mixSource (int numSamples);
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
};

} // namespace vpe
