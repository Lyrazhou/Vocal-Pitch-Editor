#include "ChunkPlayer.h"
#include <algorithm>
#include <cmath>

namespace vpe
{

void ChunkPlayer::updateRatio()
{
    ratio = srcSr > 0.0 && devSr > 0.0 ? srcSr / devSr : 1.0;
    for (auto& ip : interp) ip.reset();
}

void ChunkPlayer::setSourceInfo (juce::int64 lengthSamples, double srcSampleRate, int channels)
{
    const juce::ScopedLock l (lock);
    playing.store (false);
    length = lengthSamples;
    srcSr = srcSampleRate > 0.0 ? srcSampleRate : 44100.0;
    srcChannels = std::max (1, std::min (2, channels));
    updateRatio();
    pos.store (0);
    loopEnabled.store (false);
    for (auto& t : tmp) t.clear();
    fade = 0.0f; fadeUp = false;
    starvedBlocks.store (0); mixedBlocks.store (0); underrunSamples.store (0);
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
    updateRatio();
}

void ChunkPlayer::releaseResources() {}

bool ChunkPlayer::isChunkReady (juce::int64 srcSample) const
{
    if (! renderer) return false;
    const int L = renderer->chunkLen();
    if (L <= 0 || length <= 0) return false;
    const juce::int64 p = std::clamp (srcSample, (juce::int64) 0, length);
    const int ci = (int) (p / L);
    if (! renderer->isChunkReady (ci)) return false;
    // only the first ramp of a chunk is crossfaded with the head of the next one
    const juce::int64 nextStart = (juce::int64) (ci + 1) * L;
    if (p - (juce::int64) ci * L < renderer->rampLen() && nextStart < length && ! renderer->isChunkReady (ci + 1)) return false;
    return true;
}

// Mixes 'numSamples' source samples starting at pos into tmp[].  Returns false
// (and mixes nothing) while the chunk at the current position is still being
// rendered - the caller then holds the position instead of playing silence.
bool ChunkPlayer::mixSource (int numSamples)
{
    for (int c = 0; c < 2; ++c)
    {
        tmp[c].resize ((size_t) numSamples);
        std::fill (tmp[c].begin(), tmp[c].end(), 0.0f);
    }
    if (! renderer) return false;

    const int L = renderer->chunkLen();
    const int R = renderer->rampLen();
    if (L <= 0 || R <= 0) return false;

    juce::int64 p = pos.load();
    const juce::int64 n = length;
    const bool looping = loopEnabled.load();
    const juce::int64 la = loopStart.load(), lb = loopEnd.load();

    int done = 0;
    while (done < numSamples && p < n)
    {
        const int ci = (int) (p / L);

        // fetch fresh every block / chunk boundary - never keep a stale null
        std::shared_ptr<const ChunkBuffers> cb[2];
        if (! renderer->fetchChunk (ci, cb[0])) return false;
        if (! cb[0]) return false;                       // not rendered yet
        const juce::int64 nextStart = (juce::int64) (ci + 1) * L;
        // the next chunk only contributes to the crossfade at the start of this one
        const bool needNext = (p - (juce::int64) ci * L) < R && nextStart < n;
        if (needNext)
        {
            if (! renderer->fetchChunk (ci + 1, cb[1])) return false;
            if (! cb[1]) return false;                   // head of next chunk not rendered yet
        }

        int untilBoundary = (int) std::min ((juce::int64) (numSamples - done), (juce::int64) (nextStart - p));
        if (looping && p < lb) untilBoundary = (int) std::min ((juce::int64) untilBoundary, (juce::int64) (lb - p));
        if (untilBoundary <= 0)
        {
            if (looping) { p = la; continue; }
            break;
        }

        for (int i = 0; i < untilBoundary; ++i, ++done, ++p)
        {
            float vL = 0.0f, vR = 0.0f;
            for (int k = 0; k < 2; ++k)
            {
                const auto& c = cb[k];
                if (! c) continue;
                const juce::int64 x64 = p - c->offset;
                if (x64 < 0 || x64 >= c->len) continue;
                const int x = (int) x64;
                const int len = c->len;
                float w = 1.0f;
                if (x < R) w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) x / (float) R);
                else if (x >= L) w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (len - 1 - x) / (float) R);
                const float l = c->data[0][(size_t) x];
                const float r = c->channels > 1 ? c->data[1][(size_t) x] : l;
                vL += l * w; vR += r * w;
            }
            tmp[0][(size_t) done] = vL;
            tmp[1][(size_t) done] = vR;
        }

        if (looping && p >= lb) p = la;
    }

    pos.store (p);
    return done > 0;
}

void ChunkPlayer::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    const juce::ScopedTryLock l (lock);
    if (! l.isLocked())
    {
        info.clearActiveBufferRegion();
        return;
    }
    if (! playing.load() || ! renderer || length <= 0)
    {
        fade = 0.0f;
        info.clearActiveBufferRegion();
        peakLevel.store (peakLevel.load() * 0.8f);
        return;
    }

    const int nOut = info.numSamples;
    const bool resample = std::abs (ratio - 1.0) > 1e-6;
    const int nIn = resample ? (int) std::ceil (ratio * (double) nOut) + 8 : nOut;

    if (! mixSource (nIn))
    {
        // chunk not rendered yet: hold the position, output silence (no clicks, no skipping)
        info.clearActiveBufferRegion();
        fade = 0.0f;
        starvedBlocks.fetch_add (1);
        underrunSamples.fetch_add (nOut);
        return;
    }
    mixedBlocks.fetch_add (1);

    const int ch = std::min (2, info.buffer->getNumChannels());
    if (! resample)
    {
        for (int c = 0; c < ch; ++c)
            info.buffer->copyFrom (c, info.startSample, tmp[c].data(), nOut);
    }
    else
    {
        // JUCE's interpolator consumes only as many input samples as it needed;
        // rewind the play position by the rest so they are used by the next block.
        int usedInput = nIn;
        for (int c = 0; c < ch; ++c)
        {
            int numOut = nOut;
            usedInput = std::min (usedInput, interp[c].process (ratio, tmp[c].data(), info.buffer->getWritePointer (c, info.startSample), numOut, nIn, 0));
        }
        const juce::int64 back = std::max ((juce::int64) 0, (juce::int64) (nIn - usedInput));
        pos.store (std::max ((juce::int64) 0, pos.load() - back));
    }

    // short fades to avoid clicks on start / stop
    const float step = 1.0f / (float) std::max (1, (int) (devSr * 0.01));
    float pk = 0.0f;
    for (int i = 0; i < nOut; ++i)
    {
        if (fadeUp) { fade = std::min (1.0f, fade + step); }
        else        { fade = std::max (0.0f, fade - step); }
        for (int c = 0; c < ch; ++c)
        {
            const float v = info.buffer->getSample (c, info.startSample + i) * fade;
            const float s = std::isfinite (v) ? v : 0.0f;
            info.buffer->setSample (c, info.startSample + i, s);
            pk = std::max (pk, std::abs (s));
        }
    }
    peakLevel.store (std::max (pk, peakLevel.load() * 0.85f));
}

} // namespace vpe
