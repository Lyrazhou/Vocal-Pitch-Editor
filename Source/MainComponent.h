#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Project.h"
#include "ChunkRenderer.h"
#include "ChunkPlayer.h"
#include "AppLookAndFeel.h"
#include "Version.h"
#include <atomic>
#include <thread>

namespace vpe
{

class PianoRoll;

class BusyOverlay : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
};

// Busy overlay progress indicator: determinate fill, or an indeterminate sweeping highlight
class BusyBarComponent : public juce::Component
{
public:
    void setProgress (double v, bool indeterminate);
    void paint (juce::Graphics&) override;
private:
    double value = 0.0;
    bool indet = false;
};

class MainComponent : public juce::AudioAppComponent,
                      private juce::Timer
{
public:
    explicit MainComponent (const juce::String& initialFile = {});
    ~MainComponent() override;

    // ---- used by PianoRoll
    Project& project() { return proj; }
    ChunkRenderer& renderer() { return rend; }
    ChunkPlayer& player() { return play; }
    double playheadSeconds() const;
    bool isPlaying() const;
    void seekTo (double seconds);
    void togglePlay();
    bool audioDeviceRunning() const;

    // ---- audition (note preview while clicking / dragging a note)
    void auditionBegin (const Note& n, bool loopMode);
    void auditionUpdate (const Note& n);
    void auditionRelease (bool didMove);   // called on mouse-up
    void stopAudition();
    bool isAuditioning() const { return auditionActive; }

    void showAbout();
    void showAudioSettings();
    void startTestTone();
    static void setSuppressAudioAlert (bool v) { suppressAudioAlert = v; }
    static bool suppressAudioAlert;
    void notifyEdited (double t0, double t1);
    void notifySelectionChanged();
    void undoEdit();
    void redoEdit();
    void doSplitAtPlayhead();
    void doMerge();
    void doDeleteSelected();
    void doResetPitch();
    void doSelectAll();
    void doOpen();
    void doExport();
    void doDetect();
    void doFit();
    void doSnapSelectedToScale();
    void showHelp();
    juce::String renderStatusText() const;

    // ---- automated self test hooks (used by --selftest)
    bool selftestAnalysisReady() const { return !analysisBusy && proj.audio.numSamples > 0; }
    bool selftestExportFinished() const { return exportDone.load(); }
    bool selftestExportSucceeded() const { return exportOk.load(); }
    void selftestEditAndExport (const juce::File& out);
    juce::String selftestLog;

    // ---- AudioAppComponent
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& bufferToFill) override;
    void releaseResources() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;

    void buildControls();
    void loadFile (const juce::File& file);
    void startAnalysis (bool harvest);
    void finalizeAnalysis();
    void refreshTargetAndRenderer (double t0, double t1);
    void refreshInspector();
    void refreshToolbarState();
    void startExport (const juce::File& file);
    void pollExport();
    void setBusy (const juce::String& text, bool indeterminate);
    void initAudioDevice();
    void writeAudioLog();
    void tickFallbackPlayback();
    juce::String audioDeviceDescription() const;
    void hideBusy();
    void updateLoopFromSelection();
    int countSelectedSafe();
    void pushAllReset();
    void setDefaultFonts();

    Project proj;
    ChunkRenderer rend;
    ChunkPlayer play;
    AppLookAndFeel lnf;
    std::unique_ptr<PianoRoll> roll;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastDir;

    // controls
    juce::Label titleLabel, statusLabel, renderLabel, infoTitle, infoLabel, infoSub, startLbl, endLbl, shiftLbl;
    juce::Label vibLbl, driftLbl, transLbl, sensLbl, rootLbl, scaleLbl, qualityLbl;
    juce::TextButton openBtn, exportBtn, undoBtn, redoBtn, playBtn, loopBtn, detectBtn, fitBtn, helpBtn, selectAllBtn, resetAllBtn, aboutBtn, audioBtn;
    juce::TextButton splitBtn, mergeBtn, delBtn, resetPitchBtn, scaleSnapBtn;
    juce::ComboBox qualityCombo, rootCombo, scaleCombo;
    juce::ToggleButton snapToggle;
    juce::Slider transSlider, sensSlider, vibSlider, driftSlider;
    BusyOverlay busyOverlay;
    juce::Label busyText;
    BusyBarComponent busyBar;
    bool busyIndeterminate = false;
    juce::TextButton busyCancel;

    // analysis
    std::thread analysisThread;
    std::atomic<bool> analysisDone { false }, analysisCancel { false }, analysisOk { false };
    std::atomic<float> analysisProgress { 0.0f };
    bool analysisBusy = false;
    bool harvestQuality = false;
    juce::String pendingError;

    // export
    std::thread exportThread;
    std::atomic<bool> exportDone { false }, exportCancel { false }, exportOk { false };
    std::atomic<float> exportProgress { 0.0f };
    bool exportBusy = false;
    juce::String exportPath, exportError;

    // audio device state
    juce::String audioErrorText;
    std::atomic<juce::int64> callbackCount { 0 };
    bool audioStalled = false;
    juce::int64 lastCallbackCount = 0;
    double lastCallbackChangeMs = 0.0;
    juce::String audioDeviceName;
    double devSampleRate = 44100.0;

    // playback fallback used when no audio device could be opened (keeps the playhead moving)
    bool fallbackPlaying = false;
    double fallbackPos = 0.0, fallbackLastMs = 0.0, fallbackLoopA = 0.0, fallbackLoopB = -1.0;

    // audition state
    bool auditionActive = false;
    bool auditionLoop = true;
    int auditionNoteId = -1;
    juce::int64 auditionA = 0, auditionB = 0;
    double auditionHoldUntilMs = 0.0;

    // test tone
    std::atomic<int> toneSamplesLeft { 0 };
    double tonePhase = 0.0;

    bool busy = false;
    int  lastRendered = -1;
    bool suppressInspector = false;
    double lastPlayhead = 0.0;
    juce::String lastStatus;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace vpe
