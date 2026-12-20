#include "Project.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace vpe
{

static juce::String midiName (int m)
{
    static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    return juce::String (names[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1);
}

static inline double midiToHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
static inline double hzToMidi (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }

static inline int clampI (int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static double medianOf (std::vector<double> v)
{
    if (v.empty()) return 0.0;
    std::nth_element (v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

static double movingAverageCentered (const std::vector<double>& src, const std::vector<double>& prefix, int i, int halfW)
{
    const int n = (int) src.size();
    const int a = clampI (i - halfW, 0, n - 1);
    const int b = clampI (i + halfW, 0, n - 1);
    const int cnt = b - a + 1;
    const double sum = prefix[(size_t) b + 1] - prefix[(size_t) a];
    return cnt > 0 ? sum / cnt : 0.0;
}

Project::Project() {}
Project::~Project() {}

int Project::nextNoteId() { return nextId++; }

std::shared_ptr<const NoteSet> Project::snapshot() const
{
    std::lock_guard<std::mutex> l (mtx);
    auto ns = std::make_shared<NoteSet>();
    ns->notes = notes;
    ns->version = version;
    return ns;
}

std::shared_ptr<NoteSet> Project::snapshotMutable() const
{
    std::lock_guard<std::mutex> l (mtx);
    auto ns = std::make_shared<NoteSet>();
    ns->notes = notes;
    ns->version = version;
    return ns;
}

void Project::modify (const std::function<void (std::vector<Note>&)>& fn)
{
    std::lock_guard<std::mutex> l (mtx);
    fn (notes);
    version++;
}

void Project::setAllNotes (std::vector<Note> newNotes)
{
    std::lock_guard<std::mutex> l (mtx);
    notes = std::move (newNotes);
    version++;
}

void Project::clearNotes()
{
    std::lock_guard<std::mutex> l (mtx);
    notes.clear();
    version++;
}

void Project::restoreNotes (std::vector<Note> newNotes, int nextNoteId)
{
    std::lock_guard<std::mutex> l (mtx);
    notes = std::move (newNotes);
    undoStack.clear();
    redoStack.clear();
    int mx = 0;
    for (auto& n : notes) mx = std::max (mx, n.id);
    nextId = std::max (nextNoteId, mx + 1);
    version++;
}

int Project::peekNextNoteId() const
{
    std::lock_guard<std::mutex> l (mtx);
    return nextId;
}

void Project::pushUndo()
{
    std::lock_guard<std::mutex> l (mtx);
    undoStack.push_back (notes);
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

bool Project::undo()
{
    std::lock_guard<std::mutex> l (mtx);
    if (undoStack.empty()) return false;
    redoStack.push_back (notes);
    notes = undoStack.back();
    undoStack.pop_back();
    version++;
    return true;
}

bool Project::redo()
{
    std::lock_guard<std::mutex> l (mtx);
    if (redoStack.empty()) return false;
    undoStack.push_back (notes);
    notes = redoStack.back();
    redoStack.pop_back();
    version++;
    return true;
}

int Project::countSelected() const
{
    std::lock_guard<std::mutex> l (mtx);
    int c = 0;
    for (auto& n : notes) if (n.selected) ++c;
    return c;
}

// ---------------------------------------------------------------------------
void Project::detectNotes()
{
    const int n = track.frameCount();
    const double dt = track.framePeriod;
    const double sr = track.sampleRate;

    std::vector<double> midi ((size_t) std::max (0, n), 0.0);
    std::vector<char> voiced ((size_t) std::max (0, n), 0);

    float peak = 0.0f;
    for (float r : track.rms) peak = std::max (peak, r);
    const float thr = std::max (0.0010f, peak * (0.045f - 0.035f * std::clamp (detect.sensitivity, 0.0f, 1.0f)));

    for (int i = 0; i < n; ++i)
    {
        const double f = track.f0[(size_t) i];
        if (f > 50.0 && f < 1200.0 && track.rms[(size_t) i] > thr)
        {
            midi[(size_t) i] = hzToMidi (f);
            voiced[(size_t) i] = 1;
        }
    }
    // median filter (window 3) to remove octave / tracking glitches
    std::vector<double> filt (midi);
    for (int i = 0; i < n; ++i)
    {
        if (! voiced[(size_t) i]) continue;
        std::vector<double> w;
        for (int k = std::max (0, i - 1); k <= std::min (n - 1, i + 1); ++k)
            if (voiced[(size_t) k]) w.push_back (midi[(size_t) k]);
        if (! w.empty()) filt[(size_t) i] = medianOf (w);
    }

    // quantised pitch per voiced frame, -1000 = unvoiced
    std::vector<int> q ((size_t) std::max (0, n), -1000);
    for (int i = 0; i < n; ++i)
        if (voiced[(size_t) i]) q[(size_t) i] = (int) std::lround (filt[(size_t) i]);

    const int minFrames = std::max (4, (int) std::lround (detect.minNoteMs / 1000.0 / dt));

    struct Run { int a, b, q; };
    auto buildRuns = [&]() {
        std::vector<Run> runs;
        int i = 0;
        while (i < n)
        {
            int j = i;
            const int qq = q[(size_t) i];
            while (j + 1 < n && q[(size_t) j + 1] == qq) ++j;
            runs.push_back ({ i, j, qq });
            i = j + 1;
        }
        return runs;
    };

    // absorb short voiced runs into the neighbouring stable run
    for (int iter = 0; iter < 4; ++iter)
    {
        auto runs = buildRuns();
        bool changed = false;
        for (size_t r = 0; r < runs.size(); ++r)
        {
            const Run& run = runs[r];
            const int len = run.b - run.a + 1;
            if (run.q < -100 || len >= minFrames) continue;
            int best = -1; int bestScore = 1 << 30;
            for (int d = -1; d <= 1; d += 2)
            {
                int rr = (int) r + d;
                int steps = 0;
                while (rr >= 0 && rr < (int) runs.size() && steps < 6)
                {
                    const Run& o = runs[(size_t) rr];
                    if (o.q >= -100 && (o.b - o.a + 1) >= minFrames)
                    {
                        const int score = std::abs (o.q - run.q) * 1000 + steps * 100;
                        if (score < bestScore) { bestScore = score; best = rr; }
                        break;
                    }
                    rr += d; ++steps;
                }
            }
            if (best >= 0)
            {
                const int nq = runs[(size_t) best].q;
                for (int k = run.a; k <= run.b; ++k) q[(size_t) k] = nq;
                changed = true;
            }
        }
        if (! changed) break;
    }

    // merge adjacent equal runs and create notes
    auto runs = buildRuns();
    std::vector<Note> newNotes;
    for (auto& run : runs)
    {
        if (run.q < -100) continue;
        const int len = run.b - run.a + 1;
        if (len < minFrames) continue;
        std::vector<double> vals;
        for (int k = run.a; k <= run.b; ++k)
            if (voiced[(size_t) k]) vals.push_back (midi[(size_t) k]);
        if (vals.size() < 3) continue;
        const double med = medianOf (vals);
        double start = (double) run.a * dt - dt * 0.5;
        double end = (double) (run.b + 1) * dt + dt * 0.5;
        start = std::max (0.0, start);
        end = std::min (audio.duration(), end);
        if (end - start < 0.04) continue;
        Note nt;
        nt.id = nextId++;
        nt.start = start;
        nt.end = end;
        nt.origMidi = med;
        nt.targetMidi = med;
        newNotes.push_back (nt);
    }
    (void) sr;
    std::lock_guard<std::mutex> l (mtx);
    notes = std::move (newNotes);
    version++;
}

// ---------------------------------------------------------------------------
void Project::selectAll (bool on)
{
    modify ([on] (std::vector<Note>& v) { for (auto& n : v) n.selected = on; });
}

void Project::deleteSelected()
{
    modify ([] (std::vector<Note>& v) { v.erase (std::remove_if (v.begin(), v.end(), [] (const Note& n) { return n.selected; }), v.end()); });
}

static double medianMidiInRange (const F0Track& t, double a, double b)
{
    std::vector<double> v;
    const int n = t.frameCount();
    const int i0 = clampI ((int) std::floor (a / t.framePeriod), 0, n - 1);
    const int i1 = clampI ((int) std::ceil (b / t.framePeriod), 0, n - 1);
    for (int i = i0; i <= i1 && i < n; ++i)
        if (t.f0[(size_t) i] > 0.0) v.push_back (hzToMidi (t.f0[(size_t) i]));
    return v.empty() ? 60.0 : medianOf (v);
}

void Project::mergeSelected()
{
    std::lock_guard<std::mutex> l (mtx);
    std::vector<int> idx;
    for (int i = 0; i < (int) notes.size(); ++i) if (notes[(size_t) i].selected) idx.push_back (i);
    if (idx.size() < 2) return;
    std::sort (idx.begin(), idx.end(), [this] (int a, int b) { return notes[(size_t) a].start < notes[(size_t) b].start; });

    // greedy merge of consecutive notes that touch (gap < 0.25 s)
    std::vector<Note> merged;
    Note cur = notes[(size_t) idx[0]];
    double wOrig = cur.length() * cur.origMidi, wVib = cur.length() * cur.vibrato, wDrift = cur.length() * cur.drift, total = cur.length();
    for (size_t k = 1; k < idx.size(); ++k)
    {
        const Note& o = notes[(size_t) idx[k]];
        if (o.start - cur.end < 0.25)
        {
            cur.end = std::max (cur.end, o.end);
            total += o.length();
            wOrig += o.length() * o.origMidi; wVib += o.length() * o.vibrato; wDrift += o.length() * o.drift;
        }
        else
        {
            cur.origMidi = wOrig / std::max (1e-6, total);
            cur.vibrato = (float) (wVib / std::max (1e-6, total));
            cur.drift = (float) (wDrift / std::max (1e-6, total));
            merged.push_back (cur);
            cur = o; total = o.length(); wOrig = total * o.origMidi; wVib = total * o.vibrato; wDrift = total * o.drift;
        }
    }
    cur.origMidi = wOrig / std::max (1e-6, total);
    cur.vibrato = (float) (wVib / std::max (1e-6, total));
    cur.drift = (float) (wDrift / std::max (1e-6, total));
    merged.push_back (cur);
    if (merged.size() >= idx.size()) return;   // nothing was actually merged

    // erase all selected, insert merged (keep relative target offsets)
    for (auto it = idx.rbegin(); it != idx.rend(); ++it) notes.erase (notes.begin() + *it);
    for (auto& m : merged)
    {
        m.id = nextId++;
        m.selected = true;
        m.targetMidi = m.origMidi;
        notes.push_back (m);
    }
    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    version++;
}

int Project::splitNote (int id, double time)
{
    std::lock_guard<std::mutex> l (mtx);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        Note& n = notes[i];
        if (n.id != id) continue;
        if (time <= n.start + 0.03 || time >= n.end - 0.03) return -1;
        Note b = n;
        n.end = time;
        n.origMidi = medianMidiInRange (track, n.start, n.end);
        n.targetMidi = n.origMidi;
        b.start = time;
        b.id = nextId++;
        b.origMidi = medianMidiInRange (track, b.start, b.end);
        b.targetMidi = b.origMidi;
        notes.insert (notes.begin() + (long) i + 1, b);
        version++;
        return b.id;
    }
    return -1;
}

void Project::copySelected()
{
    std::lock_guard<std::mutex> l (mtx);
    copyBuffer.clear();
    for (auto& n : notes) if (n.selected) copyBuffer.push_back (n);
}

void Project::pasteAt (double time)
{
    if (copyBuffer.empty()) return;
    double t0 = 1e30;
    for (auto& n : copyBuffer) t0 = std::min (t0, n.start);
    modify ([this, time, t0] (std::vector<Note>& v) {
        for (auto& n : v) n.selected = false;
        for (auto n : copyBuffer)
        {
            n.id = nextId++;
            n.start += time - t0;
            n.end += time - t0;
            n.selected = true;
            v.push_back (n);
        }
    });
}

void Project::resetSelectedPitch()
{
    modify ([] (std::vector<Note>& v) { for (auto& n : v) if (n.selected) n.targetMidi = n.origMidi; });
}

// ---------------------------------------------------------------------------
bool Project::scaleContains (const ScaleSettings& s, int pc)
{
    static const int major[]    = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minor[]    = { 0, 2, 3, 5, 7, 8, 10 };
    static const int pentaMaj[] = { 0, 2, 4, 7, 9 };
    static const int pentaMin[] = { 0, 3, 5, 7, 10 };
    pc = ((pc - s.root) % 12 + 12) % 12;
    const int* tab = nullptr; int len = 0;
    switch (s.type)
    {
        case ScaleSettings::Major:      tab = major; len = 7; break;
        case ScaleSettings::Minor:      tab = minor; len = 7; break;
        case ScaleSettings::PentaMajor: tab = pentaMaj; len = 5; break;
        case ScaleSettings::PentaMinor: tab = pentaMin; len = 5; break;
        default: return true;
    }
    for (int i = 0; i < len; ++i) if (tab[i] == pc) return true;
    return false;
}

int Project::nearestScalePitch (double midi) const
{
    const int base = (int) std::lround (midi);
    if (! scale.enabled || scale.type == ScaleSettings::Chromatic) return base;
    int best = base; double bestD = 1e9;
    for (int k = base - 3; k <= base + 3; ++k)
    {
        if (scaleContains (scale, k))
        {
            const double d = std::abs ((double) k - midi);
            if (d < bestD) { bestD = d; best = k; }
        }
    }
    return best;
}

juce::String Project::noteLabel (double midi)
{
    const int m0 = (int) std::lround (midi);
    int cents = (int) std::lround ((midi - (double) m0) * 100.0);
    juce::String s = midiName (m0);
    if (cents != 0) s << (cents > 0 ? " +" : " ") << cents << "c";
    return s;
}

std::vector<double> Project::computeTargetF0 (const NoteSet& ns) const
{
    const int n = track.frameCount();
    std::vector<double> out = track.f0;
    if (n <= 0 || ns.notes.empty()) return out;

    std::vector<const Note*> sorted;
    for (auto& nt : ns.notes) sorted.push_back (&nt);
    std::sort (sorted.begin(), sorted.end(), [] (const Note* a, const Note* b) { return a->start < b->start; });

    const double dt = track.framePeriod;
    std::vector<char> inNote ((size_t) n, 0);
    std::vector<double> tmidi ((size_t) n, 0.0);
    std::vector<double> origMidi ((size_t) n, 60.0);
    for (int i = 0; i < n; ++i)
        if (track.f0[(size_t) i] > 0.0) origMidi[(size_t) i] = hzToMidi (track.f0[(size_t) i]);

    for (const Note* note : sorted)
    {
        int i0 = clampI ((int) std::floor (note->start / dt + 0.5), 0, n - 1);
        int i1 = clampI ((int) std::floor (note->end / dt + 0.5), 0, n - 1);
        if (i1 < i0) continue;
        const int cnt = i1 - i0 + 1;
        const double medHz = midiToHz (note->origMidi);
        std::vector<double> dev ((size_t) cnt, 0.0);
        for (int k = 0; k < cnt; ++k)
        {
            const int idx = i0 + k;
            if (track.f0[(size_t) idx] > 0.0)
                dev[(size_t) k] = 1200.0 * std::log2 (track.f0[(size_t) idx] / medHz);
        }
        int wSlow = std::max (1, (int) std::lround (std::min (0.30, std::max (0.03, note->length())) / dt));
        std::vector<double> prefix ((size_t) cnt + 1, 0.0);
        for (int k = 0; k < cnt; ++k) prefix[(size_t) k + 1] = prefix[(size_t) k] + dev[(size_t) k];
        for (int k = 0; k < cnt; ++k)
        {
            const int idx = i0 + k;
            if (inNote[(size_t) idx]) continue;
            inNote[(size_t) idx] = 1;
            const int a = std::max (0, k - wSlow), b = std::min (cnt - 1, k + wSlow);
            const double slow = (prefix[(size_t) b + 1] - prefix[(size_t) a]) / (double) (b - a + 1);
            const double fast = dev[(size_t) k] - slow;
            const double devOut = fast * (double) note->vibrato + slow * (1.0 - (double) note->drift);
            tmidi[(size_t) idx] = note->targetMidi + devOut / 100.0;
        }
    }

    const int wTrans = std::max (1, (int) std::lround (transitionMs / 1000.0 / dt));
    std::vector<double> s ((size_t) n, 0.0);
    double last = 60.0;
    for (int i = 0; i < n; ++i)
    {
        if (inNote[(size_t) i]) s[(size_t) i] = tmidi[(size_t) i];
        else if (track.f0[(size_t) i] > 0.0) s[(size_t) i] = origMidi[(size_t) i];
        else s[(size_t) i] = last;
        last = s[(size_t) i];
    }
    std::vector<double> prefix ((size_t) n + 1, 0.0);
    for (int i = 0; i < n; ++i) prefix[(size_t) i + 1] = prefix[(size_t) i] + s[(size_t) i];

    for (int i = 0; i < n; ++i)
    {
        if (! inNote[(size_t) i] || track.f0[(size_t) i] <= 0.0) continue;
        const double m = movingAverageCentered (s, prefix, i, wTrans / 2 + 1);
        out[(size_t) i] = std::clamp (midiToHz (m), 20.0, 2000.0);
    }
    return out;
}

} // namespace vpe
