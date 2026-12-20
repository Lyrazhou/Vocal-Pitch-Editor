#pragma once
#include "WorldEngine.h"
#include <mutex>
#include <memory>
#include <functional>

namespace vpe
{

struct Note
{
    int id = 0;
    double start = 0.0;        // seconds
    double end = 0.0;          // seconds
    double origMidi = 60.0;    // median pitch of the detected frames
    double targetMidi = 60.0;  // pitch after user edits
    float vibrato = 1.0f;      // 0..2  (1 = keep original pitch movement)
    float drift = 0.0f;        // 0..1  (1 = remove slow pitch wander, keep vibrato)
    bool selected = false;

    double length() const noexcept { return end - start; }
    double shiftSemis() const noexcept { return targetMidi - origMidi; }
};

struct NoteSet
{
    std::vector<Note> notes;
    uint64_t version = 0;
};

struct ScaleSettings
{
    enum Type { Major = 0, Minor, PentaMajor, PentaMinor, Chromatic, NumTypes };
    bool enabled = false;
    int root = 0;              // 0 == C
    int type = Major;
};

struct DetectSettings
{
    float sensitivity = 0.5f;  // 0..1
    float minNoteMs = 70.0f;
};

class Project
{
public:
    Project();
    ~Project();

    // ---- content
    AudioSourceData audio;
    F0Track track;
    juce::String filePath;
    juce::String title;

    double transitionMs = 30.0;      // global portamento time
    bool snapEnabled = true;         // round target pitch to semitone (or scale) while dragging
    ScaleSettings scale;
    DetectSettings detect;

    // ---- note access (thread safe copies)
    std::shared_ptr<const NoteSet> snapshot() const;
    std::shared_ptr<NoteSet> snapshotMutable() const;
    void modify (const std::function<void (std::vector<Note>&)>& fn);   // bumps version
    void setAllNotes (std::vector<Note> newNotes);                     // bumps version

    void clearNotes();
    // replace everything (loading a .vpe): notes, next id; undo/redo history is cleared
    void restoreNotes (std::vector<Note> newNotes, int nextNoteId);
    int  peekNextNoteId() const;

    // ---- detection (uses track)
    void detectNotes();

    // ---- editing helpers (call between pushUndo / no automatic undo)
    void pushUndo();
    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    void selectAll (bool on);
    void deleteSelected();
    void mergeSelected();                       // merge adjacent / overlapping selected notes
    int  splitNote (int id, double time);       // returns new note id or -1
    void copySelected();
    void pasteAt (double time);
    void resetSelectedPitch();
    bool hasCopy() const { return ! copyBuffer.empty(); }

    // ---- rendering helpers
    std::vector<double> computeTargetF0 (const NoteSet& ns) const;
    static bool scaleContains (const ScaleSettings& s, int pc);
    int nearestScalePitch (double midi) const;  // uses scale settings; returns semitone number

    // ---- misc
    double duration() const { return audio.duration(); }
    int countSelected() const;
    static juce::String noteLabel (double midi);

private:
    mutable std::mutex mtx;
    std::vector<Note> notes;
    int nextId = 1;
    uint64_t version = 1;
    std::vector<std::vector<Note>> undoStack, redoStack;
    std::vector<Note> copyBuffer;

    int nextNoteId();
};

} // namespace vpe
