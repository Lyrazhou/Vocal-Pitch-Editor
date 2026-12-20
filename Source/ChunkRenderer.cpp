#include "ChunkRenderer.h"
#include <algorithm>
#include <cmath>

namespace vpe
{

ChunkRenderer::ChunkRenderer() {}
ChunkRenderer::~ChunkRenderer() { stop(); }

void ChunkRenderer::setSource (const AudioSourceData* s, const F0Track* t)
{
    stop();
    std::lock_guard<std::mutex> l (mtx);
    src = s; track = t;
    chunkPtrs.clear(); retired.clear();
    notes.reset(); target.reset();
    rendered.store (0);
    if (! src || ! track || src->numSamples <= 0)
        return;

    const double dur = src->duration();
    double chunkSec = 0.75;
    if (dur > 600.0) chunkSec = 0.6;
    if (dur > 1200.0) chunkSec = 0.4;
    chunkLenSamples = std::max (4096, (int) std::lround (chunkSec * src->sampleRate));
    rampSamples = std::max (64, (int) std::lround (0.015 * src->sampleRate));
    const int nChunks = (int) ((src->numSamples + chunkLenSamples - 1) / chunkLenSamples);
    chunkPtrs.resize ((size_t) nChunks);
    for (auto& p : chunkPtrs) p = std::make_unique<Chunk>();
    editVersion.fetch_add (1);
}

void ChunkRenderer::setNotes (std::shared_ptr<const NoteSet> ns,
                              std::shared_ptr<const std::vector<double>> targetF0,
                              double t0, double t1)
{
    {
        std::lock_guard<std::mutex> l (mtx);
        notes = std::move (ns);
        target = std::move (targetF0);
        editVersion.fetch_add (1);
        const uint64_t v = editVersion.load();
        if (track && chunkLenSamples > 0)
        {
            const double sr = track->sampleRate;
            int i0 = (int) std::floor (t0 * sr / chunkLenSamples) - 1;
            int i1 = (int) std::floor (t1 * sr / chunkLenSamples) + 1;
            i0 = std::max (0, i0); i1 = std::min ((int) chunkPtrs.size() - 1, i1);
            for (int i = i0; i <= i1; ++i) chunkPtrs[(size_t) i]->dirty.store (true);
        }
        (void) v;
    }
    cv.notify_all();
}

void ChunkRenderer::invalidateAll()
{
    {
        std::lock_guard<std::mutex> l (mtx);
        for (auto& p : chunkPtrs) p->dirty.store (true);
        editVersion.fetch_add (1);
    }
    cv.notify_all();
}

void ChunkRenderer::setPrioritySample (juce::int64 s) { prioritySample.store (s); }

int ChunkRenderer::renderedCount() const
{
    int c = 0;
    for (auto& p : chunkPtrs) if (p->renderedVersion.load() > 0) ++c;
    return c;
}

bool ChunkRenderer::fetchChunk (int idx, std::shared_ptr<const ChunkBuffers>& out)
{
    if (idx < 0 || idx >= (int) chunkPtrs.size()) return false;
    std::unique_lock<std::mutex> lk (mtx, std::try_to_lock);
    if (! lk.owns_lock()) return false;
    out = chunkPtrs[(size_t) idx]->active;
    return true;
}

bool ChunkRenderer::isChunkReady (int idx) const
{
    if (idx < 0 || idx >= (int) chunkPtrs.size()) return false;
    return chunkPtrs[(size_t) idx]->renderedVersion.load() > 0;
}

void ChunkRenderer::start()
{
    stop();
    if (chunkPtrs.empty() || ! src) return;
    quit.store (false);
    // one renderer thread per core minus the GUI / audio thread, 2..5 threads
    const int cores = std::max (1, (int) std::thread::hardware_concurrency());
    const int n = std::max (1, std::min (5, cores - 1));
    for (int i = 0; i < n; ++i) workers.emplace_back ([this] { workerLoop(); });
}

void ChunkRenderer::stop()
{
    quit.store (true);
    cv.notify_all();
    for (auto& t : workers) if (t.joinable()) t.join();
    workers.clear();
}

bool ChunkRenderer::renderOne (int idx)
{
    if (idx < 0 || idx >= (int) chunkPtrs.size()) return false;
    Chunk& c = *chunkPtrs[(size_t) idx];
    bool expected = false;
    if (! c.busy.compare_exchange_strong (expected, true)) return false;

    std::shared_ptr<const NoteSet> ns;
    std::shared_ptr<const std::vector<double>> tgt;
    const uint64_t ver = editVersion.load();
    {
        std::lock_guard<std::mutex> l (mtx);
        ns = notes; tgt = target;
    }
    if (! src || ! track || ! tgt) { c.busy.store (false); return false; }

    const int L = chunkLenSamples, R = rampSamples;
    const int len = L + R;
    const juce::int64 off = (juce::int64) idx * L;

    auto buf = std::make_shared<ChunkBuffers>();
    buf->channels = std::min (2, std::max (1, src->numChannels));
    buf->offset = off;
    buf->len = len;
    for (int ch = 0; ch < 2; ++ch) buf->data[ch].assign ((size_t) len, 0.0f);

    float* outs[2] = { buf->data[0].data(), buf->data[1].data() };
    renderChunk (*src, *track, *tgt, off, len, 2, outs, 40);

    if (editVersion.load() != ver)
    {
        c.busy.store (false);
        c.dirty.store (true);
        cv.notify_all();
        return true;                      // notes changed while rendering: retry later
    }

    {
        std::lock_guard<std::mutex> l (mtx);
        if (c.active) retired.push_back (c.active);
        c.active = std::const_pointer_cast<const ChunkBuffers> (std::shared_ptr<ChunkBuffers> (buf));
        while (retired.size() > 8) retired.erase (retired.begin());
        c.renderedVersion.store (ver);
    }
    c.dirty.store (false);
    c.busy.store (false);
    rendered.fetch_add (1);
    return true;
}

void ChunkRenderer::workerLoop()
{
    activeWorkers.fetch_add (1);
    struct Dec { std::atomic<int>& a; ~Dec() { a.fetch_sub (1); } } dec { activeWorkers };
    while (! quit.load())
    {
        int best = -1;
        juce::int64 bestDist = std::numeric_limits<juce::int64>::max();
        const int prioIdx = chunkLenSamples > 0 ? (int) (prioritySample.load() / chunkLenSamples) : 0;
        for (int i = 0; i < (int) chunkPtrs.size(); ++i)
        {
            auto& c = *chunkPtrs[(size_t) i];
            if (! c.dirty.load()) continue;
            if (c.busy.load()) continue;
            const juce::int64 d = std::abs ((juce::int64) i - (juce::int64) prioIdx);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        if (best < 0)
        {
            std::unique_lock<std::mutex> lk (cvMtx);
            cv.wait_for (lk, std::chrono::milliseconds (30), [this] { return quit.load(); });
            continue;
        }
        renderOne (best);
    }
}

} // namespace vpe
