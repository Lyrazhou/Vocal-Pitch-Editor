// Offline test of the WORLD analysis / note detection / re-synthesis chain.
#include "../Source/Project.h"
#include <juce_core/juce_core.h>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <vector>

using namespace vpe;

static double estPitch (const std::vector<float>& x, int sr, int a, int b)
{
    // autocorrelation pitch estimate in [60, 1000] Hz
    const int n = b - a;
    if (n < 2048) return 0;
    const int minLag = sr / 1000, maxLag = sr / 60;
    std::vector<double> best (maxLag + 1, 0.0);
    double bestV = -1; int bestLag = 0;
    for (int lag = minLag; lag <= maxLag && lag < n / 2; ++lag)
    {
        double s = 0;
        for (int i = 0; i < n / 2; ++i) s += x[(size_t) (a + i)] * x[(size_t) (a + i + lag)];
        best[(size_t) lag] = s;
    }
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        if (best[(size_t) lag] > bestV && best[(size_t) lag] > best[(size_t) lag - 1] && (lag + 1 > maxLag || best[(size_t) lag] > best[(size_t) lag + 1]))
        { bestV = best[(size_t) lag]; bestLag = lag; }
    }
    // parabolic interpolation
    if (bestLag > 0 && bestLag < maxLag)
    {
        double a1 = best[bestLag - 1], a2 = best[bestLag], a3 = best[bestLag + 1];
        double d = (a1 - a3) / (2 * (a1 - 2 * a2 + a3) + 1e-12);
        return sr / (bestLag + d);
    }
    return sr / (double) bestLag;
}

static void writeWav16 (const juce::File& f, const std::vector<float>& x, int sr, int nch = 1)
{
    f.deleteFile();
    juce::FileOutputStream os (f);
    if (! os.openedOk()) return;
    const int n = (int) x.size();
    const int dataBytes = n * 2;
    auto w32 = [&] (juce::uint32 v) { os.write (&v, 4); };
    auto w16 = [&] (juce::uint16 v) { os.write (&v, 2); };
    os.write ("RIFF", 4); w32 (36 + dataBytes); os.write ("WAVEfmt ", 8);
    w32 (16); w16 (1); w16 ((juce::uint16) nch); w32 ((juce::uint32) sr); w32 ((juce::uint32) sr * 2 * nch); w16 (2 * nch); w16 (16);
    os.write ("data", 4); w32 ((juce::uint32) dataBytes);
    for (float v : x) w16 ((juce::uint16) (juce::int16) (std::clamp (v, -1.0f, 1.0f) * 32767.0f));
}

int main (int argc, char** argv)
{
    const int sr = 44100;
    const double dur = 6.0;
    const int N = (int) (sr * dur);
    std::vector<float> sig ((size_t) N, 0.0f);
    // four sustained notes with vibrato: C4, E4, G4, A4
    const double notesHz[4] = { 261.63, 329.63, 392.0, 440.0 };
    double ph[7] = {0,0,0,0,0,0,0};
    for (int i = 0; i < N; ++i)
    {
        const double t = (double) i / sr;
        const int seg = std::min (3, (int) (t / 1.5));
        const double local = t - seg * 1.5;
        const double env = std::min (1.0, local * 8.0) * std::min (1.0, (1.5 - local) * 8.0);
        const double vib = 1.0 + 0.012 * std::sin (2 * juce::MathConstants<double>::pi * 5.0 * t) * std::min (1.0, local);
        double s = 0;
        for (int h = 1; h <= 6; ++h)
        {
            ph[h] += 2 * juce::MathConstants<double>::pi * notesHz[seg] * h * vib / sr;
            s += std::sin (ph[h]) / h;
        }
        sig[(size_t) i] = (float) (s * 0.25 * env);
    }

    Project pr;
    pr.audio.sampleRate = sr;
    pr.audio.numChannels = 1;
    pr.audio.numSamples = N;
    pr.audio.ch.push_back (sig);

    auto t0 = std::chrono::steady_clock::now();
    std::atomic<float> prog { 0.0f }; std::atomic<bool> cancel { false };
    analyzeF0 (pr.audio, pr.track, false, prog, cancel);
    auto t1 = std::chrono::steady_clock::now();
    printf ("analysis: %.0f ms, frames %d, fft %d, hop %d\n", std::chrono::duration<double, std::milli> (t1 - t0).count(), pr.track.frameCount(), pr.track.fftSize, pr.track.hopSamples);

    pr.detectNotes();
    auto ns = pr.snapshot();
    printf ("notes: %d\n", (int) ns->notes.size());
    for (auto& n : ns->notes)
        printf ("  %.3f-%.3f  %.2f (%s)  vib %.0f%%\n", n.start, n.end, n.origMidi, Project::noteLabel (n.origMidi).toRawUTF8(), n.vibrato * 100);

    // split / merge / delete / undo sanity
    {
        pr.selectAll (true);
        pr.pushUndo();
        const int id0 = ns->notes[0].id;
        const int nid = pr.splitNote (id0, (ns->notes[0].start + ns->notes[0].end) * 0.5);
        auto a = pr.snapshot();
        printf ("split: new id %d, notes %d\n", nid, (int) a->notes.size());
        pr.undo();
        a = pr.snapshot();
        printf ("undo split: notes %d\n", (int) a->notes.size());
        // merge the two middle notes: select them, then merge
        pr.modify ([] (std::vector<Note>& v) { for (size_t i = 0; i < v.size(); ++i) v[i].selected = (i == 1 || i == 2); });
        pr.pushUndo();
        pr.mergeSelected();
        auto b = pr.snapshot();
        printf ("merge: notes %d (first merged: %.2f-%.2f)\n", (int) b->notes.size(), b->notes.size() > 1 ? b->notes[1].start : 0.0, b->notes.size() > 1 ? b->notes[1].end : 0.0);
        pr.undo();
        pr.selectAll (false);
    }

    // shift note 2 up by +2 semitones, note 3 down by -1
    pr.pushUndo();
    pr.modify ([] (std::vector<Note>& v) {
        if (v.size() > 1) v[1].targetMidi = v[1].origMidi + 2.0;
        if (v.size() > 2) v[2].targetMidi = v[2].origMidi - 1.0;
    });
    ns = pr.snapshot();
    auto tgt = std::make_shared<std::vector<double>> (pr.computeTargetF0 (*ns));

    // chunked render (same geometry as player: L chunk, R ramp)
    const int L = sr * 3 / 4, R = (int) (0.015 * sr);
    const int len = L + 2 * R;
    std::vector<float> out ((size_t) N, 0.0f);
    auto t2 = std::chrono::steady_clock::now();
    const int nChunks = (N + L - 1) / L;
    for (int c = 0; c < nChunks; ++c)
    {
        std::vector<float> a ((size_t) len, 0.0f), b ((size_t) len, 0.0f);
        float* o[2] = { a.data(), b.data() };
        const juce::int64 off = (juce::int64) c * L - R;
        renderChunk (pr.audio, pr.track, *tgt, off, len, 1, o, 40);
        for (int i = 0; i < len; ++i)
        {
            const juce::int64 p = off + i;
            if (p < 0 || p >= N) continue;
            double w = 1.0;
            if (i < R) w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * i / R);
            if (i > len - 1 - R) w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (len - 1 - i) / R);
            out[(size_t) p] += (float) (a[(size_t) i] * w);
        }
    }
    auto t3 = std::chrono::steady_clock::now();
    printf ("render: %.0f ms for %.1fs (chunks %d, x%.1f realtime)\n", std::chrono::duration<double, std::milli> (t3 - t2).count(), dur, nChunks, dur / std::chrono::duration<double> (t3 - t2).count());

    // measure pitch in each note region (avoid note borders)
    for (int k = 0; k < 4; ++k)
    {
        const int a = (int) (sr * (k * 1.5 + 0.35)), b = (int) (sr * (k * 1.5 + 1.15));
        const double in = estPitch (sig, sr, a, b);
        const double ou = estPitch (out, sr, a, b);
        double expected = notesHz[k];
        if (k == 1) expected *= std::pow (2.0, 2.0 / 12.0);
        if (k == 2) expected *= std::pow (2.0, -1.0 / 12.0);
        printf ("note %d: in %.2f Hz  out %.2f Hz  expected %.2f Hz\n", k, in, ou, expected);
    }
    if (argc > 1)   // optional: "vpe_core_test <output-prefix>" writes <prefix>_in.wav / <prefix>_out.wav
    {
        writeWav16 (juce::File (juce::String (argv[1]) + "_out.wav"), out, sr);
        writeWav16 (juce::File (juce::String (argv[1]) + "_in.wav"), sig, sr);
    }
    return 0;
}
