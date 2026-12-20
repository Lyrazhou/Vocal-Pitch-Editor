#include "AppLookAndFeel.h"
#include "Theme.h"
#include "UiFont.h"
namespace vpe
{
AppLookAndFeel::AppLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, Col::bg);
    setColour (juce::DocumentWindow::backgroundColourId, Col::bg);
    setColour (juce::TextButton::buttonColourId, Col::panel2);
    setColour (juce::TextButton::buttonOnColourId, Col::accent.darker (0.35f));
    setColour (juce::TextButton::textColourOffId, Col::text);
    setColour (juce::TextButton::textColourOnId, Col::text);
    setColour (juce::ComboBox::backgroundColourId, Col::panel2);
    setColour (juce::ComboBox::outlineColourId, Col::line);
    setColour (juce::ComboBox::textColourId, Col::text);
    setColour (juce::ComboBox::arrowColourId, Col::textDim);
    setColour (juce::ComboBox::focusedOutlineColourId, Col::accent);
    setColour (juce::PopupMenu::backgroundColourId, Col::panel);
    setColour (juce::PopupMenu::textColourId, Col::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Col::accent.darker (0.45f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::PopupMenu::headerTextColourId, Col::textDim);
    setColour (juce::Slider::textBoxTextColourId, Col::text);
    setColour (juce::Slider::textBoxBackgroundColourId, Col::panel);
    setColour (juce::Slider::textBoxOutlineColourId, Col::line);
    setColour (juce::Slider::textBoxHighlightColourId, Col::accent.withAlpha (0.4f));
    setColour (juce::Slider::thumbColourId, Col::accent);
    setColour (juce::Slider::trackColourId, Col::accent.withAlpha (0.55f));
    setColour (juce::Slider::backgroundColourId, Col::line);
    setColour (juce::ToggleButton::textColourId, Col::text);
    setColour (juce::ToggleButton::tickColourId, Col::accent);
    setColour (juce::ToggleButton::tickDisabledColourId, Col::textDim);
    setColour (juce::ScrollBar::thumbColourId, Col::line.brighter (0.35f));
    setColour (juce::ScrollBar::trackColourId, Col::panel);
    setColour (juce::Label::textColourId, Col::text);
    setColour (juce::TextEditor::backgroundColourId, Col::panel2);
    setColour (juce::TextEditor::textColourId, Col::text);
    setColour (juce::TextEditor::outlineColourId, Col::line);
    setColour (juce::TextEditor::focusedOutlineColourId, Col::accent);
    setColour (juce::TextEditor::highlightColourId, Col::accent.withAlpha (0.4f));
    setColour (juce::ProgressBar::backgroundColourId, Col::line);
    setColour (juce::ProgressBar::foregroundColourId, Col::accent);
    setColour (juce::AlertWindow::backgroundColourId, Col::panel);
    setColour (juce::AlertWindow::textColourId, Col::text);
    setColour (juce::AlertWindow::outlineColourId, Col::line);
    setColour (juce::TooltipWindow::backgroundColourId, Col::panel2);
    setColour (juce::TooltipWindow::textColourId, Col::text);
    setColour (juce::ScrollBar::backgroundColourId, Col::panel);
}

juce::Font AppLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return uiFont (juce::jmin (15.0f, (float) buttonHeight * 0.5f));
}

juce::Font AppLookAndFeel::getLabelFont (juce::Label& l)
{
    const auto f = l.getFont();
    return f.getTypefaceName().isEmpty() ? uiFont (f.getHeight()) : f;
}

juce::Font AppLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return uiFont (14.0f);
}

juce::Font AppLookAndFeel::getPopupMenuFont()
{
    return uiFont (15.0f);
}

void AppLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& backgroundColour,
                                           bool isMouseOverButton, bool isButtonDown)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    juce::Colour c = backgroundColour;
    if (b.getToggleState()) c = Col::accent.darker (0.45f);
    if (isMouseOverButton) c = c.brighter (0.18f);
    if (isButtonDown) c = c.darker (0.2f);
    if (! b.isEnabled()) c = c.withAlpha (0.45f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (b.getToggleState() ? Col::accent : Col::line);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

void AppLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool isMouseOverButton, bool isButtonDown)
{
    const float h = (float) b.getHeight();
    const float box = juce::jmin (h - 8.0f, 18.0f);
    auto r = juce::Rectangle<float> (1.0f, (h - box) * 0.5f, box, box);
    juce::Colour c = b.getToggleState() ? Col::accent : Col::panel2;
    if (isMouseOverButton) c = c.brighter (0.15f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 3.0f);
    g.setColour (b.getToggleState() ? Col::accent.brighter (0.5f) : Col::line);
    g.drawRoundedRectangle (r, 3.0f, 1.0f);
    if (b.getToggleState())
    {
        g.setColour (Col::bg);
        juce::Path p;
        p.startNewSubPath (r.getX() + box * 0.25f, r.getCentreY());
        p.lineTo (r.getX() + box * 0.44f, r.getBottom() - box * 0.28f);
        p.lineTo (r.getRight() - box * 0.22f, r.getY() + box * 0.3f);
        g.strokePath (p, juce::PathStrokeType (2.2f));
    }
    g.setColour (b.isEnabled() ? Col::text : Col::textDim);
    g.setFont (uiFont (14.0f));
    g.drawText (b.getButtonText(), juce::Rectangle<float> (box + 8.0f, 0, (float) b.getWidth() - box - 8.0f, h), juce::Justification::centredLeft);
}

void AppLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& b)
{
    auto r = juce::Rectangle<float> (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f);
    g.setColour (Col::panel2);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (b.hasKeyboardFocus (true) ? Col::accent : Col::line);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    const float cx = (float) width - 12.0f, cy = (float) height * 0.5f;
    juce::Path p;
    p.addTriangle (cx - 4.5f, cy - 2.5f, cx + 4.5f, cy - 2.5f, cx, cy + 3.5f);
    g.setColour (Col::textDim);
    g.fillPath (p);
}

void AppLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                       float, float, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearHorizontal) { LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0, 0, style, s); return; }
    const float cy = (float) y + (float) height * 0.5f;
    const float x0 = (float) x + 6.0f, x1 = (float) x + width - 6.0f;
    g.setColour (Col::line);
    g.fillRoundedRectangle (x0, cy - 2.0f, x1 - x0, 4.0f, 2.0f);
    g.setColour (Col::accent.withAlpha (s.isEnabled() ? 0.65f : 0.2f));
    g.fillRoundedRectangle (x0, cy - 2.0f, sliderPos - x0, 4.0f, 2.0f);
    g.setColour (s.isEnabled() ? Col::accent : Col::textDim);
    g.fillEllipse (sliderPos - 6.0f, cy - 6.0f, 12.0f, 12.0f);
    g.setColour (Col::bg);
    g.drawEllipse (sliderPos - 6.0f, cy - 6.0f, 12.0f, 12.0f, 1.0f);
}
}
