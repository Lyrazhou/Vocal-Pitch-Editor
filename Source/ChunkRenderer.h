#pragma once
#include "Project.h"
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <memory>

namespace vpe
{

struct ChunkBuffers
{
    std::vector<float> data[2];
    int channels = 2;
    juce::int64 offset = 0;      // sample offset of data[0]
    int len = 0;
};

// Background chunked WORLD renderer. The audio thread reads finished chunks;
// a worker thread re-renders only the chunks overlapping edited regions.
class ChunkRenderer
{
public:
    ChunkRenderer();
    ~ChunkRenderer();

    // Must be called with playback stopped.
    void setSource (const AudioSourceData* src, const F0Track* track);
    void setNotes (std::shared_ptr<const NoteSet> ns,
                   std::shared_ptr<const std::vector<double>> targetF0,
                   double t0, double t1);            // dirty chunks overlapping [t0,t1]
    void invalidateAll();

    void start();
    void stop();
    void setPrioritySample (juce::int64 s);

    int  chunkLen() const { return chunkLenSamples; }
    int  rampLen() const { return rampSamples; }
    int  numChunks() const { return (int) chunkPtrs.size(); }

    bool fetchChunk (int idx, std::shared_ptr<const ChunkBuffers>& out);   // try-lock, audio thread safe
    bool isChunkReady (int idx) const;                                     // lock-free
    int  busyWorkers() const { return activeWorkers.load(); }
    int  renderedCount() const;

private:
    struct Chunk
    {
        std::shared_ptr<const ChunkBuffers> active;   // guarded by mtx
        std::atomic<bool> dirty { true };
        std::atomic<bool> busy { false };
        std::atomic<uint64_t> renderedVersion { 0 };
    };

    void workerLoop();
    bool renderOne (int idx);

    const AudioSourceData* src = nullptr;
    const F0Track* track = nullptr;
    int chunkLenSamples = 44100;
    int rampSamples = 660;

    std::vector<std::unique_ptr<Chunk>> chunkPtrs;
    std::vector<std::shared_ptr<const ChunkBuffers>> retired;  // keep old buffers alive briefly
    mutable std::mutex mtx;
    std::shared_ptr<const NoteSet> notes;
    std::shared_ptr<const std::vector<double>> target;

    std::atomic<juce::int64> prioritySample { 0 };
    std::atomic<bool> quit { false };
    std::atomic<uint64_t> editVersion { 1 };
    std::vector<std::thread> workers;
    std::condition_variable cv;
    std::mutex cvMtx;
    std::atomic<int> rendered { 0 };
    std::atomic<int> activeWorkers { 0 };
};

} // namespace vpe
