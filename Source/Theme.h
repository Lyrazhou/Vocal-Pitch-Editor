#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace vpe
{
namespace Col
{
    inline const juce::Colour bg           { 0xff17191d };
    inline const juce::Colour panel        { 0xff212429 };
    inline const juce::Colour panel2       { 0xff2a2e35 };
    inline const juce::Colour line         { 0xff343a43 };
    inline const juce::Colour lineSoft     { 0xff2b3037 };
    inline const juce::Colour text         { 0xffe7e9ec };
    inline const juce::Colour textDim      { 0xff8b929c };
    inline const juce::Colour accent       { 0xff2ec4b6 };  // teal
    inline const juce::Colour accent2      { 0xffff9f43 };  // orange
    inline const juce::Colour danger       { 0xffef5b5b };
    inline const juce::Colour rowWhite     { 0xff202329 };
    inline const juce::Colour rowBlack     { 0xff191b20 };
    inline const juce::Colour octaveLine   { 0xff39414c };
    inline const juce::Colour rowWhiteKey  { 0xff1d2026 };
    inline const juce::Colour rowBlackKey  { 0xff14161a };
    inline const juce::Colour curveOrig    { 0xff9aa3af };
    inline const juce::Colour curveTarget  { 0xffffb86b };
}

// note name for a midi number (C4 == 60)
inline juce::String midiName (int m)
{
    static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    return juce::String (names[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1);
}

inline int midiPitchClass (int m) { return ((m % 12) + 12) % 12; }

inline juce::Colour noteColour (double midiPitch)
{
    // hue from pitch class, slightly brighter for higher notes
    int pc = (int) std::round (midiPitch);
    const float hue = (float) (midiPitchClass (pc)) / 12.0f;
    return juce::Colour::fromHSV (hue, 0.55f, 0.82f, 1.0f);
}

inline bool isBlackKey (int midi)
{
    switch (midiPitchClass (midi)) { case 1: case 3: case 6: case 8: case 10: return true; default: return false; }
}

inline double midiToHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }
inline double hzToMidi (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }

} // namespace vpe
