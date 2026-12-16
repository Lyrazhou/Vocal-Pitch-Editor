#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

namespace vpe
{

// Unified output sink: WAV / FLAC via JUCE, MP3 via libmp3lame (when compiled in).
class AudioSink
{
public:
    virtual ~AudioSink() = default;
    virtual bool write (const juce::AudioBuffer<float>& block, int numSamples) = 0;
    virtual bool finish() = 0;               // flush + close
};

bool mp3ExportAvailable();
juce::String audioExportFilter();            // e.g. "*.wav;*.flac;*.mp3"

// Creates a sink for the file's extension; on failure returns nullptr and fills error.
std::unique_ptr<AudioSink> createAudioSink (const juce::File& file, double sampleRate,
                                            int numChannels, juce::String& error);

} // namespace vpe
