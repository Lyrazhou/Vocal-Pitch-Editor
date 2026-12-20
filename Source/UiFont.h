#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace vpe
{

// One typeface with CJK coverage for the whole UI.
// v261218A drew button text with juce::Font(size), i.e. the JUCE default sans
// typeface; on Windows the fallback lookup for the second button label
// ("停止" after "播放") failed, leaving boxes / garbage glyphs.
namespace fontdetail
{
    inline juce::String& chosenName() { static juce::String n; return n; }
}

inline void initUiFonts()
{
    const auto names = juce::Font::findAllTypefaceNames();
    for (auto* cand : { "Microsoft YaHei UI", "Microsoft YaHei", "Noto Sans CJK SC", "Noto Sans SC", "Source Han Sans SC",
                        "WenQuanYi Zen Hei", "PingFang SC", "Hiragino Sans GB", "Heiti SC", "DengXian", "SimHei", "SimSun" })
    {
        if (names.contains (cand)) { fontdetail::chosenName() = cand; break; }
    }
    if (fontdetail::chosenName().isNotEmpty())
    {
        juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypefaceName (fontdetail::chosenName());
        juce::Font::setFallbackFontName (fontdetail::chosenName());   // glyphs missing from other faces (▶, ■, ...)
    }
}

inline juce::Font uiFont (float size, bool bold = false)
{
    const auto& n = fontdetail::chosenName();
    if (n.isNotEmpty()) return juce::Font (n, size, bold ? juce::Font::bold : juce::Font::plain);
    return juce::Font (size, bold ? juce::Font::bold : juce::Font::plain);
}

} // namespace vpe
