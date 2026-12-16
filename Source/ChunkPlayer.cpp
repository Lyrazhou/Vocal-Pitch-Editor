#include "ChunkPlayer.h"
#include <algorithm>
#include <cmath>

namespace vpe
{

void ChunkPlayer::setSourceInfo (juce::int64 lengthSamples, double srcSampleRate, int channels)
{
    const juce::ScopedLock l (lock);
    playing.store (false);
    length = lengthSamples;
    srcSr = srcSampleRate;
    srcChannels = std::max (1, std::min (2, channels));
    ratio = srcSr / devSr;
    pos.store (0);
    loopEnabled.store (false);
    for (auto& t : tmp) t.clear();
    for (auto& ip : interp) ip.reset();
    fade = 0.0f; fadeUp = false;
}

void ChunkPlayer::play()
{
    const juce::ScopedLock l (lock);
    if (length <= 0) return;
    if (pos.load() >= length - 10) pos.store (0);
    playing.store (true);
    fadeUp = true;
}

void ChunkPlayer::stop()
{
    playing.store (false);
    fade = 0.0f;
    fadeUp = false;
}

void ChunkPlayer::setPosition (juce::int64 srcSample)
{
    pos.store (std::clamp (srcSample, (juce::int64) 0, std::max ((juce::int64) 0, length)));
    for (auto& ip : interp) ip.reset();
}

void ChunkPlayer::setLoop (bool on, juce::int64 a, juce::int64 b)
{
    if (b <= a) on = false;
    loopStart.store (std::max ((juce::int64) 0, a));
    loopEnd.store (std::min (length, b));
    loopEnabled.store (on && b > a);
}

void ChunkPlayer::prepareToPlay (int, double sampleRate)
{
    const juce::ScopedLock l (lock);
    devSr = sampleRate > 0 ? sampleRate : 44100.0;
    ratio = srcSr / devSr;
    for (auto& ip : interp) ip.reset();
}

void ChunkPlayer::releaseResources() {}

void ChunkPlayer::mixSource (int numSamples)
{
    for (int c = 0; c < 2; ++c)
    {
        tmp[c].resize ((size_t) numSamples);
        std::fill (tmp[c].begin(), tmp[c].end(), 0.0f);
    }
    if (! renderer) return;

    const int L = renderer->chunkLen();
    const int R = renderer->rampLen();
    if (L <= 0) return;

    juce::int64 p = pos.load();
    const juce::int64 n = length;
    const bool looping = loopEnabled.load();
    const juce::int64 la = loopStart.load(), lb = loopEnd.load();

    std::shared_ptr<const ChunkBuffers> cached[2];
    int cachedBase = -100000;

    int done = 0;
    while (done < numSamples && p < n)
    {
        const int ci = (int) (p / L);
        int untilBoundary = (int) std::min ((juce::int64) (numSamples - done), ((juce::int64) (ci + 1) * L) - p);
        if (looping && p < lb) untilBoundary = (int) std::min ((juce::int64) untilBoundary, lb - p);
        if (untilBoundary <= 0) { p = looping ? la : n; break; }

        if (ci != cachedBase)
        {
            cachedBase = ci;
            for (int k = 0; k < 2; ++k)
            {
                std::shared_ptr<const ChunkBuffers> tmpPtr;
                if (renderer->fetchChunk (ci - 1 + k, tmpPtr)) cached[k] = tmpPtr;
            }
        }

        for (int i = 0; i < untilBoundary; ++i, ++done, ++p)
        {
            float vL = 0.0f, vR = 0.0f;
            for (int k = 0; k < 2; ++k)
            {
                auto& cb = cached[k];
                if (! cb) continue;
                const juce::int64 x64 = p - cb->offset;
                if (x64 < 0 || x64 >= cb->len) continue;
                const int x = (int) x64;
                const int len = cb->len;
                float w = 1.0f;
                if (x < R) w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) x / (float) R);
                else if (x >= L) w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (len - 1 - x) / (float) R);
                const float l = cb->data[0][(size_t) x];
                const float r = cb->channels > 1 ? cb->data[1][(size_t) x] : l;
                vL += l * w; vR += r * w;
            }
            tmp[0][(size_t) done] = vL;
            tmp[1][(size_t) done] = vR;
        }
        if (looping && p >= lb)
        {
            p = la;
            cachedBase = -100000;
        }
    }
    pos.store (p);
}

void ChunkPlayer::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    const juce::ScopedTryLock l (lock);
    if (! l.isLocked())
    {
        info.clearActiveBufferRegion();
        return;
    }
    if (! playing.load())
    {
        fade = 0.0f;
        info.clearActiveBufferRegion();
        return;
    }
    const int nOut = info.numSamples;
    const int nIn = std::max (8, (int) std::ceil (nOut * ratio) + 8);
    mixSource (nIn);

    const int ch = std::min (2, info.buffer->getNumChannels());
    int usedInput = nIn;
    for (int c = 0; c < ch; ++c)
    {
        if (std::abs (ratio - 1.0) < 1e-6)
            info.buffer->copyFrom (c, info.startSample, tmp[c].data(), nOut);
        else
        {
            int numOut = nOut;
            usedInput = std::min (usedInput, interp[c].process (ratio, tmp[c].data(), info.buffer->getWritePointer (c, info.startSample), numOut, nIn, 0));
        }
    }

    // the interpolator only consumes 'usedInput' of the nIn samples that were mixed, so
    // rewind the play position by the rest to keep the input stream phase-continuous
    if (std::abs (ratio - 1.0) >= 1e-6)
        pos.store (std::max ((juce::int64) 0, pos.load() - (juce::int64) (nIn - usedInput)));

    // short fades to avoid clicks on start / stop
    const float step = 1.0f / (float) std::max (1, (int) (devSr * 0.01));
    for (int i = 0; i < nOut; ++i)
    {
        if (fadeUp) { fade = std::min (1.0f, fade + step); }
        else        { fade = std::max (0.0f, fade - step); }
        for (int c = 0; c < ch; ++c)
        {
            const float v = info.buffer->getSample (c, info.startSample + i) * fade;
            info.buffer->setSample (c, info.startSample + i, std::isfinite (v) ? v : 0.0f);
        }
    }
}

} // namespace vpe
