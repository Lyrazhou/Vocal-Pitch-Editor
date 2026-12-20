// Offline test of the .vpe project format (save / load / validation).
// usage: vpe_project_test
#include "../Source/Project.h"
#include "../Source/ProjectFile.h"
#include <juce_core/juce_core.h>
#include <cmath>
#include <cstdio>

using namespace vpe;

static AudioSourceData makeVocal()
{
    AudioSourceData a;
    a.sampleRate = 44100.0;
    a.numChannels = 2;
    const double notes[] = { 261.63, 329.63, 392.0, 440.0 };
    a.numSamples = (juce::int64) (a.sampleRate * 1.5 * 4);
    for (int c = 0; c < 2; ++c) a.ch.emplace_back ((size_t) a.numSamples, 0.0f);
    for (int k = 0; k < 4; ++k)
    {
        const auto s0 = (juce::int64) (a.sampleRate * (k * 1.5 + 0.1)), s1 = (juce::int64) (a.sampleRate * (k * 1.5 + 1.4));
        for (juce::int64 i = s0; i < s1; ++i)
        {
            const double t = (double) (i - s0) / a.sampleRate;
            const float env = (float) std::min (1.0, std::min (t / 0.03, (1.4 - (double) (i - s0) / a.sampleRate) / 0.05));
            float v = (float) (0.4 * std::sin (2.0 * M_PI * notes[k] * t) + 0.1 * std::sin (4.0 * M_PI * notes[k] * t)) * env;
            for (int c = 0; c < 2; ++c) a.ch[(size_t) c][(size_t) i] = v * (c == 0 ? 1.0f : 0.7f);
        }
    }
    return a;
}

int main()
{
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { printf ("%-46s %s\n", what, ok ? "OK" : "FAIL"); if (! ok) ++fails; };

    Project pr;
    pr.audio = makeVocal();
    pr.title = juce::String::fromUTF8 ("测试歌曲 vocal");
    pr.filePath = "/tmp/vocal.wav";
    std::atomic<float> prog { 0 }; std::atomic<bool> cancel { false };
    analyzeF0 (pr.audio, pr.track, false, prog, cancel);
    pr.detectNotes();
    pr.selectAll (true);
    pr.modify ([] (std::vector<Note>& v) { for (auto& n : v) { n.targetMidi = n.origMidi + 2.0; n.vibrato = 0.5f; } });
    const int nNotes = (int) pr.snapshot()->notes.size();
    printf ("notes: %d\n", nNotes);
    check (nNotes == 4, "4 notes detected");

    ProjectViewState view;
    view.viewT0 = 1.25; view.pxPerSec = 321.0; view.topMidi = 80; view.pxPerSemitone = 21;
    view.playhead = 3.3; view.loopOn = true; view.loopA = 1.0; view.loopB = 5.0;
    ProjectFileMeta meta; meta.title = pr.title; meta.sourcePath = pr.filePath; meta.created = juce::Time::getCurrentTime();

    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vpe_project_test.vpe");
    f.deleteFile();
    juce::String err;
    const bool okSave = saveProjectFile (f, pr, view, meta, err);
    check (okSave, ("save .vpe (" + err + ")").toRawUTF8());
    if (! okSave) return 1;
    printf ("file size: %lld bytes (%.1f%% of float PCM)\n", (long long) f.getSize(),
            100.0 * (double) f.getSize() / (double) (pr.audio.numSamples * pr.audio.numChannels * 4));
    check (hasProjectMagic (f) && isProjectFile (f), "magic / extension");

    Project p2; ProjectViewState v2; ProjectFileMeta m2;
    const bool okLoad = loadProjectFile (f, p2, v2, m2, err);
    check (okLoad, ("load .vpe (" + err + ")").toRawUTF8());
    if (! okLoad) return 1;
    auto a = pr.snapshot(); auto b = p2.snapshot();
    check (b->notes.size() == a->notes.size(), "note count");
    bool same = true; size_t bad_i = 0;
    for (size_t i = 0; i < a->notes.size() && same; ++i) { bad_i = i;
        same = a->notes[i].id == b->notes[i].id && a->notes[i].targetMidi == b->notes[i].targetMidi && a->notes[i].start == b->notes[i].start
               && a->notes[i].end == b->notes[i].end && a->notes[i].vibrato == b->notes[i].vibrato && a->notes[i].selected == b->notes[i].selected; }
    if (! same)
    {
        const auto& x = a->notes[bad_i]; const auto& y = b->notes[bad_i];
        printf ("  diff: id %d/%d tgt %.9f/%.9f st %.9f/%.9f end %.9f/%.9f vib %.9f/%.9f sel %d/%d\n", x.id, y.id, x.targetMidi, y.targetMidi, x.start, y.start, x.end, y.end,
                (double) x.vibrato, (double) y.vibrato, (int) x.selected, (int) y.selected);
    }
    check (same, "notes (id/pitch/times/vibrato/selection)");
    check (p2.peekNextNoteId() >= a->notes.size(), "next note id restored");
    check (p2.audio.numSamples == pr.audio.numSamples && p2.audio.numChannels == 2 && p2.audio.sampleRate == pr.audio.sampleRate, "audio header");
    check (std::memcmp (p2.audio.ch[0].data(), pr.audio.ch[0].data(), sizeof (float) * (size_t) pr.audio.numSamples) == 0
           && std::memcmp (p2.audio.ch[1].data(), pr.audio.ch[1].data(), sizeof (float) * (size_t) pr.audio.numSamples) == 0, "audio samples bit-exact");
    bool f0same = p2.track.frameCount() == pr.track.frameCount();
    for (int i = 0; f0same && i < pr.track.frameCount(); ++i) f0same = p2.track.f0[(size_t) i] == pr.track.f0[(size_t) i];
    check (f0same && p2.track.hopSamples == pr.track.hopSamples && p2.track.fftSize == pr.track.fftSize, "pitch track");
    check (m2.title == meta.title && m2.sourcePath == meta.sourcePath, "metadata (title/source)");
    check (v2.viewT0 == 1.25 && v2.pxPerSec == 321.0 && v2.topMidi == 80 && v2.pxPerSemitone == 21 && v2.loopOn && v2.loopB == 5.0, "view state");

    // undo history must not survive (and must start empty: nothing to undo)
    check (! p2.canUndo() && ! p2.canRedo(), "no undo history in project file");

    // rejects: wrong magic, truncation, corruption
    {
        auto bad = f.getSiblingFile ("vpe_bad_magic.vpe");
        bad.replaceWithText ("RIFF....WAVE");
        Project p3; ProjectViewState v3; ProjectFileMeta m3; juce::String e3;
        check (! loadProjectFile (bad, p3, v3, m3, e3), "rejects non-vpe file");
        bad.deleteFile();
    }
    {
        auto cut = f.getSiblingFile ("vpe_cut.vpe");
        cut.deleteFile();
        juce::FileInputStream in (f);
        juce::FileOutputStream out (cut);
        out.writeFromInputStream (in, f.getSize() / 2);
        out.flush();
        Project p3; ProjectViewState v3; ProjectFileMeta m3; juce::String e3;
        check (! loadProjectFile (cut, p3, v3, m3, e3), ("rejects truncated file (" + e3 + ")").toRawUTF8());
        cut.deleteFile();
    }
    {
        auto bad = f.getSiblingFile ("vpe_corrupt.vpe");
        f.copyFileTo (bad);
        {
            juce::FileOutputStream os (bad);
            os.setPosition (f.getSize() - 30);
            const unsigned char junk = 0xA7;
            os.write (&junk, 1);
        }
        Project p3; ProjectViewState v3; ProjectFileMeta m3; juce::String e3;
        check (! loadProjectFile (bad, p3, v3, m3, e3), "rejects corrupted file (crc)");
        bad.deleteFile();
    }

    // unsaved-project autosave naming
    const auto autoName = autosaveFileFor (juce::File ("/tmp/Song.vpe")).getFileName();
    check (autoName == "Song.autosave.vpe", "autosave file name");

    f.deleteFile();
    printf (fails == 0 ? "PROJECT TEST PASSED\n" : "PROJECT TEST FAILED\n");
    return fails == 0 ? 0 : 3;
}
