#pragma once
#include <juce_core/juce_core.h>

// Release version scheme: release date (YYMMDD) + letter for the Nth release of that day.
// 2026-12-18, first release of the day -> v261218A
// 2026-12-20, first release of the day -> v261220A
// 2026-12-22, first release of the day -> v261222A  (open-dialog filter, close dialog 不保存/取消)
#ifndef VPE_VERSION_STRING
 #define VPE_VERSION_STRING "v261222A"
#endif

namespace vpe
{
inline juce::String productNameUtf8() { return juce::String::fromUTF8 ("弦修音"); }
inline juce::String englishName()     { return "XianXiuYin"; }
inline juce::String versionString()   { return VPE_VERSION_STRING; }
inline juce::String titleWithVersion() { return productNameUtf8() + juce::String::fromUTF8 (" ") + versionString(); }
}
