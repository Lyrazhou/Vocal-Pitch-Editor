#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Project.h"
#include "ProjectFile.h"

namespace vpe
{

class MainComponent;

class PianoRoll : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    explicit PianoRoll (MainComponent& owner);
    ~PianoRoll() override;

    void fitView();
    void ensurePlayheadVisible();
    void setPlayhead (double seconds);
    void refreshFromProject();
    // project file: view position / zoom (re-applied after loading a .vpe)
    ProjectViewState getViewState() const;
    void setViewState (const ProjectViewState& v);
    void splitAtTime (double t);
    void refreshSnapshotPublic() { refreshSnapshot(); }
    double minStartOfSelected() const;
    double maxEndOfSelected() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;

    juce::Rectangle<int> canvasRect() const;
    float timeToX (double t) const;
    double xToTime (float x) const;
    float midiToYTop (double m) const;
    double yToMidi (float y) const;
    int visibleRows() const;

    void refreshSnapshot();
    void updateAuditionFromSnapshot();
    int auditionNoteId = -1;
    std::shared_ptr<NoteSet> snap;
    std::shared_ptr<const std::vector<double>> curve;
    uint64_t snapVersion = 0, curveVersion = 0;
    Note* findNoteAt (const std::shared_ptr<NoteSet>& ns, float x, float y) const;

    void notifyEdited (double t0, double t1);
    void updateScrollBar();
    void selectOnly (int id, bool additive, bool toggle);
    void drawNote (juce::Graphics&, const Note&, float x0, float x1);
    void drawCurve (juce::Graphics&);
    void seekFromMouse (float x);
    void pushUndoOnce();
    void shiftSelectedBy (int semitones);
    void zoomAt (float x, float factor);
    void doSplit (double time);
    void showContextMenu (Note* n, juce::Point<int> pos);
    void updateCursorFor (float x, float y);

    MainComponent& owner;
    double viewT0 = 0.0;
    double pxPerSec = 180.0;
    int topMidi = 84;
    int pxPerSemitone = 18;
    int keysW = 58;
    int rulerH = 26;

    enum class Drag { None, Pitch, ResizeL, ResizeR, Marquee, Scrub, ScrollKeys };
    Drag drag = Drag::None;
    juce::Point<int> dragStartPos;
    struct NoteStart { int id; double start, end, orig, target; };
    std::vector<NoteStart> dragStarts;
    double dragStartTime = 0.0, dragStartMidi = 0.0;
    int dragStartTopMidi = 84;
    bool undoPushed = false;
    bool didMove = false;
    bool marqueeAdditive = false;
    double marqueeT0 = 0, marqueeT1 = 0;
    int marqueeM0 = 60, marqueeM1 = 72;
    bool marqueeVisible = false;

    double playhead = 0.0;
    int hoverNoteId = -1;
    juce::ScrollBar hBar { false };
    juce::TooltipWindow tooltip { this, 600 };
};

} // namespace vpe
