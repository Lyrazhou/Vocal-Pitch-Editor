// Offline test of the streaming playback path (ChunkRenderer + ChunkPlayer).
// usage: vpe_player_test test_in.wav [out.wav]
#include "../Source/Project.h"
#include "../Source/ChunkRenderer.h"
#include "../Source/ChunkPlayer.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
#include <chrono>
#include <thread>
#include <cmath>

using namespace vpe;

static double estPitch (const std::vector<float>& x, int sr, int a, int b)
{
    // normalised autocorrelation pitch estimate in [60, 1000] Hz
    const int n = b - a;
    if (n < 2048) return 0;
    const int minLag = sr / 1000, maxLag = sr / 60;
    std::vector<double> c ((size_t) maxLag + 2, 0.0);
    for (int lag = minLag; lag <= maxLag && lag < n / 2; ++lag)
    {
        double s = 0, e1 = 0, e2 = 0;
        for (int i = 0; i < n / 2; ++i)
        {
            const double v1 = x[(size_t) (a + i)], v2 = x[(size_t) (a + i + lag)];
            s += v1 * v2; e1 += v1 * v1; e2 += v2 * v2;
        }
        c[(size_t) lag] = s / std::sqrt (e1 * e2 + 1e-20);
    }
    double bestV = -2.0;
    for (int lag = minLag + 1; lag < maxLag; ++lag) bestV = std::max (bestV, c[(size_t) lag]);
    int bestLag = 0;   // lowest lag that is close to the best correlation (avoids subharmonics)
    for (int lag = minLag + 1; lag < maxLag; ++lag)
        if (c[(size_t) lag] >= 0.9 * bestV && c[(size_t) lag] >= c[(size_t) lag - 1] && c[(size_t) lag] >= c[(size_t) lag + 1]) { bestLag = lag; break; }
    const double a1 = c[(size_t) bestLag - 1], a2 = c[(size_t) bestLag], a3 = c[(size_t) bestLag + 1];
    const double d = (a1 - a3) / (2.0 * (a1 - 2.0 * a2 + a3) + 1e-12);
    return sr / (bestLag + d);
}

int main (int argc, char** argv)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (argv[1])));
    if (! r) { puts ("cannot open"); return 1; }
    Project pr;
    pr.audio.sampleRate = r->sampleRate;
    pr.audio.numSamples = r->lengthInSamples;
    pr.audio.numChannels = 1;
    pr.audio.ch.assign (1, std::vector<float> ((size_t) pr.audio.numSamples, 0.0f));
    {
        juce::AudioBuffer<float> tmp (2, 1 << 18);
        for (juce::int64 pos = 0; pos < pr.audio.numSamples; pos += tmp.getNumSamples())
        {
            const int n = (int) std::min ((juce::int64) tmp.getNumSamples(), pr.audio.numSamples - pos);
            if (! r->read (&tmp, 0, n, pos, true, true)) break;
            std::memcpy (pr.audio.ch[0].data() + pos, tmp.getReadPointer (0), sizeof (float) * (size_t) n);
        }
    }
    std::atomic<float> prog { 0 }; std::atomic<bool> cancel { false };
    analyzeF0 (pr.audio, pr.track, false, prog, cancel);
    pr.detectNotes();
    auto ns0 = pr.snapshot();
    printf ("notes detected: %d\n", (int) ns0->notes.size());
    if (ns0->notes.empty()) return 2;

    // shift note 1 up a semitone (the same edit the UI performs)
    pr.selectAll (true);
    pr.pushUndo();
    pr.modify ([] (std::vector<Note>& v) { for (auto& n : v) if (n.selected) n.targetMidi = n.origMidi + 1.0; });
    auto ns = pr.snapshot();
    auto tgt = std::make_shared<std::vector<double>> (pr.computeTargetF0 (*ns));

    ChunkRenderer rend;
    rend.setSource (&pr.audio, &pr.track);
    rend.setNotes (ns, tgt, 0.0, pr.duration());
    rend.start();

    {
        const auto r0 = std::chrono::steady_clock::now();
        while (rend.renderedCount() < rend.numChunks() && std::chrono::duration<double> (std::chrono::steady_clock::now() - r0).count() < 60.0)
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        printf ("prerender: %d chunks in %.0f ms (%.0f ms/chunk of %.2f s audio)\n", rend.numChunks(),
                std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - r0).count(),
                std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - r0).count() / rend.numChunks(),
                0.75);
    }
    ChunkPlayer play;
    play.setRenderer (&rend);
    play.setSourceInfo (pr.audio.numSamples, pr.audio.sampleRate, 1);
    const double devSr = getenv ("VPE_DEVRATE") ? atof (getenv ("VPE_DEVRATE")) : 44100.0;
    const double ratio = pr.audio.sampleRate / devSr;
    play.prepareToPlay (512, devSr);
    play.setPosition (0);
    play.play();

    const juce::int64 outLen = (juce::int64) std::ceil ((double) pr.audio.numSamples / ratio) + 16;
    std::vector<float> out ((size_t) outLen, 0.0f);
    juce::int64 done = 0;
    juce::AudioBuffer<float> buf (2, 512);
    const auto t0 = std::chrono::steady_clock::now();
    while (done < outLen - 16)
    {
        if (std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() > 120.0) { puts ("timeout"); break; }
        // real devices just wait for the chunk (the player holds its position); the test waits too
        while (! play.isChunkReady (play.getPosition()) && std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() < 120.0)
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        juce::AudioSourceChannelInfo info (&buf, 0, 512);
        play.getNextAudioBlock (info);
        const int n = (int) std::min ((juce::int64) 512, outLen - done);
        std::memcpy (out.data() + done, buf.getReadPointer (0), sizeof (float) * (size_t) n);
        done += n;
        std::this_thread::sleep_for (std::chrono::microseconds ((long) (1.3e6 * 512 / devSr)));   // slightly slower than real-time so the renderer keeps up
    }
    const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    play.stop();
    rend.stop();
    int silent = 0, zeros = 0;
    const int sr = 44100;
    for (int i = 0; i < sr; ++i) if (std::abs (out[(size_t) i]) > 1e-5f) ++silent;
    for (float v : out) if (v == 0.0f) ++zeros;
    printf ("stream: %.0f ms wall, first-second nonzero samples %d/%d, zero samples %d/%d, starved blocks %lld\n", ms, silent, sr, zeros, (int) out.size(), (long long) play.getStarvedBlocks());
    const double base[4] = { 261.63, 329.63, 392.0, 440.0 };
    int bad = 0;
    for (int k = 0; k < 4; ++k)
    {
        const int a = (int) (sr * (k * 1.5 + 0.35)), b = (int) (sr * (k * 1.5 + 1.15));
        const double f = estPitch (out, (int) std::lround (devSr), a, b);
        const double exp = base[k] * std::pow (2.0, 1.0 / 12.0);
        const double st = 12.0 * std::log2 (f / exp);
        const bool ok = std::abs (st) < 0.5;   // correlation estimate on a windowed, vibrato-bearing signal is only this precise
        if (! ok) ++bad;
        printf ("seg %d: %.2f Hz  expected %.2f Hz  (%+.2f st) %s\n", k, f, exp, st, ok ? "OK" : "FAIL");
    }
    if (argc > 2)
    {
        FILE* f = std::fopen (argv[2], "wb");
        std::fwrite (out.data(), 4, out.size(), f);
        std::fclose (f);
    }
    printf (bad == 0 ? "PLAYER TEST PASSED\n" : "PLAYER TEST FAILED\n");
    return bad == 0 ? 0 : 3;
}
