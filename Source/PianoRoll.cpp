#include "PianoRoll.h"
#include "MainComponent.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

namespace vpe
{

static juce::String fmtTime (double t)
{
    const int m = (int) (t / 60.0);
    const double s = t - m * 60.0;
    return juce::String::formatted ("%d:%05.2f", m, s);
}

static double chooseTimeStep (double pxPerSec)
{
    const double candidates[] = { 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 20, 60 };
    for (double c : candidates) if (c * pxPerSec > 46.0) return c;
    return 60.0;
}

PianoRoll::PianoRoll (MainComponent& o) : owner (o)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    addAndMakeVisible (hBar);
    hBar.setRangeLimits (0.0, 1.0);
    hBar.setCurrentRange (0.0, 1.0);
    hBar.addListener (this);
    startTimerHz (30);
}

PianoRoll::~PianoRoll() { stopTimer(); hBar.removeListener (this); }

void PianoRoll::scrollBarMoved (juce::ScrollBar*, double newRangeStart)
{
    viewT0 = newRangeStart;
    repaint();
}

void PianoRoll::refreshSnapshot()
{
    snap = owner.project().snapshotMutable();
    if (! curve || curveVersion != snap->version || (int) curve->size() != owner.project().track.frameCount())
    {
        curve = std::make_shared<std::vector<double>> (owner.project().computeTargetF0 (*snap));
        curveVersion = snap->version;
    }
    snapVersion = snap->version;
}

juce::Rectangle<int> PianoRoll::canvasRect() const
{
    auto b = getLocalBounds();
    b.removeFromLeft (keysW);
    b.removeFromTop (rulerH);
    b.removeFromBottom (13);
    return b;
}

float PianoRoll::timeToX (double t) const { return (float) (canvasRect().getX() + (t - viewT0) * pxPerSec); }
double PianoRoll::xToTime (float x) const { return viewT0 + (x - canvasRect().getX()) / pxPerSec; }
float PianoRoll::midiToYTop (double m) const { return (float) (canvasRect().getY() + (topMidi - m) * pxPerSemitone); }
double PianoRoll::yToMidi (float y) const { return topMidi - (y - canvasRect().getY()) / (double) pxPerSemitone; }
int PianoRoll::visibleRows() const { return (int) std::ceil (canvasRect().getHeight() / (double) pxPerSemitone) + 2; }

void PianoRoll::fitView()
{
    refreshSnapshot();
    const auto cr = canvasRect();
    const double dur = std::max (0.5, owner.project().duration());
    pxPerSec = std::clamp (cr.getWidth() / (dur + 0.2), 6.0, 1200.0);
    viewT0 = 0.0;
    if (snap && ! snap->notes.empty())
    {
        double lo = 200, hi = -10;
        for (auto& n : snap->notes) { lo = std::min (lo, std::min (n.targetMidi, n.origMidi)); hi = std::max (hi, std::max (n.targetMidi, n.origMidi)); }
        const double range = std::max (18.0, hi - lo + 9.0);
        pxPerSemitone = std::clamp ((int) (cr.getHeight() / range), 8, 34);
        topMidi = std::clamp ((int) std::ceil (hi + range * 0.5), 12, 108);
    }
    else
    {
        pxPerSemitone = 18;
        topMidi = 84;
    }
    updateScrollBar();
    repaint();
}

void PianoRoll::updateScrollBar()
{
    const double dur = std::max (1.0, owner.project().duration());
    const double vis = canvasRect().getWidth() / pxPerSec;
    if (std::abs (hBar.getRangeLimit().getEnd() - dur) > 1e-6) hBar.setRangeLimits (0.0, dur);
    hBar.setCurrentRange (viewT0, std::min (vis, dur), juce::dontSendNotification);
}

void PianoRoll::setPlayhead (double seconds)
{
    playhead = seconds;
    if (owner.isPlaying())
    {
        const double vis = canvasRect().getWidth() / pxPerSec;
        if (playhead > viewT0 + vis * 0.86 || playhead < viewT0) { viewT0 = std::max (0.0, playhead - vis * 0.12); updateScrollBar(); }
    }
}

ProjectViewState PianoRoll::getViewState() const
{
    ProjectViewState v;
    v.viewT0 = viewT0;
    v.pxPerSec = pxPerSec;
    v.topMidi = topMidi;
    v.pxPerSemitone = pxPerSemitone;
    v.playhead = playhead;
    return v;
}

void PianoRoll::setViewState (const ProjectViewState& v)
{
    pxPerSec = std::clamp (v.pxPerSec, 6.0, 5000.0);
    topMidi = std::clamp (v.topMidi, 12, 127);
    pxPerSemitone = std::clamp (v.pxPerSemitone, 4, 80);
    viewT0 = std::max (0.0, v.viewT0);
    refreshSnapshot();
    updateScrollBar();
    repaint();
}

void PianoRoll::ensurePlayheadVisible() { setPlayhead (owner.playheadSeconds()); }

void PianoRoll::refreshFromProject()
{
    refreshSnapshot();
    fitView();
}

void PianoRoll::timerCallback()
{
    refreshSnapshot();
    playhead = owner.playheadSeconds();
    setPlayhead (playhead);
    updateScrollBar();
    repaint();
}

void PianoRoll::resized()
{
    hBar.setBounds (keysW, getHeight() - 13, getWidth() - keysW, 13);
    updateScrollBar();
}

Note* PianoRoll::findNoteAt (const std::shared_ptr<NoteSet>& ns, float x, float y) const
{
    if (! ns) return nullptr;
    for (int i = (int) ns->notes.size() - 1; i >= 0; --i)
    {
        auto& n = ns->notes[(size_t) i];
        const float x0 = timeToX (n.start), x1 = timeToX (n.end);
        const float y0 = midiToYTop (n.targetMidi) + 1;
        if (x >= x0 - 2 && x <= x1 + 2 && y >= y0 - 3 && y <= y0 + pxPerSemitone + 1) return &n;
    }
    return nullptr;
}

void PianoRoll::selectOnly (int id, bool additive, bool toggle)
{
    owner.project().modify ([id, additive, toggle] (std::vector<Note>& v)
    {
        if (! additive && ! toggle) for (auto& n : v) n.selected = (n.id == id);
        else for (auto& n : v) if (n.id == id) n.selected = toggle ? ! n.selected : true;
    });
    refreshSnapshot();
    owner.notifySelectionChanged();
    repaint();
}

void PianoRoll::pushUndoOnce()
{
    if (! undoPushed) { owner.project().pushUndo(); undoPushed = true; }
}

void PianoRoll::notifyEdited (double t0, double t1) { owner.notifyEdited (t0, t1); }

void PianoRoll::seekFromMouse (float x)
{
    const double t = std::clamp (xToTime (x), 0.0, owner.project().duration());
    owner.seekTo (t);
    playhead = t;
    repaint();
}

// ---------------------------------------------------------------------------
void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (Col::bg);
    const auto cr = canvasRect();
    const auto& track = owner.project().track;

    // ---------------- ruler
    {
        g.setColour (Col::panel);
        g.fillRect (keysW, 0, getWidth() - keysW, rulerH);
        g.setColour (Col::line);
        g.drawHorizontalLine (rulerH - 1, (float) keysW, (float) getWidth());
        g.setColour (Col::bg);
        g.fillRect (0, 0, keysW, rulerH);
        g.setColour (Col::textDim);
        g.setFont (juce::Font (12.0f));
        g.drawText (juce::String::fromUTF8 ("音高编辑器"), juce::Rectangle<int> (0, 0, keysW, rulerH), juce::Justification::centred);
    }

    if (! snap || owner.project().audio.numSamples <= 0)
    {
        g.setColour (Col::panel);
        g.fillRect (cr);
        g.setColour (Col::textDim);
        g.setFont (juce::Font (22.0f));
        g.drawFittedText (juce::String::fromUTF8 ("打开歌声音轨（干声）开始编辑\n支持 WAV / MP3 / FLAC / AIFF"),
                          cr, juce::Justification::centred, 3);
        return;
    }

    const double visLen = cr.getWidth() / pxPerSec;
    const double step = chooseTimeStep (pxPerSec);

    // ---------------- rows
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (cr);
        const int rows = visibleRows();
        for (int k = 0; k < rows; ++k)
        {
            const int m = topMidi - k;
            const float y = midiToYTop (m);
            const bool black = isBlackKey (m);
            g.setColour (black ? Col::rowBlack : Col::rowWhite);
            g.fillRect ((float) cr.getX(), y, (float) cr.getWidth(), (float) pxPerSemitone);
            if (m % 12 == 0)
            {
                g.setColour (Col::octaveLine);
                g.drawHorizontalLine ((int) y, (float) cr.getX(), (float) cr.getRight());
            }
        }
        // ---------------- time grid
        const double tEnd = viewT0 + visLen;
        for (double t = std::floor (viewT0 / step) * step; t <= tEnd + step; t += step)
        {
            const float x = timeToX (t);
            if (x < cr.getX() - 2) continue;
            const bool major = std::fmod (t, step * 4.0) < 1e-6 || step >= 5.0;
            g.setColour (major ? Col::line : Col::lineSoft);
            g.drawVerticalLine ((int) x, (float) cr.getY(), (float) cr.getBottom());
        }
        // loop region
        if (owner.player().isLooping())
        {
            const double sr = owner.player().getSourceSampleRate();
            const float a = timeToX (owner.player().getLoopStart() / sr), b = timeToX (owner.player().getLoopEnd() / sr);
            g.setColour (Col::accent.withAlpha (0.07f));
            g.fillRect (a, (float) cr.getY(), b - a, (float) cr.getHeight());
            g.setColour (Col::accent.withAlpha (0.5f));
            g.drawVerticalLine ((int) a, (float) cr.getY(), (float) cr.getBottom());
            g.drawVerticalLine ((int) b, (float) cr.getY(), (float) cr.getBottom());
        }
    }

    // ---------------- keys strip
    {
        g.setColour (Col::panel2);
        g.fillRect (0, rulerH, keysW, getHeight() - rulerH);
        const int rows = visibleRows();
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (0, rulerH, keysW, getHeight() - rulerH - 13);
        for (int k = 0; k < rows; ++k)
        {
            const int m = topMidi - k;
            const float y = midiToYTop (m);
            const bool black = isBlackKey (m);
            const float w = black ? keysW * 0.62f : (float) keysW - 1;
            g.setColour (black ? juce::Colour (0xff101215) : juce::Colour (0xffe8e8e8));
            g.fillRect (0.0f, y + 0.5f, w, pxPerSemitone - 1.0f);
            g.setColour (juce::Colour (0xff3a3a3a));
            g.drawRect (0.0f, y + 0.5f, w, pxPerSemitone - 1.0f, 0.7f);
            if (! black && pxPerSemitone >= 10)
            {
                static const char* noteNames[] = { "C", "", "D", "", "E", "F", "", "G", "", "A", "", "B" };
                const int pc = ((m % 12) + 12) % 12;
                juce::String txt (noteNames[pc]);
                if (txt.isNotEmpty())
                {
                    if (pc == 0) txt += juce::String (m / 12 - 1);       // octave number on C
                    g.setColour (juce::Colour (0xff2a2a2a));
                    g.setFont (juce::Font (juce::jmin (11.0f, pxPerSemitone * 0.7f)));
                    g.drawText (txt, juce::Rectangle<float> (2, y, w - 3, (float) pxPerSemitone), juce::Justification::centredRight);
                }
            }
        }
        g.setColour (Col::line);
        g.drawVerticalLine (keysW, 0.0f, (float) getHeight());
    }

    // ---------------- notes and curve
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (cr);
        for (auto& n : snap->notes)
        {
            const float x0 = timeToX (n.start), x1 = timeToX (n.end);
            if (x1 < cr.getX() - 4 || x0 > cr.getRight() + 4) continue;
            drawNote (g, n, x0, x1);
        }
        drawCurve (g);

        if (marqueeVisible)
        {
            const float xa = timeToX (std::min (marqueeT0, marqueeT1)), xb = timeToX (std::max (marqueeT0, marqueeT1));
            const float ya = midiToYTop (std::max (marqueeM0, marqueeM1)) , yb = midiToYTop (std::min (marqueeM0, marqueeM1)) + pxPerSemitone;
            g.setColour (Col::accent.withAlpha (0.12f));
            g.fillRect (xa, ya, xb - xa, yb - ya);
            g.setColour (Col::accent.withAlpha (0.8f));
            g.drawRect (xa, ya, xb - xa, yb - ya, 1.0f);
        }

        // playhead
        const float px = timeToX (playhead);
        if (px >= cr.getX() - 2 && px <= cr.getRight() + 2)
        {
            g.setColour (Col::accent2.withAlpha (0.9f));
            g.drawVerticalLine ((int) px, (float) cr.getY(), (float) cr.getBottom());
        }
    }

    // ---------------- ruler labels (on top)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (keysW, 0, getWidth() - keysW, rulerH);
        g.setColour (Col::textDim);
        g.setFont (juce::Font (12.0f));
        const double tEnd = viewT0 + visLen;
        for (double t = std::floor (viewT0 / step) * step; t <= tEnd + step; t += step)
        {
            const float x = timeToX (t);
            if (x < keysW - 30) continue;
            g.drawText (fmtTime (t), (int) x + 4, 2, 70, rulerH - 2, juce::Justification::centredLeft);
            g.setColour (Col::line);
            g.drawVerticalLine ((int) x, (float) rulerH - 6, (float) rulerH - 1);
            g.setColour (Col::textDim);
        }
        const float px = timeToX (playhead);
        g.setColour (Col::accent2);
        juce::Path p;
        p.addTriangle (px - 5, (float) rulerH - 7, px + 5, (float) rulerH - 7, px, (float) rulerH - 1);
        g.fillPath (p);
        g.setFont (juce::Font (12.0f, juce::Font::bold));
        g.drawText (fmtTime (playhead), (int) px + 8, 2, 80, rulerH - 4, juce::Justification::centredLeft);
    }
}

void PianoRoll::drawNote (juce::Graphics& g, const Note& n, float x0, float x1)
{
    const auto cr = canvasRect();
    const float y = midiToYTop (n.targetMidi) + 1.0f;
    const float h = (float) std::max (3, pxPerSemitone - 2);
    juce::Rectangle<float> r (x0, y, std::max (2.0f, x1 - x0), h);
    juce::Colour base = noteColour (n.targetMidi);
    g.setColour (base.withAlpha (n.selected ? 0.95f : 0.72f));
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (n.selected ? Col::accent2 : juce::Colour (0xff101216).withAlpha (0.8f));
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, n.selected ? 2.0f : 1.0f);
    if (n.selected)
    {
        g.setColour (Col::text.withAlpha (0.75f));
        g.fillRect (x0 + 3.0f, y + 3.0f, 2.0f, h - 6.0f);
        g.fillRect (x1 - 5.0f, y + 3.0f, 2.0f, h - 6.0f);
    }
    const float w = x1 - x0;
    if (w > 46.0f && pxPerSemitone >= 11)
    {
        g.setColour (juce::Colours::black.withAlpha (0.72f));
        g.setFont (juce::Font (juce::jmin (12.0f, (float) pxPerSemitone * 0.72f)));
        juce::String s = Project::noteLabel (n.targetMidi);
        const double sh = n.targetMidi - n.origMidi;
        if (std::abs (sh) > 0.05) s << (sh > 0 ? "  +" : "  ") << juce::String (sh, 2) << "st";
        g.drawText (s, (int) x0 + 8, (int) y, (int) std::max (10.0f, w - 14), (int) h, juce::Justification::centredLeft, false);
    }
    juce::ignoreUnused (cr);
}

void PianoRoll::drawCurve (juce::Graphics& g)
{
    const auto& track = owner.project().track;
    if (! curve || (int) curve->size() != track.frameCount() || track.frameCount() == 0) return;
    const auto cr = canvasRect();
    const int n = track.frameCount();
    const double dt = track.framePeriod;
    const int i0 = std::max (0, (int) (viewT0 / dt) - 2);
    const int i1 = std::min (n - 1, (int) ((viewT0 + cr.getWidth() / pxPerSec) / dt) + 2);
    const double cy = pxPerSemitone * 0.5;

    auto pathFor = [&] (const std::vector<double>& src, const std::vector<char>& mask)
    {
        juce::Path p;
        bool open = false;
        for (int i = i0; i <= i1; ++i)
        {
            const double f = src[(size_t) i];
            if (f > 0.0 && mask[(size_t) i])
            {
                const float x = timeToX (i * dt), y = midiToYTop (hzToMidi (f)) + (float) cy;
                if (! open) { p.startNewSubPath (x, y); open = true; }
                else p.lineTo (x, y);
            }
            else open = false;
        }
        return p;
    };

    std::vector<char> all ((size_t) n, 1);
    g.setColour (Col::curveOrig.withAlpha (0.55f));
    g.strokePath (pathFor (track.f0, all), juce::PathStrokeType (1.0f));

    // target curve: only inside notes
    std::vector<char> mask ((size_t) n, 0);
    for (auto& nt : snap->notes)
    {
        const int a = std::max (i0, (int) (nt.start / dt)), b = std::min (i1, (int) (nt.end / dt));
        for (int i = a; i <= b; ++i) mask[(size_t) i] = 1;
    }
    g.setColour (Col::curveTarget.withAlpha (0.95f));
    g.strokePath (pathFor (*curve, mask), juce::PathStrokeType (1.6f));
}

// ---------------------------------------------------------------------------
void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    refreshSnapshot();
    const auto cr = canvasRect();
    dragStartPos = e.position.toInt();
    undoPushed = false; didMove = false; marqueeVisible = false;

    if (e.x < keysW)
    {
        owner.stopAudition();
        drag = Drag::ScrollKeys;
        dragStartTopMidi = topMidi;
        return;
    }
    if (e.y < rulerH)
    {
        drag = Drag::Scrub;
        seekFromMouse ((float) e.x);
        return;
    }
    if (! cr.contains (e.x, e.y) || e.y > cr.getBottom()) { drag = Drag::None; return; }

    Note* hit = findNoteAt (snap, (float) e.x, (float) e.y);
    if (e.mods.isPopupMenu())
    {
        owner.stopAudition();
        if (hit) showContextMenu (hit, e.getScreenPosition());
        drag = Drag::None;
        return;
    }
    const bool additive = e.mods.isShiftDown(), toggle = e.mods.isCtrlDown() || e.mods.isCommandDown();

    if (hit == nullptr)
    {
        owner.stopAudition();
        if (! additive && ! toggle) { owner.project().modify ([] (std::vector<Note>& v) { for (auto& n : v) n.selected = false; }); refreshSnapshot(); owner.notifySelectionChanged(); }
        drag = Drag::Marquee;
        marqueeAdditive = additive || toggle;
        marqueeT0 = xToTime ((float) e.x);
        marqueeT1 = marqueeT0;
        marqueeM0 = (int) std::lround (yToMidi ((float) e.y));
        marqueeM1 = marqueeM0;
        dragStarts.clear();
        for (auto& n : snap->notes) if (n.selected) dragStarts.push_back ({ n.id, n.start, n.end, n.origMidi, n.targetMidi });
        repaint();
        return;
    }

    const Note hitCopy = *hit;                       // selectOnly() refreshes the snapshot, so keep a copy
    const int hitId = hitCopy.id;
    const double hitStart = hitCopy.start, hitEnd = hitCopy.end;
    if (! hit->selected || toggle) selectOnly (hitId, additive, toggle);
    else if (additive) selectOnly (hitId, true, false);

    // edges?
    const float x0 = timeToX (hitStart), x1 = timeToX (hitEnd);
    const float margin = juce::jmin (9.0f, (x1 - x0) * 0.3f);
    if (e.x <= x0 + margin) drag = Drag::ResizeL;
    else if (e.x >= x1 - margin) drag = Drag::ResizeR;
    else drag = Drag::Pitch;

    auditionNoteId = hitId;
    owner.auditionBegin (hitCopy, true);   // preview the note; stays looping while dragging
    dragStarts.clear();
    for (auto& n : snap->notes) if (n.selected) dragStarts.push_back ({ n.id, n.start, n.end, n.origMidi, n.targetMidi });
    dragStartTime = xToTime ((float) e.x);
    dragStartMidi = yToMidi ((float) e.y);
    repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    const double dur = owner.project().duration();
    switch (drag)
    {
        case Drag::Scrub: seekFromMouse ((float) e.x); return;
        case Drag::ScrollKeys:
        {
            topMidi = std::clamp (dragStartTopMidi + (dragStartPos.y - e.y) / pxPerSemitone, 8, 116);
            repaint();
            return;
        }
        case Drag::None: return;
        case Drag::Marquee:
        {
            marqueeT0 = xToTime ((float) dragStartPos.x);
            marqueeT1 = xToTime ((float) e.x);
            marqueeM0 = (int) std::lround (yToMidi ((float) dragStartPos.y));
            marqueeM1 = (int) std::lround (yToMidi ((float) e.y));
            marqueeVisible = true;
            const double t0 = std::min (marqueeT0, marqueeT1), t1 = std::max (marqueeT0, marqueeT1);
            const int m0 = std::min (marqueeM0, marqueeM1), m1 = std::max (marqueeM0, marqueeM1);
            std::vector<int> base;
            if (marqueeAdditive) for (auto& s : dragStarts) base.push_back (s.id);
            owner.project().modify ([&] (std::vector<Note>& v)
            {
                for (auto& n : v)
                {
                    const bool inside = n.end >= t0 && n.start <= t1 && n.targetMidi >= m0 - 0.5 && n.targetMidi <= m1 + 0.5;
                    bool wasBase = false;
                    for (int id : base) if (id == n.id) wasBase = true;
                    n.selected = inside || wasBase;
                }
            });
            refreshSnapshot();
            owner.notifySelectionChanged();
            repaint();
            return;
        }
        case Drag::Pitch:
        {
            const float dy = (float) (dragStartPos.y - e.position.y);
            double delta = dy / (double) pxPerSemitone;
            const bool fine = e.mods.isAltDown();
            if (! fine) delta = std::round (delta);
            if (std::abs (delta) < 1e-9) return;
            pushUndoOnce();
            didMove = true;
            auto& proj = owner.project();
            proj.modify ([&] (std::vector<Note>& v)
            {
                for (auto& n : v)
                {
                    for (auto& s : dragStarts)
                    {
                        if (s.id != n.id) continue;
                        double t = s.target + delta;
                        if (! fine)
                        {
                            if (! proj.snapEnabled || fine) { /* fine */ }
                            else if (proj.scale.enabled && proj.scale.type != ScaleSettings::Chromatic) t = proj.nearestScalePitch (t);
                            else t = std::round (t);
                        }
                        n.targetMidi = std::clamp (t, 21.0, 108.0);
                        break;
                    }
                }
            });
            refreshSnapshot();
            notifyEdited (minStartOfSelected(), maxEndOfSelected());
            updateAuditionFromSnapshot();
            repaint();
            return;
        }
        case Drag::ResizeL:
        case Drag::ResizeR:
        {
            const double dtm = xToTime ((float) e.x) - dragStartTime;
            pushUndoOnce();
            didMove = true;
            owner.project().modify ([&] (std::vector<Note>& v)
            {
                for (auto& n : v)
                {
                    for (auto& s : dragStarts)
                    {
                        if (s.id != n.id) continue;
                        if (drag == Drag::ResizeL) n.start = std::max (0.0, std::round ((s.start + dtm) * 100.0) / 100.0);
                        else n.end = std::min (dur, std::round ((s.end + dtm) * 100.0) / 100.0);
                        if (n.end - n.start < 0.05)
                        {
                            if (drag == Drag::ResizeL) n.start = n.end - 0.05; else n.end = n.start + 0.05;
                        }
                        n.start = std::max (0.0, n.start); n.end = std::min (dur, n.end);
                        break;
                    }
                }
            });
            refreshSnapshot();
            notifyEdited (minStartOfSelected(), maxEndOfSelected());
            updateAuditionFromSnapshot();
            repaint();
            return;
        }
    }
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    const bool wasNoteDrag = (drag == Drag::Pitch || drag == Drag::ResizeL || drag == Drag::ResizeR);
    const bool moved = didMove;
    if (drag == Drag::Marquee) marqueeVisible = false;
    drag = Drag::None;
    dragStarts.clear();
    refreshSnapshot();
    if (wasNoteDrag) owner.auditionRelease (moved);
    auditionNoteId = -1;
    repaint();
}

// keeps the audition loop in sync with the note being dragged
void PianoRoll::updateAuditionFromSnapshot()
{
    if (! owner.isAuditioning() || ! snap) return;
    for (auto& n : snap->notes)
        if (n.id == auditionNoteId) { owner.auditionUpdate (n); break; }
}

void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    refreshSnapshot();
    if (e.x < keysW || e.y < rulerH) return;
    Note* hit = findNoteAt (snap, (float) e.x, (float) e.y);
    if (! hit) return;
    const int id = hit->id;
    const double hS = hit->start, hE = hit->end;
    owner.project().pushUndo();
    owner.project().modify ([id] (std::vector<Note>& v) { for (auto& n : v) if (n.id == id) n.targetMidi = n.origMidi; });
    refreshSnapshot();
    notifyEdited (hS - 0.1, hE + 0.1);
    for (auto& n : snap->notes) if (n.id == id) { auditionNoteId = id; owner.auditionBegin (n, true); break; }
    owner.notifySelectionChanged();
    repaint();
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    updateCursorFor ((float) e.x, (float) e.y);
}

void PianoRoll::mouseExit (const juce::MouseEvent&) { setMouseCursor (juce::MouseCursor::NormalCursor); }

void PianoRoll::updateCursorFor (float x, float y)
{
    if (x < keysW) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); return; }
    if (y < rulerH) { setMouseCursor (juce::MouseCursor::PointingHandCursor); return; }
    refreshSnapshot();
    Note* hit = findNoteAt (snap, x, y);
    if (! hit) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
    const float x0 = timeToX (hit->start), x1 = timeToX (hit->end);
    const float margin = juce::jmin (9.0f, (x1 - x0) * 0.3f);
    setMouseCursor ((x <= x0 + margin || x >= x1 - margin) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
}

void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double dur = owner.project().duration();
    if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        zoomAt ((float) e.x, w.deltaY > 0 ? 1.2 : (1.0 / 1.2));
        return;
    }
    if (e.mods.isShiftDown())
    {
        viewT0 = std::clamp (viewT0 - (double) w.deltaY * 2.0 * canvasRect().getWidth() / pxPerSec * 0.25, 0.0, std::max (0.0, dur - canvasRect().getWidth() / pxPerSec));
        updateScrollBar(); repaint();
        return;
    }
    if (e.mods.isAltDown())
    {
        pxPerSemitone = std::clamp (pxPerSemitone + (w.deltaY > 0 ? 2 : -2), 8, 40);
        repaint();
        return;
    }
    if (e.x < keysW || e.mods.isCommandDown())
    {
        topMidi = std::clamp (topMidi + (w.deltaY > 0 ? 2 : -2), 8, 116);
        repaint();
        return;
    }
    topMidi = std::clamp (topMidi + (w.deltaY > 0 ? 2 : -2), 8, 116);
    repaint();
}

void PianoRoll::zoomAt (float x, float factor)
{
    const double dur = owner.project().duration();
    const double vis = canvasRect().getWidth() / pxPerSec;
    const double tAt = xToTime (x);
    const double newPx = std::clamp (pxPerSec * factor, 6.0, 3000.0);
    const double newVis = canvasRect().getWidth() / newPx;
    pxPerSec = newPx;
    viewT0 = std::clamp (tAt - (x - canvasRect().getX()) / newPx, 0.0, std::max (0.0, dur - newVis));
    updateScrollBar(); repaint();
    juce::ignoreUnused (vis);
}

// ---------------------------------------------------------------------------
double PianoRoll::minStartOfSelected() const
{
    double t = 1e30;
    for (auto& n : snap->notes) if (n.selected) t = std::min (t, n.start);
    return t == 1e30 ? 0.0 : t;
}
double PianoRoll::maxEndOfSelected() const
{
    double t = 0.0;
    for (auto& n : snap->notes) if (n.selected) t = std::max (t, n.end);
    return t;
}

void PianoRoll::shiftSelectedBy (int semitones)
{
    if (! snap || snap->notes.empty()) return;
    owner.project().pushUndo();
    owner.project().modify ([semitones, this] (std::vector<Note>& v)
    {
        for (auto& n : v) if (n.selected) n.targetMidi = std::clamp (std::round (n.targetMidi) + semitones, 21.0, 108.0);
    });
    refreshSnapshot();
    notifyEdited (minStartOfSelected(), maxEndOfSelected());
    owner.notifySelectionChanged();
    repaint();
}

void PianoRoll::doSplit (double time)
{
    refreshSnapshot();
    if (! snap) return;
    int id = -1;
    for (auto& n : snap->notes) if (n.selected && time > n.start && time < n.end) { id = n.id; break; }
    if (id < 0) for (auto& n : snap->notes) if (time > n.start && time < n.end) { id = n.id; break; }
    if (id < 0) return;
    owner.project().pushUndo();
    owner.project().splitNote (id, time);
    refreshSnapshot();
    notifyEdited (time - 0.3, time + 0.3);
    repaint();
}

void PianoRoll::showContextMenu (Note* n, juce::Point<int> pos)
{
    if (! n) return;
    juce::PopupMenu m;
    m.addItem (1, juce::String::fromUTF8 ("还原音高（回到原始）"));
    m.addItem (2, juce::String::fromUTF8 ("颤音设为 0%（完全修正）"));
    m.addItem (3, juce::String::fromUTF8 ("颤音设为 100%（保留原始）"));
    m.addSeparator();
    m.addItem (4, juce::String::fromUTF8 ("在鼠标处分割"));
    m.addItem (5, juce::String::fromUTF8 ("合并所选"));
    m.addItem (6, juce::String::fromUTF8 ("删除所选"), true, false);
    const int id = n->id;
    juce::Component::SafePointer<PianoRoll> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (juce::Rectangle<int> (pos.x, pos.y, 1, 1)), [safe, id, this] (int r)
    {
        if (! safe) return;
        if (r == 0) return;
        auto& proj = owner.project();
        if (r == 1) { proj.pushUndo(); proj.modify ([id] (std::vector<Note>& v) { for (auto& n : v) if (n.id == id) n.targetMidi = n.origMidi; }); }
        else if (r == 2 || r == 3) { const float vv = r == 2 ? 0.0f : 1.0f; proj.pushUndo(); proj.modify ([id, vv] (std::vector<Note>& v) { for (auto& n : v) if (n.id == id) n.vibrato = vv; }); }
        else if (r == 4) { const double t = xToTime ((float) dragStartPos.x); doSplit (t); }
        else if (r == 5) owner.doMerge();
        else if (r == 6) owner.doDeleteSelected();
        refreshSnapshot();
        notifyEdited (0, proj.duration());
        owner.notifySelectionChanged();
        repaint();
    });
}

void PianoRoll::splitAtTime (double t) { doSplit (t); }

bool PianoRoll::keyPressed (const juce::KeyPress& k)
{
    const int raw = k.getKeyCode();
    const int code = (raw >= 'a' && raw <= 'z') ? raw - 32 : raw;   // normalise letter keys
    const bool ctrl = k.getModifiers().isCtrlDown() || k.getModifiers().isCommandDown();
    auto& proj = owner.project();

    if (code == juce::KeyPress::spaceKey) { owner.togglePlay(); return true; }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) { owner.doDeleteSelected(); return true; }
    if (ctrl && code == 'Z') { owner.undoEdit(); return true; }
    if (ctrl && code == 'Y') { owner.redoEdit(); return true; }
    if (ctrl && code == 'A') { owner.doSelectAll(); return true; }
    if (ctrl && code == 'C') { proj.copySelected(); return true; }
    if (ctrl && code == 'V') { proj.pushUndo(); proj.pasteAt (owner.playheadSeconds()); owner.notifyEdited (0, proj.duration()); refreshSnapshot(); repaint(); return true; }
    if (ctrl) return false;
    if (code == 'S') { doSplit (owner.playheadSeconds()); return true; }
    if (code == 'M') { owner.doMerge(); return true; }
    if (code == 'R') { owner.doResetPitch(); return true; }
    if (code == 'F') { fitView(); return true; }
    if (code == 'H' && k.getModifiers().isShiftDown()) { owner.showHelp(); return true; }
    if (code == juce::KeyPress::leftKey) { owner.seekTo (std::max (0.0, playhead - 1.0)); return true; }
    if (code == juce::KeyPress::rightKey) { owner.seekTo (std::min (proj.duration(), playhead + 1.0)); return true; }
    if (code == juce::KeyPress::homeKey) { owner.seekTo (0.0); return true; }
    if (code == juce::KeyPress::upKey) { shiftSelectedBy (1); return true; }
    if (code == juce::KeyPress::downKey) { shiftSelectedBy (-1); return true; }
    if (code == juce::KeyPress::escapeKey) { drag = Drag::None; owner.stopAudition(); return true; }
    if (code == '+' || code == '=') { zoomAt ((float) canvasRect().getCentreX(), 1.2); return true; }
    if (code == '-' || code == '_') { zoomAt ((float) canvasRect().getCentreX(), 1.0 / 1.2); return true; }
    return false;
}

} // namespace vpe
