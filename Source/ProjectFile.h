#pragma once
#include "Project.h"

namespace vpe
{

// ---------------------------------------------------------------------------
// 弦修音工程文件 (.vpe)  -  format version 1
//
//  file layout (little endian):
//    "XXYP"        magic (4 bytes)
//    1             format version (1 byte)
//    zlib stream   payload (deflate; JUCE GZIPCompressorOutputStream)
//
//  payload:
//    "JSON" u32 jsonLen  <json, UTF-8>
//         json: format / formatVersion / appVersion / created / saved / sourcePath /
//               title / harvest / nextNoteId / settings {...} / view {...} / notes [...]
//    "AUDO" u32 channels u64 numSamples f64 sampleRate  float32 interleaved samples
//    "F0TR" u32 frames f64 framePeriod f64 sampleRate i32 hop i32 fft
//           f64 f0[frames]  f32 rms[frames]
//    "ENDE" u32 crc32 of every byte before this field
//
//  The source audio and the analysed pitch track are embedded so the file can be
//  reopened (and shared) without the original recording.  The undo history is not
//  stored.
// ---------------------------------------------------------------------------
static constexpr int    VPE_FILE_VERSION = 1;
static constexpr const char* VPE_FILE_EXTENSION = ".vpe";

struct ProjectViewState
{
    double viewT0 = 0.0;         // seconds, left edge
    double pxPerSec = 180.0;
    int    topMidi = 84;
    int    pxPerSemitone = 18;
    double playhead = 0.0;
    bool   loopOn = false;
    double loopA = 0.0;
    double loopB = -1.0;
};

struct ProjectFileMeta
{
    juce::String sourcePath, title, appVersion;
    juce::Time created, saved;
    bool harvest = false;
};

bool isProjectFile (const juce::File& f);
bool hasProjectMagic (const juce::File& f);

// returns true on success; err describes the problem otherwise
bool saveProjectFile (const juce::File& f, const Project& p, const ProjectViewState& view,
                      const ProjectFileMeta& meta, juce::String& err);
bool loadProjectFile (const juce::File& f, Project& p, ProjectViewState& view,
                      ProjectFileMeta& meta, juce::String& err);

// default folder for auto-save copies (used when no .vpe path is known yet)
juce::File autosaveFolder();
// "song.vpe" -> "song.autosave.vpe"
juce::File autosaveFileFor (const juce::File& projectFile);

} // namespace vpe
