#include "MainComponent.h"
#include "PianoRoll.h"
#include "Mp3Export.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <map>

namespace vpe
{

void BusyOverlay::paint (juce::Graphics& g) { g.fillAll (juce::Colours::black.withAlpha (0.58f)); }

bool MainComponent::suppressAudioAlert = false;

void BusyBarComponent::setProgress (double v, bool indeterminate)
{
    v = juce::jlimit (0.0, 1.0, v);
    const bool changed = (v != value) || (indeterminate != indet);
    value = v; indet = indeterminate;
    if (changed) repaint();
}

void BusyBarComponent::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.0f, 2.0f);
    const float h = r.getHeight();
    const float rad = h * 0.5f;
    g.setColour (Col::panel2);
    g.fillRoundedRectangle (r, rad);
    g.setColour (Col::line);
    g.drawRoundedRectangle (r, rad, 1.0f);
    if (indet)
    {
        // indeterminate: a soft highlight sweeps across the track (no misleading percentage)
        const double t = std::fmod (juce::Time::getMillisecondCounterHiRes() * 0.001, 1.5) / 1.5;
        const float w = r.getWidth() * 0.30f;
        const float x0 = r.getX() - w + (float) t * (r.getWidth() + w);
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip; clip.addRoundedRectangle (r, rad);
        g.reduceClipRegion (clip);
        juce::ColourGradient gr (Col::accent.withAlpha (0.0f), x0, 0.0f, Col::accent, x0 + w * 0.5f, 0.0f, false);
        gr.addColour (1.0, Col::accent.withAlpha (0.0f));
        g.setGradientFill (gr);
        g.fillRect (x0, r.getY(), w, h);
    }
    else
    {
        if (value > 0.0)
        {
            auto f = r.withWidth (juce::jmax (rad * 2.0f, r.getWidth() * (float) value));
            g.setColour (Col::accent);
            g.fillRoundedRectangle (f, rad);
        }
    }
}

static juce::Font mkFont (float size, bool bold = false)
{
    return juce::Font (size, bold ? juce::Font::bold : juce::Font::plain);
}

static void setupLabel (juce::Label& l, float size, juce::Colour c = Col::text, bool bold = false)
{
    l.setFont (mkFont (size, bold));
    l.setColour (juce::Label::textColourId, c);
    l.setJustificationType (juce::Justification::centredLeft);
    l.setInterceptsMouseClicks (false, false);
}

static void setupButton (juce::TextButton& b, const juce::String& text, const juce::String& tip = {})
{
    b.setButtonText (text);
    b.setTooltip (tip);
    b.setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

MainComponent::MainComponent (const juce::String& initialFile)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf);
    setDefaultFonts();
    setWantsKeyboardFocus (true);
    buildControls();
    roll = std::make_unique<PianoRoll> (*this);
    addAndMakeVisible (*roll);
    setSize (1400, 900);
    initAudioDevice();
    startTimerHz (30);
    lastDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    refreshInspector();
    refreshToolbarState();
    if (initialFile.isNotEmpty()) juce::MessageManager::callAsync ([this, initialFile] { loadFile (juce::File (initialFile)); });
    if (! audioDeviceRunning() && ! suppressAudioAlert)
        juce::MessageManager::callAsync ([this]
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("音频输出"),
                juce::String::fromUTF8 ("未找到可用的音频输出设备，播放时不会有声音。\n\n请点击工具栏的“音频设置”选择输出设备（或检查系统声音设置、蓝牙/USB 设备连接）。\n编辑和导出 WAV/FLAC/MP3 不受影响，诊断信息已写入临时目录 XianXiuYin_audio_log.txt。"));
        });
}

MainComponent::~MainComponent()
{
    stopTimer();
    analysisCancel.store (true);
    exportCancel.store (true);
    if (analysisThread.joinable()) analysisThread.join();
    if (exportThread.joinable()) exportThread.join();
    rend.stop();
    shutdownAudio();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

void MainComponent::setDefaultFonts()
{
    const auto names = juce::Font::findAllTypefaceNames();
    for (auto* cand : { "Microsoft YaHei UI", "Microsoft YaHei", "Noto Sans CJK SC", "Noto Sans SC", "Source Han Sans SC",
                        "WenQuanYi Zen Hei", "SimHei", "PingFang SC", "DejaVu Sans" })
    {
        if (names.contains (cand)) { juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypefaceName (cand); break; }
    }
}

void MainComponent::buildControls()
{
    titleLabel.setFont (mkFont (18, true));
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    titleLabel.setText (vpe::titleWithVersion(), juce::dontSendNotification);
    addAndMakeVisible (titleLabel);

    setupButton (openBtn, juce::String::fromUTF8 ("打开干声"), juce::String::fromUTF8 ("打开歌声音轨 (WAV / MP3 / FLAC / AIFF / OGG)"));
    setupButton (exportBtn, juce::String::fromUTF8 ("导出"), juce::String::fromUTF8 ("导出处理后的音频 (WAV / FLAC / MP3)"));
    setupButton (undoBtn, juce::String::fromUTF8 ("撤销"), juce::String::fromUTF8 ("撤销 (Ctrl+Z)"));
    setupButton (redoBtn, juce::String::fromUTF8 ("重做"), juce::String::fromUTF8 ("重做 (Ctrl+Y)"));
    setupButton (playBtn, juce::String::fromUTF8 ("播放"), juce::String::fromUTF8 ("播放 / 停止 (空格)。点击或拖动音符可试听该音符"));
    setupButton (loopBtn, juce::String::fromUTF8 ("循环"), juce::String::fromUTF8 ("循环播放选中区域（或整首）"));
    setupButton (selectAllBtn, juce::String::fromUTF8 ("全选"), juce::String::fromUTF8 ("全选音符 (Ctrl+A)"));
    setupButton (resetAllBtn, juce::String::fromUTF8 ("全部还原"), juce::String::fromUTF8 ("将所有音符的音高还原为原始"));
    setupButton (fitBtn, juce::String::fromUTF8 ("适应窗口"), juce::String::fromUTF8 ("适应窗口 (F)"));
    setupButton (helpBtn, juce::String::fromUTF8 ("帮助"), juce::String::fromUTF8 ("快捷键和说明"));
    setupButton (audioBtn, juce::String::fromUTF8 ("音频设置"), juce::String::fromUTF8 ("选择音频输出设备、测试扬声器"));
    setupButton (aboutBtn, juce::String::fromUTF8 ("关于"), juce::String::fromUTF8 ("版本与版权信息"));
    for (auto* b : { &openBtn, &exportBtn, &undoBtn, &redoBtn, &playBtn, &loopBtn, &selectAllBtn, &resetAllBtn, &fitBtn, &audioBtn, &aboutBtn, &helpBtn })
        addAndMakeVisible (*b);
    loopBtn.setClickingTogglesState (true);

    openBtn.onClick = [this] { doOpen(); };
    exportBtn.onClick = [this] { doExport(); };
    undoBtn.onClick = [this] { undoEdit(); };
    redoBtn.onClick = [this] { redoEdit(); };
    playBtn.onClick = [this] { togglePlay(); };
    selectAllBtn.onClick = [this] { doSelectAll(); };
    resetAllBtn.onClick = [this] { pushAllReset(); };
    fitBtn.onClick = [this] { doFit(); };
    helpBtn.onClick = [this] { showHelp(); };
    audioBtn.onClick = [this] { showAudioSettings(); };
    aboutBtn.onClick = [this] { showAbout(); };

    setupLabel (qualityLbl, 13, Col::textDim); qualityLbl.setText (juce::String::fromUTF8 ("检测精度"), juce::dontSendNotification);
    setupLabel (rootLbl, 13, Col::textDim); rootLbl.setText (juce::String::fromUTF8 ("调"), juce::dontSendNotification);
    setupLabel (scaleLbl, 13, Col::textDim); scaleLbl.setText (juce::String::fromUTF8 ("音阶"), juce::dontSendNotification);
    addAndMakeVisible (qualityLbl); addAndMakeVisible (rootLbl); addAndMakeVisible (scaleLbl);

    for (int i = 0; i < 12; ++i) rootCombo.addItem (midiName (60 + i).dropLastCharacters (1), i + 1);
    rootCombo.setSelectedId (1, juce::dontSendNotification);
    scaleCombo.addItem (juce::String::fromUTF8 ("半音 (Chromatic)"), 1);
    scaleCombo.addItem (juce::String::fromUTF8 ("大调 (Major)"), 2);
    scaleCombo.addItem (juce::String::fromUTF8 ("小调 (Minor)"), 3);
    scaleCombo.addItem (juce::String::fromUTF8 ("大调五声"), 4);
    scaleCombo.addItem (juce::String::fromUTF8 ("小调五声"), 5);
    scaleCombo.setSelectedId (1, juce::dontSendNotification);
    qualityCombo.addItem (juce::String::fromUTF8 ("快速 (DIO+StoneMask)"), 1);
    qualityCombo.addItem (juce::String::fromUTF8 ("精细 (Harvest)"), 2);
    qualityCombo.setSelectedId (1, juce::dontSendNotification);
    addAndMakeVisible (rootCombo); addAndMakeVisible (scaleCombo); addAndMakeVisible (qualityCombo);

    rootCombo.onChange = [this]
    {
        proj.scale.root = rootCombo.getSelectedId() - 1;
    };
    scaleCombo.onChange = [this]
    {
        const int id = std::max (1, scaleCombo.getSelectedId());
        proj.scale.type = id - 1;
        proj.scale.enabled = proj.scale.type != ScaleSettings::Chromatic;
    };
    qualityCombo.onChange = [this]
    {
        const bool h = qualityCombo.getSelectedId() == 2;
        if (h == harvestQuality) return;
        harvestQuality = h;
        if (proj.audio.numSamples > 0 && ! busy)
        {
            const auto res = juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("切换检测精度"),
                                                                 juce::String::fromUTF8 ("切换检测精度需要重新分析音高，当前所有编辑将丢失。是否继续？"), juce::String::fromUTF8 ("继续"), juce::String::fromUTF8 ("取消"), this);
            if (res != 0) startAnalysis (h);
            else qualityCombo.setSelectedId (h ? 1 : 2, juce::dontSendNotification);
        }
    };

    snapToggle.setButtonText (juce::String::fromUTF8 ("吸附半音 / 音阶"));
    snapToggle.setTooltip (juce::String::fromUTF8 ("开启后拖动音符吸附到半音（或选定音阶）；按住 Alt 可自由微调音分"));
    snapToggle.setToggleState (true, juce::dontSendNotification);
    snapToggle.onClick = [this] { proj.snapEnabled = snapToggle.getToggleState(); };
    addAndMakeVisible (snapToggle);

    setupButton (detectBtn, juce::String::fromUTF8 ("重新检测"), juce::String::fromUTF8 ("根据当前灵敏度重新检测音符"));
    detectBtn.onClick = [this] { doDetect(); };
    addAndMakeVisible (detectBtn);

    setupLabel (transLbl, 13, Col::textDim); transLbl.setText (juce::String::fromUTF8 ("过渡时间"), juce::dontSendNotification);
    addAndMakeVisible (transLbl);
    transSlider.setRange (0.0, 200.0, 1.0);
    transSlider.setValue (proj.transitionMs, juce::dontSendNotification);
    transSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    transSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    transSlider.setTextValueSuffix (" ms");
    transSlider.setTooltip (juce::String::fromUTF8 ("音符切换时的滑音 / 过渡时间，越大越平滑"));
    addAndMakeVisible (transSlider);
    transSlider.onValueChange = [this] { transLbl.setText (juce::String::fromUTF8 ("过渡时间"), juce::dontSendNotification); };
    transSlider.onDragEnd = [this]
    {
        if (suppressInspector) return;
        proj.transitionMs = transSlider.getValue();
        notifyEdited (0.0, proj.duration());
    };

    setupLabel (sensLbl, 13, Col::textDim); sensLbl.setText (juce::String::fromUTF8 ("灵敏度"), juce::dontSendNotification);
    addAndMakeVisible (sensLbl);
    sensSlider.setRange (0.0, 100.0, 1.0);
    sensSlider.setValue (50.0, juce::dontSendNotification);
    sensSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    sensSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    sensSlider.setTextValueSuffix (" %");
    addAndMakeVisible (sensSlider);
    sensSlider.onValueChange = [this] { proj.detect.sensitivity = (float) (sensSlider.getValue() / 100.0); };

    // ---- inspector
    auto addInsp = [this] (juce::Component& c) { addAndMakeVisible (c); };
    setupLabel (infoTitle, 13, Col::textDim, true); infoTitle.setText (juce::String::fromUTF8 ("选中音符"), juce::dontSendNotification); addInsp (infoTitle);
    setupLabel (infoLabel, 26, Col::text, true); infoLabel.setText (juce::String::fromUTF8 ("—"), juce::dontSendNotification); addInsp (infoLabel);
    setupLabel (infoSub, 13, Col::textDim); infoSub.setText ("", juce::dontSendNotification); addInsp (infoSub);
    infoSub.setJustificationType (juce::Justification::topLeft);
    setupLabel (startLbl, 13, Col::textDim); addInsp (startLbl);
    setupLabel (endLbl, 13, Col::textDim); addInsp (endLbl);
    setupLabel (shiftLbl, 13, Col::accent2); addInsp (shiftLbl);

    setupLabel (vibLbl, 13, Col::textDim); vibLbl.setText (juce::String::fromUTF8 ("颤音保留"), juce::dontSendNotification); addInsp (vibLbl);
    vibSlider.setRange (0.0, 200.0, 1.0);
    vibSlider.setValue (100.0, juce::dontSendNotification);
    vibSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    vibSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 20);
    vibSlider.setTextValueSuffix (" %");
    vibSlider.setTooltip (juce::String::fromUTF8 ("100% = 保留原始颤音；0% = 完全修正（音高更平直）"));
    addInsp (vibSlider);

    setupLabel (driftLbl, 13, Col::textDim); driftLbl.setText (juce::String::fromUTF8 ("音高漂移修正"), juce::dontSendNotification); addInsp (driftLbl);
    driftSlider.setRange (0.0, 100.0, 1.0);
    driftSlider.setValue (0.0, juce::dontSendNotification);
    driftSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    driftSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 20);
    driftSlider.setTextValueSuffix (" %");
    driftSlider.setTooltip (juce::String::fromUTF8 ("只消除缓慢的音高漂移，保留颤音（轻度模式）"));
    addInsp (driftSlider);

    vibSlider.onDragStart = [this] { if (countSelectedSafe() > 0) proj.pushUndo(); };
    driftSlider.onDragStart = [this] { if (countSelectedSafe() > 0) proj.pushUndo(); };
    auto applyVib = [this]
    {
        if (suppressInspector) return;
        const float v = (float) (vibSlider.getValue() / 100.0);
        const float d = (float) (driftSlider.getValue() / 100.0);
        double t0 = 1e30, t1 = 0.0;
        bool any = false;
        proj.modify ([&] (std::vector<Note>& vv)
        {
            for (auto& n : vv) if (n.selected) { n.vibrato = v; n.drift = d; any = true; t0 = std::min (t0, n.start); t1 = std::max (t1, n.end); }
        });
        if (any) notifyEdited (t0, t1);
    };
    vibSlider.onValueChange = [this, applyVib] { vibLbl.setText (juce::String::fromUTF8 ("颤音保留"), juce::dontSendNotification); applyVib(); };
    driftSlider.onValueChange = [this, applyVib] { applyVib(); };

    setupButton (resetPitchBtn, juce::String::fromUTF8 ("还原音高"), juce::String::fromUTF8 ("回到原始音高 (双击音符也可)"));
    setupButton (splitBtn, juce::String::fromUTF8 ("分割"), juce::String::fromUTF8 ("在播放头处分割所选音符 (S)"));
    setupButton (mergeBtn, juce::String::fromUTF8 ("合并"), juce::String::fromUTF8 ("合并所选音符 (M)"));
    setupButton (delBtn, juce::String::fromUTF8 ("删除"), juce::String::fromUTF8 ("删除所选音符 (Delete)"));
    for (auto* b : { &resetPitchBtn, &splitBtn, &mergeBtn, &delBtn }) addInsp (*b);
    resetPitchBtn.onClick = [this] { doResetPitch(); };
    splitBtn.onClick = [this] { doSplitAtPlayhead(); };
    mergeBtn.onClick = [this] { doMerge(); };
    delBtn.onClick = [this] { doDeleteSelected(); };
    setupButton (scaleSnapBtn, juce::String::fromUTF8 ("按当前音阶吸附所选"), juce::String::fromUTF8 ("把所选音符吸附到当前调式和音阶"));
    addInsp (scaleSnapBtn);
    scaleSnapBtn.onClick = [this] { doSnapSelectedToScale(); };

    // ---- busy overlay
    addChildComponent (busyOverlay);
    busyOverlay.setAlwaysOnTop (true);
    busyOverlay.addAndMakeVisible (busyText);
    busyOverlay.addAndMakeVisible (busyBar);
    busyOverlay.addAndMakeVisible (busyCancel);
    busyText.setFont (mkFont (20, true));
    busyText.setColour (juce::Label::textColourId, Col::text);
    busyText.setJustificationType (juce::Justification::centred);
    busyBar.setProgress (0.0, true);
        setupButton (busyCancel, juce::String::fromUTF8 ("取消"), "");
    busyCancel.onClick = [this]
    {
        if (analysisBusy) analysisCancel.store (true);
        if (exportBusy) exportCancel.store (true);
    };

    setupLabel (statusLabel, 13, Col::textDim);
    setupLabel (renderLabel, 13, Col::accent);
    statusLabel.setText (juce::String::fromUTF8 ("就绪。点击“打开干声”导入歌声音轨。"), juce::dontSendNotification);
    addAndMakeVisible (statusLabel);
    addAndMakeVisible (renderLabel);
}

void MainComponent::resized()
{
    auto b = getLocalBounds();
    auto top = b.removeFromTop (52).reduced (8, 8);
    auto row2 = b.removeFromTop (42).reduced (8, 6);
    b.removeFromTop (2);
    auto insp = b.removeFromRight (286);
    auto status = b.removeFromBottom (24).reduced (8, 2);
    b.reduce (4, 0);
    if (roll) roll->setBounds (b);

    titleLabel.setBounds (top.removeFromLeft (200));
    auto place = [&top] (juce::Component& c, int w) { c.setBounds (top.removeFromLeft (w)); top.removeFromLeft (6); };
    place (openBtn, 80); place (exportBtn, 56); place (undoBtn, 56); place (redoBtn, 56);
    top.removeFromLeft (10);
    place (playBtn, 64); place (loopBtn, 56);
    top.removeFromLeft (10);
    place (selectAllBtn, 56); place (resetAllBtn, 76);
    top.removeFromRight (6); place (helpBtn, 50); place (aboutBtn, 50); place (audioBtn, 76); place (fitBtn, 70);

    int x = row2.getX();
    auto row2place = [&row2] (juce::Component& c, int w) { c.setBounds (row2.removeFromLeft (w)); row2.removeFromLeft (8); };
    snapToggle.setBounds (row2.removeFromLeft (160)); row2.removeFromLeft (14);
    rootLbl.setBounds (row2.removeFromLeft (20)); row2place (rootCombo, 62);
    scaleLbl.setBounds (row2.removeFromLeft (30)); row2place (scaleCombo, 150);
    qualityLbl.setBounds (row2.removeFromLeft (56)); row2place (qualityCombo, 176);
    row2place (detectBtn, 96);
    transLbl.setBounds (row2.removeFromLeft (56)); row2place (transSlider, 196);
    sensLbl.setBounds (row2.removeFromLeft (42)); row2place (sensSlider, 186);

    // inspector
    insp.reduce (12, 12);
    insp.removeFromTop (2);
    infoTitle.setBounds (insp.removeFromTop (20));
    infoLabel.setBounds (insp.removeFromTop (38));
    infoSub.setBounds (insp.removeFromTop (34));
    insp.removeFromTop (4);
    startLbl.setBounds (insp.removeFromTop (20));
    endLbl.setBounds (insp.removeFromTop (20));
    shiftLbl.setBounds (insp.removeFromTop (22));
    insp.removeFromTop (8);
    vibLbl.setBounds (insp.removeFromTop (20));
    vibSlider.setBounds (insp.removeFromTop (24));
    insp.removeFromTop (6);
    driftLbl.setBounds (insp.removeFromTop (20));
    driftSlider.setBounds (insp.removeFromTop (24));
    insp.removeFromTop (10);
    auto g1 = insp.removeFromTop (30); resetPitchBtn.setBounds (g1.removeFromLeft (g1.getWidth() / 2 - 4)); g1.removeFromLeft (8); delBtn.setBounds (g1);
    insp.removeFromTop (6);
    auto g2 = insp.removeFromTop (30); splitBtn.setBounds (g2.removeFromLeft (g2.getWidth() / 2 - 4)); g2.removeFromLeft (8); mergeBtn.setBounds (g2);
    insp.removeFromTop (12);
    scaleSnapBtn.setBounds (insp.removeFromTop (30));

    statusLabel.setBounds (status);
    renderLabel.setBounds (status);
    renderLabel.setJustificationType (juce::Justification::centredRight);
    busyOverlay.setBounds (getLocalBounds());
    auto cb = getLocalBounds().withSizeKeepingCentre (560, 140);
    busyText.setBounds (cb.removeFromTop (52));
    busyBar.setBounds (cb.removeFromTop (26).reduced (40, 4));
    busyCancel.setBounds (cb.removeFromTop (38).withSizeKeepingCentre (100, 30));
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    // keys reach the focused component first; unhandled ones bubble up to here
    if (k.getKeyCode() == juce::KeyPress::escapeKey) { stopAudition(); return true; }
    return roll ? roll->keyPressed (k) : false;
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Col::bg);
    // inspector panel background
    auto b = getLocalBounds();
    b.removeFromTop (52 + 42 + 2);
    b.removeFromBottom (24);
    g.setColour (Col::panel);
    g.fillRect (b.removeFromRight (286));
    g.setColour (Col::line);
    g.drawVerticalLine (getWidth() - 286, 52.0f, (float) (getHeight() - 24));
    // separator lines
    g.setColour (Col::line);
    g.drawHorizontalLine (52, 0.0f, (float) getWidth());
    g.drawHorizontalLine (94, 0.0f, (float) getWidth());
    g.drawHorizontalLine (getHeight() - 24, 0.0f, (float) getWidth());
    g.setColour (Col::panel);
    g.fillRect (0, getHeight() - 24, getWidth(), 24);
}

// ---------------------------------------------------------------------------
double MainComponent::playheadSeconds() const
{
    const double sr = proj.audio.sampleRate > 0 ? proj.audio.sampleRate : 44100.0;
    if (! audioDeviceRunning()) return fallbackPos;
    return (double) play.getPosition() / sr;
}

bool MainComponent::isPlaying() const { return play.isPlaying() || fallbackPlaying; }

bool MainComponent::audioDeviceRunning() const
{
    const auto& dm = const_cast<MainComponent*> (this)->deviceManager;
    return dm.getCurrentAudioDevice() != nullptr && ! audioStalled;
}

void MainComponent::seekTo (double seconds)
{
    stopAudition();
    const double sr = proj.audio.sampleRate > 0 ? proj.audio.sampleRate : 44100.0;
    seconds = std::max (0.0, seconds);
    play.setPosition ((juce::int64) std::llround (seconds * sr));
    fallbackPos = seconds;
    lastPlayhead = seconds;
    if (roll) roll->setPlayhead (seconds);
}

void MainComponent::togglePlay()
{
    if (proj.audio.numSamples <= 0 || proj.track.frameCount() == 0) return;
    stopAudition();
    if (! audioDeviceRunning())
    {
        // no audio device: keep the UI usable, advance the playhead from the timer
        if (fallbackPlaying) fallbackPlaying = false;
        else
        {
            updateLoopFromSelection();
            fallbackPos = std::clamp (fallbackPos, 0.0, proj.duration());
            fallbackLastMs = juce::Time::getMillisecondCounterHiRes();
            fallbackPlaying = true;
        }
        refreshToolbarState();
        return;
    }
    if (play.isPlaying()) play.stop(); else { updateLoopFromSelection(); play.play(); }
    refreshToolbarState();
}

void MainComponent::tickFallbackPlayback()
{
    if (! fallbackPlaying) return;
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = std::clamp ((now - fallbackLastMs) / 1000.0, 0.0, 0.25);
    fallbackLastMs = now;
    const double dur = proj.duration();
    fallbackPos += dt;
    if (fallbackLoopB > fallbackLoopA && fallbackPos >= fallbackLoopB) fallbackPos = fallbackLoopA;
    else if (fallbackPos >= dur) { fallbackPos = dur; fallbackPlaying = false; }
}

// ---------------------------------------------------------------------------
// Audio device set-up: try the default backend first, then every other backend.
// The previous version silently gave up when the default device failed, which left
// the playhead frozen and no sound at all.
void MainComponent::initAudioDevice()
{
    setAudioChannels (0, 2);
    if (deviceManager.getCurrentAudioDevice() == nullptr)
    {
        auto& types = deviceManager.getAvailableDeviceTypes();
        juce::StringArray names;
        for (auto* t : types) if (t != nullptr) names.add (t->getTypeName());
        auto rank = [] (const juce::String& n)
        {
            const auto l = n.toLowerCase();
            if (l.contains ("wasapi")) return 0;
            if (l.contains ("directsound") || l.contains ("dsound")) return 1;
            if (l.contains ("asio")) return 3;
            return 2;
        };
        std::sort (names.begin(), names.end(), [&rank] (const juce::String& a, const juce::String& b)
        {
            const int ra = rank (a), rb = rank (b);
            if (ra != rb) return ra < rb;
            return a.compare (b) < 0;
        });
        for (auto& n : names)
        {
            deviceManager.setCurrentAudioDeviceType (n, true);
            if (deviceManager.getCurrentAudioDevice() != nullptr) break;
        }
    }
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        audioDeviceName = d->getName();
        devSampleRate = d->getCurrentSampleRate() > 0.0 ? d->getCurrentSampleRate() : 44100.0;
    }
    else audioErrorText = juce::String::fromUTF8 ("未找到可用的音频输出设备");
    writeAudioLog();
}

juce::String MainComponent::audioDeviceDescription() const
{
    const auto& dm = const_cast<MainComponent*> (this)->deviceManager;
    if (auto* d = dm.getCurrentAudioDevice())
        return juce::String (d->getName()) + juce::String::formatted ("  %.1f kHz / %d samples", d->getCurrentSampleRate() / 1000.0, d->getCurrentBufferSizeSamples());
    return audioErrorText.isNotEmpty() ? audioErrorText : juce::String::fromUTF8 ("未找到音频输出设备");
}

void MainComponent::writeAudioLog()
{
    juce::String log;
    log << "XianXiuYin " << vpe::versionString() << "\n"
        << "date: " << juce::Time::getCurrentTime().toString (true, true) << "\n"
        << "device types:\n";
    for (auto* t : deviceManager.getAvailableDeviceTypes())
        if (t != nullptr) log << "  - " << t->getTypeName() << "\n";
    if (auto* d = deviceManager.getCurrentAudioDevice())
        log << "opened: " << d->getName() << "  sr=" << d->getCurrentSampleRate()
            << "  buffer=" << d->getCurrentBufferSizeSamples() << "  outs=" << d->getActiveOutputChannels().countNumberOfSetBits() << "\n";
    else
        log << "opened: NONE  (" << audioErrorText << ")\n";
    log << "callbacks so far: " << (juce::int64) callbackCount.load() << (audioStalled ? "  (CALLBACK STALLED)" : "") << "\n"
        << "OS: " << juce::SystemStats::getOperatingSystemName() << "\n";
    const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("XianXiuYin_audio_log.txt");
    f.replaceWithText (log);
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (deviceManager, 0, 0, 1, 2, false, false, true, false);
    selector->setSize (560, 300);
    auto* content = new juce::Component();
    content->setSize (560, 336);
    content->addAndMakeVisible (selector);
    auto* testBtn = new juce::TextButton (juce::String::fromUTF8 ("播放测试音 (1 秒)"));
    testBtn->setBounds (360, 306, 190, 26);
    content->addAndMakeVisible (testBtn);
    auto* safe = new juce::Component::SafePointer<MainComponent> (this);
    testBtn->onClick = [safe] { if (auto* c = safe->getComponent()) c->startTestTone(); };
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (content);
    o.dialogTitle = juce::String::fromUTF8 ("音频设置 — 选择输出设备");
    o.dialogBackgroundColour = Col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

void MainComponent::startTestTone()
{
    if (! audioDeviceRunning()) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("音频输出"), audioDeviceDescription()); return; }
    tonePhase = 0.0;
    toneSamplesLeft.store ((int) std::lround (devSampleRate * 1.0));
}

void MainComponent::showAbout()
{
    const auto msg = juce::String::fromUTF8 ("弦修音（XianXiuYin） ") + vpe::versionString() + juce::String::fromUTF8 ("\n")
        + juce::String::fromUTF8 ("歌声音高修复工具（Vocal Pitch Editor）\n\n")
        + juce::String::fromUTF8 ("版权 © 2026 弦修音\n")
        + juce::String::fromUTF8 ("本软件由天琴工作室（Lyra Studio）出品，海舟（Lyrazhou）制作\n")
        + juce::String::fromUTF8 ("联系方式：fantasyland@163.com\n\n")
        + juce::String::fromUTF8 ("音频引擎：WORLD 声码器（BSD-3-Clause）\n界面框架：JUCE\nMP3 编码：LAME（LGPL）\n")
        + juce::String::fromUTF8 ("音频诊断日志：") + juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("XianXiuYin_audio_log.txt").getFullPathName();
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("关于 弦修音"), msg);
}

// ---------------------------------------------------------------------------
// Audition: clicking a note plays it, dragging a note keeps it sounding, and the
// note keeps looping for a short time after the mouse is released.
void MainComponent::auditionBegin (const Note& n, bool loopMode)
{
    if (proj.audio.numSamples <= 0 || proj.track.frameCount() == 0) return;
    const double sr = proj.audio.sampleRate;
    const double a = std::max (0.0, n.start - 0.04), b = std::min (proj.duration(), n.end + 0.04);
    auditionA = (juce::int64) std::llround (a * sr);
    auditionB = (juce::int64) std::llround (std::max (b, a + 0.08) * sr);
    auditionA = std::max ((juce::int64) 0, auditionA);
    auditionB = std::min ((juce::int64) proj.audio.numSamples, std::max (auditionB, auditionA + (juce::int64) (0.08 * sr)));
    auditionNoteId = n.id;
    auditionLoop = loopMode;
    auditionActive = true;
    auditionHoldUntilMs = 0.0;
    fallbackLoopA = a; fallbackLoopB = b;
    if (! audioDeviceRunning())
    {
        fallbackPos = a; fallbackPlaying = true; fallbackLastMs = juce::Time::getMillisecondCounterHiRes();
        return;
    }
    play.setLoop (loopMode, auditionA, auditionB);
    play.setPosition (auditionA);
    play.play();
    rend.setPrioritySample (auditionA);
    refreshToolbarState();
}

void MainComponent::auditionUpdate (const Note& n)
{
    if (! auditionActive || n.id != auditionNoteId) return;
    const double sr = proj.audio.sampleRate;
    const double a = std::max (0.0, n.start - 0.04), b = std::min (proj.duration(), n.end + 0.04);
    const juce::int64 na = std::max ((juce::int64) 0, (juce::int64) std::llround (a * sr));
    const juce::int64 nb = std::min ((juce::int64) proj.audio.numSamples, std::max ((juce::int64) std::llround (b * sr), na + (juce::int64) (0.08 * sr)));
    fallbackLoopA = a; fallbackLoopB = b;
    if (na == auditionA && nb == auditionB) return;
    auditionA = na; auditionB = nb;
    if (! audioDeviceRunning())
    {
        if (fallbackPos < a || fallbackPos > b) fallbackPos = a;
        return;
    }
    play.setLoop (auditionLoop, auditionA, auditionB);
    if (play.getPosition() < auditionA || play.getPosition() > auditionB) play.setPosition (auditionA);
    rend.setPrioritySample (play.getPosition());
}

void MainComponent::auditionRelease (bool didMove)
{
    if (! auditionActive) return;
    if (! didMove)                         // a plain click: play the note once and stop
    {
        auditionLoop = false;
        if (audioDeviceRunning()) play.setLoop (false, 0, 0);
    }
    // a dragged note keeps looping for another 1.2 s so the result can be heard
    auditionHoldUntilMs = auditionLoop ? juce::Time::getMillisecondCounterHiRes() + 1200.0 : juce::Time::getMillisecondCounterHiRes();
}

void MainComponent::stopAudition()
{
    if (! auditionActive) return;
    auditionActive = false;
    auditionNoteId = -1;
    play.stop();
    play.setLoop (false, 0, 0);
    fallbackPlaying = false;
    updateLoopFromSelection();
    refreshToolbarState();
}

juce::String MainComponent::renderStatusText() const
{
    if (proj.audio.numSamples <= 0) return {};
    const int total = rend.numChunks();
    const int done = rend.renderedCount();
    if (done < total) return juce::String::fromUTF8 ("渲染中 ") + juce::String (done) + " / " + juce::String (total) + juce::String::fromUTF8 (" 块");
    return {};
}

int MainComponent::countSelectedSafe()
{
    return proj.countSelected();
}

void MainComponent::updateLoopFromSelection()
{
    if (auditionActive) return;                       // audition owns the loop/position while it runs
    if (! play.isLooping() && ! loopBtn.getToggleState()) return;
    auto ns = proj.snapshot();
    double a = 0.0, b = proj.duration();
    double s0 = 1e30, s1 = 0.0; bool any = false;
    for (auto& n : ns->notes) if (n.selected) { s0 = std::min (s0, n.start); s1 = std::max (s1, n.end); any = true; }
    if (any) { a = std::max (0.0, s0 - 0.25); b = std::min (proj.duration(), s1 + 0.25); }
    const double sr = proj.audio.sampleRate;
    play.setLoop (loopBtn.getToggleState(), (juce::int64) (a * sr), (juce::int64) (b * sr));
    if (loopBtn.getToggleState()) { fallbackLoopA = a; fallbackLoopB = b; } else { fallbackLoopA = 0.0; fallbackLoopB = -1.0; }
}

void MainComponent::timerCallback()
{
    // keep the audio state fresh (device may be opened/closed via the settings dialog)
    // watchdog: a device can be "open" while its callback never runs (driver/VM/RDP quirks).
    // If that happens, fall back to timer playback so the UI stays usable.
    {
        const auto cc = callbackCount.load();
        const bool devOpen = deviceManager.getCurrentAudioDevice() != nullptr;
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        if (devOpen)
        {
            if (cc != lastCallbackCount) { lastCallbackCount = cc; lastCallbackChangeMs = nowMs; audioStalled = false; audioErrorText.clear(); }
            else if (! audioStalled && (isPlaying() || toneSamplesLeft.load() > 0) && nowMs - lastCallbackChangeMs > 2500.0)
            {
                audioStalled = true;
                audioErrorText = juce::String::fromUTF8 ("音频设备已打开，但系统没有回调（无声音）");
                if (auto* d = deviceManager.getCurrentAudioDevice()) audioDeviceName = d->getName();
                writeAudioLog();
            }
        }
        else { lastCallbackCount = cc; lastCallbackChangeMs = nowMs; }
    }

    const bool devOk = audioDeviceRunning();
    if (devOk)
    {
        if (auto* d = deviceManager.getCurrentAudioDevice()) { audioDeviceName = d->getName(); if (d->getCurrentSampleRate() > 0.0) devSampleRate = d->getCurrentSampleRate(); }
        if (fallbackPlaying && ! auditionActive)   // device appeared: hand the position over to the real player
        {
            play.setPosition ((juce::int64) std::llround (fallbackPos * proj.audio.sampleRate));
            fallbackPlaying = false;
            if (proj.audio.numSamples > 0) { updateLoopFromSelection(); play.play(); }
        }
    }
    else
    {
        audioErrorText = audioErrorText.isNotEmpty() ? audioErrorText : juce::String::fromUTF8 ("未找到可用的音频输出设备");
        if (play.isPlaying())                       // device disappeared while playing
        {
            fallbackPos = (double) play.getPosition() / std::max (1.0, proj.audio.sampleRate);
            play.stop();
            fallbackPlaying = true; fallbackLastMs = juce::Time::getMillisecondCounterHiRes();
        }
    }
    tickFallbackPlayback();
    if (roll) roll->setPlayhead (playheadSeconds());
    rend.setPrioritySample (auditionActive ? (juce::int64) std::llround (playheadSeconds() * proj.audio.sampleRate) : play.getPosition());

    // audition: finish one-shot notes at their end; stop looping auditions a moment after mouse-up
    if (auditionActive)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const juce::int64 at = (juce::int64) std::llround (playheadSeconds() * proj.audio.sampleRate);
        const bool finished = ! auditionLoop && at >= auditionB;
        if ((auditionHoldUntilMs > 0.0 && now > auditionHoldUntilMs) || finished) stopAudition();
    }

    // analysis poll
    if (analysisBusy)
    {
        busyBar.setProgress (analysisProgress.load(), busyIndeterminate);
        if (busyIndeterminate) busyBar.repaint();
        if (analysisDone.load())
        {
            if (analysisThread.joinable()) analysisThread.join();
            finalizeAnalysis();
        }
    }
    if (exportBusy)
    {
        busyBar.setProgress (exportProgress.load(), false);
        if (exportDone.load()) pollExport();
    }

    updateLoopFromSelection();

    // inspector refresh (not while a slider is being dragged)
    if (! vibSlider.isMouseButtonDown() && ! driftSlider.isMouseButtonDown() && ! transSlider.isMouseButtonDown())
        refreshInspector();
    refreshToolbarState();

    // status text
    juce::String st;
    if (proj.audio.numSamples > 0)
    {
        st << proj.title << "   " << juce::String::formatted ("%d:%05.2f / %d:%05.2f", (int) (playheadSeconds() / 60), std::fmod (playheadSeconds(), 60.0),
                                                            (int) (proj.duration() / 60), std::fmod (proj.duration(), 60.0));
        st << juce::String::formatted ("   %.1f kHz  %s", proj.audio.sampleRate / 1000.0, proj.audio.numChannels == 1 ? juce::String::fromUTF8 ("单声道") : juce::String::fromUTF8 ("立体声"));
        st << juce::String::fromUTF8 ("   音符: ") << (int) proj.snapshot()->notes.size();
        const int sel = proj.countSelected();
        if (sel > 0) st << juce::String::fromUTF8 ("   已选: ") << sel;
        if (isPlaying()) st << juce::String::fromUTF8 ("   ▶");
    }
    else st = juce::String::fromUTF8 ("就绪。点击“打开干声”导入歌声音轨。");
    st << juce::String::fromUTF8 ("   | 音频: ") << (audioDeviceRunning() ? audioDeviceDescription() : juce::String::fromUTF8 ("不可用 — 点击“音频设置”"));
    statusLabel.setColour (juce::Label::textColourId, audioDeviceRunning() ? Col::textDim : juce::Colours::tomato);
    statusLabel.setText (st, juce::dontSendNotification);
    renderLabel.setText (renderStatusText(), juce::dontSendNotification);
}

void MainComponent::refreshToolbarState()
{
    const bool loaded = proj.audio.numSamples > 0 && ! busy;
    for (auto* b : { &exportBtn, &playBtn, &detectBtn, &selectAllBtn, &resetAllBtn, &fitBtn }) b->setEnabled (loaded);
    undoBtn.setEnabled (proj.canUndo() && ! busy);
    redoBtn.setEnabled (proj.canRedo() && ! busy);
    const int sel = proj.countSelected();
    splitBtn.setEnabled (sel > 0 && ! busy);
    mergeBtn.setEnabled (sel > 1 && ! busy);
    delBtn.setEnabled (sel > 0 && ! busy);
    resetPitchBtn.setEnabled (sel > 0 && ! busy);
    scaleSnapBtn.setEnabled (sel > 0 && ! busy);
    vibSlider.setEnabled (sel > 0 && ! busy);
    driftSlider.setEnabled (sel > 0 && ! busy);
    snapToggle.setEnabled (! busy);
    playBtn.setButtonText (isPlaying() ? juce::String::fromUTF8 ("停止") : juce::String::fromUTF8 ("播放"));
    snapToggle.setToggleState (proj.snapEnabled, juce::dontSendNotification);
}

void MainComponent::refreshInspector()
{
    auto ns = proj.snapshot();
    std::vector<const Note*> sel;
    for (auto& n : ns->notes) if (n.selected) sel.push_back (&n);
    const bool any = ! sel.empty();
    if (! any)
    {
        infoTitle.setText (juce::String::fromUTF8 ("未选中音符"), juce::dontSendNotification);
        infoLabel.setText (juce::String::fromUTF8 ("—"), juce::dontSendNotification);
        infoSub.setText (juce::String::fromUTF8 ("点击卷帘上的音符进行编辑\nShift 加选   Ctrl 取消选择\n拖动上下改变音高，按住 Alt 自由微调"), juce::dontSendNotification);
        startLbl.setText ("", juce::dontSendNotification);
        endLbl.setText ("", juce::dontSendNotification);
        shiftLbl.setText ("", juce::dontSendNotification);
        return;
    }
    const Note& n = *sel.front();
    infoTitle.setText (sel.size() > 1 ? (juce::String::fromUTF8 ("选中 ") + juce::String ((int) sel.size()) + juce::String::fromUTF8 (" 个音符（显示第一个）")) : juce::String::fromUTF8 ("选中音符"), juce::dontSendNotification);
    infoLabel.setText (Project::noteLabel (n.targetMidi), juce::dontSendNotification);
    infoSub.setText (juce::String::fromUTF8 ("原始: ") + Project::noteLabel (n.origMidi) + juce::String::fromUTF8 ("\n起点: ") + juce::String (n.start, 2) + juce::String::fromUTF8 (" s   终点: ") + juce::String (n.end, 2) + juce::String::fromUTF8 (" s   时长: ") + juce::String (n.end - n.start, 2) + " s", juce::dontSendNotification);
    const double sh = n.targetMidi - n.origMidi;
    shiftLbl.setText (juce::String::fromUTF8 ("目标偏移: ") + juce::String (sh, 2) + juce::String::fromUTF8 (" 半音 (") + juce::String (sh * 100.0, 0) + juce::String::fromUTF8 (" 音分)"), juce::dontSendNotification);
    startLbl.setText ("", juce::dontSendNotification);
    endLbl.setText ("", juce::dontSendNotification);
    suppressInspector = true;
    vibSlider.setValue (n.vibrato * 100.0, juce::dontSendNotification);
    driftSlider.setValue (n.drift * 100.0, juce::dontSendNotification);
    suppressInspector = false;
}

void MainComponent::notifySelectionChanged() { updateLoopFromSelection(); refreshInspector(); refreshToolbarState(); }

void MainComponent::refreshTargetAndRenderer (double t0, double t1)
{
    if (proj.audio.numSamples <= 0 || proj.track.frameCount() == 0) return;
    auto ns = proj.snapshot();
    auto tgt = std::make_shared<std::vector<double>> (proj.computeTargetF0 (*ns));
    t0 = std::max (0.0, t0); t1 = std::min (proj.duration(), t1);
    rend.setNotes (ns, tgt, t0, t1);
}

void MainComponent::notifyEdited (double t0, double t1) { refreshTargetAndRenderer (t0, t1); }

// ---------------------------------------------------------------------------
void MainComponent::setBusy (const juce::String& text, bool indeterminate)
{
    busy = true;
    busyIndeterminate = indeterminate;
    busyText.setText (text, juce::dontSendNotification);
    busyBar.setProgress (0.0, indeterminate);
    busyOverlay.setVisible (true);
    busyOverlay.toFront (true);
    refreshToolbarState();
}

void MainComponent::hideBusy()
{
    busy = false;
    busyOverlay.setVisible (false);
    refreshToolbarState();
}

void MainComponent::doOpen()
{
    if (busy) return;
    chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("打开歌声音轨（干声）"), lastDir, "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f.existsAsFile()) loadFile (f);
    });
}

void MainComponent::loadFile (const juce::File& file)
{
    stopAudition();
    fallbackPlaying = false;
    play.stop();
    rend.stop();
    lastDir = file.getParentDirectory();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    if (! fm.getNumKnownFormats()) {}
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (! r || r->numChannels < 1)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("无法打开"), juce::String::fromUTF8 ("无法读取该音频文件: ") + file.getFileName());
        return;
    }
    const juce::int64 len = r->lengthInSamples;
    if (len <= 0) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("无法打开"), juce::String::fromUTF8 ("文件为空或格式不受支持")); return; }
    const int ch = std::min (2, (int) r->numChannels);
    AudioSourceData a;
    a.sampleRate = r->sampleRate;
    a.numChannels = ch;
    a.numSamples = len;
    a.ch.assign ((size_t) ch, std::vector<float> ((size_t) len, 0.0f));
    // JUCE 7.0.12 AudioFormatReader::read() writes into a null channel pointer when a
    // mono integer file is read into a one-channel buffer, so always read into two
    // channels and copy the wanted ones out afterwards.
    juce::AudioBuffer<float> tmp (2, 1 << 18);
    for (juce::int64 pos = 0; pos < len; pos += tmp.getNumSamples())
    {
        const int n = (int) std::min ((juce::int64) tmp.getNumSamples(), len - pos);
        if (! r->read (&tmp, 0, n, pos, true, true)) break;
        for (int c = 0; c < ch; ++c)
            std::memcpy (a.ch[(size_t) c].data() + pos, tmp.getReadPointer (std::min (c, (int) r->numChannels - 1)), sizeof (float) * (size_t) n);
    }
    r.reset();

    proj.audio = std::move (a);
    proj.filePath = file.getFullPathName();
    proj.title = file.getFileNameWithoutExtension();
    proj.track.clear();
    proj.clearNotes();
    proj.pushUndo();               // allow undo to remove the first detected notes
    play.setSourceInfo (proj.audio.numSamples, proj.audio.sampleRate, ch);
    rend.setSource (&proj.audio, &proj.track);
    if (roll) roll->repaint();
    startAnalysis (harvestQuality);
}

void MainComponent::startAnalysis (bool harvest)
{
    if (proj.audio.numSamples <= 0 || analysisBusy) return;
    stopAudition();
    fallbackPlaying = false;
    play.stop();
    rend.stop();
    analysisCancel.store (false);
    analysisProgress.store (0.0f);
    analysisDone.store (false);
    analysisOk.store (false);
    analysisBusy = true;
    harvestQuality = harvest;
    setBusy (juce::String::fromUTF8 ("正在分析音高…  ") + juce::String (harvest ? juce::String::fromUTF8 ("精细模式") : juce::String::fromUTF8 ("快速模式")), true);
    analysisThread = std::thread ([this, harvest]
    {
        F0Track t;
        const bool ok = analyzeF0 (proj.audio, t, harvest, analysisProgress, analysisCancel);
        if (ok)
        {
            proj.track = std::move (t);
            proj.detectNotes();
        }
        analysisOk.store (ok);
        analysisDone.store (true);
    });
}

void MainComponent::finalizeAnalysis()
{
    analysisBusy = false;
    const bool ok = analysisOk.load();
    if (ok)
    {
        proj.pushUndo();
        rend.setSource (&proj.audio, &proj.track);
        auto ns = proj.snapshot();
        auto tgt = std::make_shared<std::vector<double>> (proj.computeTargetF0 (*ns));
        rend.setNotes (ns, tgt, 0.0, proj.duration());
        rend.invalidateAll();
        rend.start();
        if (roll) { roll->refreshFromProject(); roll->fitView(); }
        if (roll) roll->setPlayhead (0.0);
    }
    else
    {
        proj.track.clear();
    }
    hideBusy();
    refreshInspector();
    refreshToolbarState();
}

void MainComponent::doDetect()
{
    if (busy || proj.audio.numSamples <= 0) return;
    stopAudition();
    if (proj.track.frameCount() == 0) { startAnalysis (harvestQuality); return; }
    proj.pushUndo();
    proj.detectNotes();
    rend.invalidateAll();
    refreshTargetAndRenderer (0.0, proj.duration());
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::doFit() { if (roll) roll->fitView(); }

void MainComponent::doSelectAll()
{
    proj.selectAll (true);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    notifySelectionChanged();
}

// range of selected notes (computed before editing)
static void rangeOfSelected (const Project& pr, double& t0, double& t1)
{
    auto ns = pr.snapshot();
    t0 = 1e30; t1 = 0.0;
    for (auto& n : ns->notes) if (n.selected) { t0 = std::min (t0, n.start); t1 = std::max (t1, n.end); }
    if (t0 > t1) { t0 = 0.0; t1 = pr.duration(); }
}

void MainComponent::pushAllReset()
{
    if (proj.audio.numSamples <= 0 || busy) return;
    proj.pushUndo();
    proj.modify ([] (std::vector<Note>& v) { for (auto& n : v) n.targetMidi = n.origMidi; });
    notifyEdited (0.0, proj.duration());
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::doResetPitch()
{
    double a, b; rangeOfSelected (proj, a, b);
    proj.pushUndo();
    proj.resetSelectedPitch();
    notifyEdited (a, b);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::doDeleteSelected()
{
    if (proj.countSelected() == 0) return;
    double a, b; rangeOfSelected (proj, a, b);
    proj.pushUndo();
    proj.deleteSelected();
    notifyEdited (a, b);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::doMerge()
{
    if (proj.countSelected() < 2) return;
    double a, b; rangeOfSelected (proj, a, b);
    proj.pushUndo();
    proj.mergeSelected();
    notifyEdited (a, b);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::doSplitAtPlayhead()
{
    if (! roll) return;
    roll->splitAtTime (playheadSeconds());
    refreshInspector();
}

void MainComponent::doSnapSelectedToScale()
{
    if (proj.countSelected() == 0) return;
    double a, b; rangeOfSelected (proj, a, b);
    proj.pushUndo();
    proj.modify ([this] (std::vector<Note>& v) { for (auto& n : v) if (n.selected) n.targetMidi = (double) proj.nearestScalePitch (n.targetMidi); });
    notifyEdited (a, b);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

static void diffRange (const std::vector<Note>& a, const std::vector<Note>& b, double& t0, double& t1)
{
    std::map<int, const Note*> mb;
    for (auto& n : b) mb[n.id] = &n;
    t0 = 1e30; t1 = 0.0;
    for (auto& n : a)
    {
        auto it = mb.find (n.id);
        const Note* o = it == mb.end() ? nullptr : it->second;
        if (! o || std::abs (o->start - n.start) > 1e-6 || std::abs (o->end - n.end) > 1e-6 || std::abs (o->targetMidi - n.targetMidi) > 1e-6
            || std::abs (o->origMidi - n.origMidi) > 1e-6 || std::abs (o->vibrato - n.vibrato) > 1e-6 || std::abs (o->drift - n.drift) > 1e-6)
        {
            t0 = std::min (t0, std::min (n.start, o ? o->start : n.start)); t1 = std::max (t1, std::max (n.end, o ? o->end : n.end));
        }
    }
    for (auto& n : b) if (mb.find (n.id) != mb.end() && std::find_if (a.begin(), a.end(), [&] (const Note& x) { return x.id == n.id; }) == a.end()) { t0 = std::min (t0, n.start); t1 = std::max (t1, n.end); }
    if (t0 > t1) { t0 = 0.0; t1 = 1e9; }
}

void MainComponent::undoEdit()
{
    if (busy) return;
    stopAudition();
    auto before = proj.snapshotMutable();
    if (! proj.undo()) return;
    auto after = proj.snapshotMutable();
    double a = 0.0, b = proj.duration();
    diffRange (before->notes, after->notes, a, b);
    notifyEdited (a, b);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::redoEdit()
{
    if (busy) return;
    stopAudition();
    auto before = proj.snapshotMutable();
    if (! proj.redo()) return;
    auto after = proj.snapshotMutable();
    double a = 0.0, b = proj.duration();
    diffRange (before->notes, after->notes, a, b);
    notifyEdited (a, b);
    if (roll) roll->refreshSnapshotPublic();
    if (roll) roll->repaint();
    refreshInspector();
}

void MainComponent::showHelp()
{
    const auto msg =
        (juce::String::fromUTF8 ("弦修音（XianXiuYin） ") + vpe::versionString() + juce::String::fromUTF8 ("\n\n" "基本流程\n" "  1. 打开干声（WAV/MP3/FLAC/AIFF）→ 自动分析音高并检测音符\n" "  2. 在钢琴卷帘上点击 / 框选音符\n" "  3. 上下拖动音符改音高（吸附半音/音阶；按住 Alt 自由微调音分）\n" "  4. 拖动音符左右边缘改变起止时间；双击音符还原音高\n" "  5. 导出 WAV / FLAC / MP3\n\n" "试听\n" "  点击音符 = 试听该音符；拖动音符时持续试听，松手后还会继续 1.2 秒\n" "  空格 = 播放/停止；Esc = 停止试听\n" "  工具栏“音频设置”= 选择输出设备、播放测试音\n\n" "鼠标\n" "  上下拖动音符体 = 改变音高      左右边缘 = 调整长度\n" "  空白处拖动 = 框选             Ctrl/Shift 点选 = 加选 / 切换\n" "  点击标尺 = 定位播放头          Ctrl+滚轮 = 横向缩放\n" "  滚轮 = 垂直滚动               Shift+滚轮 = 横向滚动    Alt+滚轮 = 垂直缩放\n" "  右键音符 = 菜单（分割/合并/删除/颤音设置）\n\n" "键盘\n" "  空格 播放/停止      Delete 删除       Ctrl+Z / Ctrl+Y 撤销/重做\n" "  S 在播放头分割     M 合并            R 还原音高     F 适应窗口\n" "  ↑ / ↓ 选中音符升高/降低一个半音     ← / → 播放头前后 1 秒\n" "  Ctrl+A 全选        Ctrl+C / Ctrl+V 复制 / 粘贴\n\n" "提示：颤音保留 100% = 保留原始颤音；0% = 完全拉直。\n" "音高漂移修正用于只消除缓慢跑调、保留颤音。"));
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("帮助 / 快捷键"), msg);
}

// ---------------------------------------------------------------------------
void MainComponent::doExport()
{
    if (busy || proj.audio.numSamples <= 0) return;
    chooser = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("导出音频"), lastDir.getChildFile (proj.title + "_tuned.wav"), audioExportFilter());
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (f.getFileExtension().isEmpty()) f = f.withFileExtension ("wav");
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext != ".wav" && ext != ".flac" && ext != ".mp3") { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("格式不支持"), juce::String::fromUTF8 ("请使用 .wav、.flac 或 .mp3 作为文件扩展名")); return; }
        startExport (f);
    });
}

void MainComponent::startExport (const juce::File& file)
{
    if (exportBusy) return;
    auto ns = proj.snapshot();
    auto tgt = std::make_shared<std::vector<double>> (proj.computeTargetF0 (*ns));
    const AudioSourceData* src = &proj.audio;
    const F0Track* trk = &proj.track;
    const double sr = proj.audio.sampleRate;
    const juce::int64 N = proj.audio.numSamples;
    const int ch = std::max (1, std::min (2, proj.audio.numChannels));
    const juce::String path = file.getFullPathName();

    exportCancel.store (false); exportDone.store (false); exportOk.store (false); exportProgress.store (0.0f);
    exportBusy = true;
    exportPath = path; exportError.clear();
    setBusy (juce::String::fromUTF8 ("正在导出音频…"), false);
    exportThread = std::thread ([this, src, trk, tgt, sr, N, ch, file]
    {
        auto fail = [this, file] (const juce::String& e) { exportError = e; file.deleteFile(); exportOk.store (false); exportDone.store (true); };
        juce::String sinkErr;
        auto sink = createAudioSink (file, sr, ch, sinkErr);
        if (! sink) { fail (sinkErr); return; }
        const int L = (int) std::lround (4.0 * sr);
        const int R = (int) std::lround (0.06 * sr);
        const int nChunks = (int) ((N + L - 1) / L);
        std::vector<float> buf[2], carry[2];
        for (int c = 0; c < 2; ++c) { buf[c].assign ((size_t) (L + R), 0.0f); carry[c].assign ((size_t) R, 0.0f); }
        for (int i = 0; i < nChunks; ++i)
        {
            if (exportCancel.load()) { fail (juce::String::fromUTF8 ("已取消导出")); return; }
            float* outs[2] = { buf[0].data(), buf[1].data() };
            renderChunk (*src, *trk, *tgt, (juce::int64) i * L, L + R, 2, outs, 40);
            const int n = (int) std::min ((juce::int64) L, N - (juce::int64) i * L);
            juce::AudioBuffer<float> block (ch, n);
            for (int c = 0; c < ch; ++c)
            {
                float* d = block.getWritePointer (c);
                for (int p = 0; p < n; ++p)
                {
                    float w = 1.0f;
                    if (p < R) w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) p / (float) R);
                    float v = buf[c][(size_t) p] * w + (p < R ? carry[c][(size_t) p] : 0.0f);
                    if (! std::isfinite (v)) v = 0.0f;
                    // soft limiter: WORLD synthesis can overshoot slightly; keep peaks below full scale
                    const float t = 0.98f;
                    if (v > t) v = t + (1.0f - t) * std::tanh ((v - t) / (1.0f - t));
                    else if (v < -t) v = -t - (1.0f - t) * std::tanh ((-v - t) / (1.0f - t));
                    d[p] = v;
                }
                for (int j = 0; j < R; ++j)
                    carry[c][(size_t) j] = buf[c][(size_t) (L + j)] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (R - 1 - j) / (float) R));
            }
            if (! sink->write (block, n)) { fail (juce::String::fromUTF8 ("写入失败（磁盘空间？）")); return; }
            exportProgress.store ((float) (i + 1) / (float) nChunks);
        }
        if (! sink->finish()) { fail (juce::String::fromUTF8 ("完成写入失败（磁盘空间？）")); return; }
        exportOk.store (true);
        exportDone.store (true);
    });
}

void MainComponent::pollExport()
{
    if (! exportDone.load()) return;
    if (exportThread.joinable()) exportThread.join();
    exportBusy = false;
    hideBusy();
    if (exportOk.load())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, juce::String::fromUTF8 ("导出完成"), juce::String::fromUTF8 ("已导出：\n") + exportPath);
    else
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, juce::String::fromUTF8 ("导出失败"), exportError);
}


void MainComponent::selftestEditAndExport (const juce::File& out)
{
    auto before = proj.snapshot();
    selftestLog = juce::String ("notes=") + juce::String ((int) before->notes.size());
    for (auto& n : before->notes) selftestLog += juce::String::formatted (" [%.2f:%.0f]", n.start, n.origMidi);

    proj.selectAll (true);
    proj.pushUndo();
    proj.modify ([] (std::vector<Note>& v) { for (auto& n : v) if (n.selected) n.targetMidi = n.origMidi + 1.0; });
    {
        auto a = proj.snapshot();
        int okShift = 1; for (auto& n : a->notes) if (n.selected && std::abs (n.targetMidi - (n.origMidi + 1.0)) > 1e-9) okShift = 0;
        selftestLog += juce::String (" shifted=") + (okShift ? "1" : "0");
    }
    undoEdit();
    {
        auto a = proj.snapshot();
        int okUndo = 1; for (auto& n : a->notes) if (std::abs (n.targetMidi - n.origMidi) > 1e-9) okUndo = 0;
        selftestLog += juce::String (" undo=") + (okUndo ? "1" : "0");
    }
    redoEdit();
    {
        auto a = proj.snapshot();
        int okRedo = 1; for (auto& n : a->notes) if (std::abs (n.targetMidi - (n.origMidi + 1.0)) > 1e-9) okRedo = 0;
        selftestLog += juce::String (" redo=") + (okRedo ? "1" : "0");
    }
    // also exercise split/merge on a copy of the model
    fprintf (stderr, "[VPE] selftest %s\n", selftestLog.toRawUTF8());
    // audition smoke test: start a note preview and verify the playhead actually advances
    // (works through the timer fallback when no audio device is available, as in CI)
    {
        auto ns = proj.snapshot();
        if (! ns->notes.empty())
        {
            const double s0 = ns->notes.front().start;
            auditionBegin (ns->notes.front(), true);
            juce::Component::SafePointer<MainComponent> safe (this);
            juce::Timer::callAfterDelay (900, [safe, s0, out]
            {
                if (auto* c = safe.getComponent())
                {
                    const bool adv = c->playheadSeconds() > s0 + 0.15;
                    fprintf (stderr, "[VPE] SELFTEST audition advanced=%d pos=%.2f\n", (int) adv, c->playheadSeconds());
                    c->stopAudition();
                    c->startExport (out);
                }
            });
            return;
        }
    }
    startExport (out);
}

// ---------------------------------------------------------------------------
void MainComponent::prepareToPlay (int, double sampleRate)
{
    devSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    play.prepareToPlay (0, sampleRate);
}

void MainComponent::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    callbackCount.fetch_add (1);
    play.getNextAudioBlock (info);

    // short test tone for the audio-settings dialog
    int rem = toneSamplesLeft.load();
    if (rem > 0)
    {
        const int n = std::min (rem, info.numSamples);
        const int total = std::max (1, (int) std::lround (devSampleRate));
        for (int i = 0; i < n; ++i)
        {
            const float env = std::min (1.0f, std::min ((float) (rem - i) / (float) (devSampleRate * 0.05), (float) i / (float) (devSampleRate * 0.01)));
            const float v = (float) (std::sin (tonePhase) * 0.2 * env);
            tonePhase += 2.0 * juce::MathConstants<double>::pi * 440.0 / devSampleRate;
            for (int c = 0; c < info.buffer->getNumChannels(); ++c)
                info.buffer->addSample (c, info.startSample + i, v);
        }
        (void) total;
        toneSamplesLeft.store (rem - n);
    }
}

void MainComponent::releaseResources() { play.releaseResources(); }

} // namespace vpe
