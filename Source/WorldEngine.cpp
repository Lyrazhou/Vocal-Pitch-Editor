#include "WorldEngine.h"
#include <cmath>
#include <algorithm>
#include <cstring>

extern "C" {
#include "world/cheaptrick.h"
#include "world/d4c.h"
#include "world/dio.h"
#include "world/harvest.h"
#include "world/stonemask.h"
#include "world/synthesis.h"
#include "world/matlabfunctions.h"
}

namespace vpe
{

static const double kF0Floor = 71.0;
static const double kF0Ceil  = 1000.0;

static int fftSizeFor (int fs)
{
    CheapTrickOption o;
    InitializeCheapTrickOption (fs, &o);
    o.f0_floor = kF0Floor;
    return GetFFTSizeForCheapTrick (fs, &o);
}

bool analyzeF0 (const AudioSourceData& src, F0Track& out, bool useHarvest,
                std::atomic<float>& progress, std::atomic<bool>& cancel)
{
    out.clear();
    if (src.numSamples <= 0 || src.ch.empty())
        return false;

    const int fs = (int) std::lround (src.sampleRate);
    const int hop = std::max (1, (int) std::lround (src.sampleRate * 0.005));
    const double framePeriod = 1000.0 * hop / src.sampleRate;     // milliseconds

    const int n = (int) src.numSamples;
    std::vector<double> x ((size_t) n, 0.0);
    {
        const int nc = (int) src.ch.size();
        const double gain = 1.0 / (double) nc;
        for (int c = 0; c < nc; ++c)
        {
            const float* s = src.ch[(size_t) c].data();
            for (int i = 0; i < n; ++i)
                x[(size_t) i] += (double) s[i] * gain;
        }
    }
    progress.store (0.05f);

    const int f0Length = useHarvest
        ? GetSamplesForHarvest (fs, n, framePeriod)
        : GetSamplesForDIO (fs, n, framePeriod);

    std::vector<double> tpos ((size_t) f0Length, 0.0);
    std::vector<double> f0 ((size_t) f0Length, 0.0);

    if (useHarvest)
    {
        HarvestOption ho;
        InitializeHarvestOption (&ho);
        ho.f0_floor = kF0Floor;
        ho.f0_ceil = kF0Ceil;
        ho.frame_period = framePeriod;
        Harvest (x.data(), n, fs, &ho, tpos.data(), f0.data());
    }
    else
    {
        DioOption dopt;
        InitializeDioOption (&dopt);
        dopt.f0_floor = kF0Floor;
        dopt.f0_ceil = kF0Ceil;
        dopt.channels_in_octave = 2.0;
        dopt.frame_period = framePeriod;
        dopt.speed = 1;
        dopt.allowed_range = 0.1;
        std::vector<double> coarse ((size_t) f0Length, 0.0);
        Dio (x.data(), n, fs, &dopt, tpos.data(), coarse.data());
        StoneMask (x.data(), n, fs, tpos.data(), coarse.data(), f0Length, f0.data());
    }
    if (cancel.load())
        return false;
    progress.store (0.7f);

    out.sampleRate = src.sampleRate;
    out.hopSamples = hop;
    out.framePeriod = hop / src.sampleRate;
    out.fftSize = fftSizeFor (fs);
    out.f0.assign (f0.begin(), f0.begin() + f0Length);

    // short-term RMS for each frame (for voiced/unvoiced decisions)
    out.rms.assign ((size_t) f0Length, 0.0f);
    const int win = hop * 2;
    double peak = 0.0;
    for (int k = 0; k < f0Length; ++k)
    {
        const int c0 = (int) (out.sampleForFrame (k));
        const int a = std::max (0, c0 - win / 2);
        const int b = std::min (n, c0 + win / 2);
        double acc = 0.0;
        for (int i = a; i < b; ++i) acc += x[(size_t) i] * x[(size_t) i];
        float r = (b > a) ? (float) std::sqrt (acc / (double) (b - a)) : 0.0f;
        out.rms[(size_t) k] = r;
        peak = std::max (peak, (double) r);
    }
    progress.store (1.0f);
    return true;
}

// ---------------------------------------------------------------------------
static void renderChannel (const std::vector<float>& srcCh, int numSrc,
                           int fs, int hop, int fft, double framePeriod,
                           int channelIndex,
                           const F0Track& track, const std::vector<double>& targetF0,
                           juce::int64 startSample, int numSamples,
                           int padFrames, float* dst)
{
    const int n = track.frameCount();
    const int bins = fft / 2 + 1;

    int f0Start = (int) (startSample / hop) - padFrames;
    int f0End   = (int) ((startSample + numSamples) / hop) + padFrames + 2;
    f0Start = std::max (0, std::min (f0Start, n - 1));
    f0End   = std::max (f0Start, std::min (f0End, n - 1));
    const int cnt = f0End - f0Start + 1;
    if (cnt <= 0) { std::fill (dst, dst + numSamples, 0.0f); return; }

    const juce::int64 winStart = (juce::int64) f0Start * hop;
    const int winLen = cnt * hop + fft * 2;
    std::vector<double> x ((size_t) winLen, 0.0);
    {
        juce::int64 s0 = winStart;
        juce::int64 s1 = winStart + winLen;
        int a = (int) std::max (juce::int64 (0), s0);
        int b = (int) std::min ((juce::int64) numSrc, s1);
        for (int i = a; i < b; ++i)
            x[(size_t) (i - (int) s0)] = (double) srcCh[(size_t) i];
    }

    std::vector<double> tpos ((size_t) cnt), f0src ((size_t) cnt), f0mod ((size_t) cnt);
    for (int k = 0; k < cnt; ++k)
    {
        tpos[(size_t) k] = (double) k * hop / fs;
        f0src[(size_t) k] = track.f0[(size_t) (f0Start + k)];
        f0mod[(size_t) k] = targetF0[(size_t) (f0Start + k)];
    }

    CheapTrickOption co;
    InitializeCheapTrickOption (fs, &co);
    co.f0_floor = kF0Floor;
    co.fft_size = fft;
    D4COption dop;
    InitializeD4COption (&dop);

    std::vector<double> spData ((size_t) cnt * bins, 0.0), apData ((size_t) cnt * bins, 0.0);
    std::vector<double*> sp ((size_t) cnt), ap ((size_t) cnt);
    for (int k = 0; k < cnt; ++k)
    {
        sp[(size_t) k] = spData.data() + (size_t) k * bins;
        ap[(size_t) k] = apData.data() + (size_t) k * bins;
    }

    CheapTrick (x.data(), winLen, fs, tpos.data(), f0src.data(), cnt, &co, sp.data());
    D4C (x.data(), winLen, fs, tpos.data(), f0src.data(), cnt, fft, &dop, ap.data());

    const int yLen = (cnt - 1) * hop + fft * 2 + hop;
    std::vector<double> y ((size_t) yLen, 0.0);
    Synthesis (f0mod.data(), cnt, sp.data(), ap.data(), fft, framePeriod * 1000.0, fs, yLen, y.data());

    const juce::int64 p0 = startSample - winStart;   // offset of wanted region inside y
    for (int i = 0; i < numSamples; ++i)
    {
        const juce::int64 j = p0 + i;
        dst[i] = (j >= 0 && j < yLen) ? (float) y[(size_t) j] : 0.0f;
    }
}

bool renderChunk (const AudioSourceData& src, const F0Track& track,
                  const std::vector<double>& targetF0,
                  juce::int64 startSample, int numSamples,
                  int outChannels, float* const* out,
                  int padFrames)
{
    if (numSamples <= 0 || src.ch.empty()) return false;
    if ((int) targetF0.size() != track.frameCount()) return false;
    const int fs = (int) std::lround (src.sampleRate);
    const int fft = track.fftSize;

    for (int c = 0; c < outChannels; ++c)
    {
        const int sc = std::min (c, (int) src.ch.size() - 1);
        renderChannel (src.ch[(size_t) sc], (int) src.numSamples, fs, track.hopSamples, fft,
                       track.framePeriod, c, track, targetF0, startSample, numSamples, padFrames, out[c]);
    }
    return true;
}

} // namespace vpe
