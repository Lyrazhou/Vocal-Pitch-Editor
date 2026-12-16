#include "Mp3Export.h"
#include <cmath>

#if VPE_HAVE_MP3
#include <lame.h>
#endif

namespace vpe
{

namespace
{

// ---- WAV / FLAC through JUCE --------------------------------------------------
class JuceSink : public AudioSink
{
public:
    JuceSink (const juce::File& file, double sr, int ch, juce::String& error)
    {
        if (file.getFileExtension().equalsIgnoreCase (".flac")) fmt = std::make_unique<juce::FlacAudioFormat>();
        else fmt = std::make_unique<juce::WavAudioFormat>();
        stream = std::make_unique<juce::FileOutputStream> (file);
        if (! stream->openedOk()) { error = juce::String::fromUTF8 ("无法创建输出文件"); return; }
        writer.reset (fmt->createWriterFor (stream.release(), sr, (unsigned int) ch, 24, {}, 0));
        if (! writer) error = juce::String::fromUTF8 ("无法创建音频写入器（检查文件名和格式）");
    }

    bool write (const juce::AudioBuffer<float>& b, int n) override
    {
        return writer && writer->writeFromAudioSampleBuffer (b, 0, n);
    }

    bool finish() override { writer.reset(); return true; }

private:
    std::unique_ptr<juce::AudioFormat> fmt;
    std::unique_ptr<juce::FileOutputStream> stream;
    std::unique_ptr<juce::AudioFormatWriter> writer;
};

#if VPE_HAVE_MP3
// ---- MP3 through libmp3lame ---------------------------------------------------
class Mp3Sink : public AudioSink
{
public:
    Mp3Sink (const juce::File& file, double sr, int ch, juce::String& error)
    {
        gfp = lame_init();
        if (! gfp) { error = juce::String::fromUTF8 ("无法初始化 MP3 编码器"); return; }
        lame_set_num_channels (gfp, ch >= 2 ? 2 : 1);
        lame_set_in_samplerate (gfp, (int) std::lround (sr));
        lame_set_brate (gfp, 320);                 // 320 kbps CBR: transparent enough for vocals
        lame_set_quality (gfp, 2);                 // 0 = best, 9 = worst
        lame_set_mode (gfp, ch >= 2 ? JOINT_STEREO : MONO);
        if (lame_init_params (gfp) < 0)
        {
            lame_close (gfp); gfp = nullptr;
            error = juce::String::fromUTF8 ("MP3 编码器参数初始化失败");
            return;
        }
        out = std::make_unique<juce::FileOutputStream> (file);
        if (! out->openedOk()) { lame_close (gfp); gfp = nullptr; error = juce::String::fromUTF8 ("无法创建输出文件"); }
    }

    ~Mp3Sink() override { if (gfp) lame_close (gfp); }

    bool write (const juce::AudioBuffer<float>& b, int n) override
    {
        if (! gfp || ! out) return false;
        const int ch = b.getNumChannels();
        std::vector<float> L ((size_t) n), R ((size_t) n);
        const float* pl = b.getReadPointer (0);
        const float* pr = ch > 1 ? b.getReadPointer (1) : pl;
        for (int i = 0; i < n; ++i) { L[(size_t) i] = pl[i]; R[(size_t) i] = pr[i]; }
        std::vector<unsigned char> mp3 ((size_t) (n * 5 / 4 + 7200));
        const int enc = lame_encode_buffer_ieee_float (gfp, L.data(), R.data(), n, mp3.data(), (int) mp3.size());
        if (enc < 0) return false;
        return enc == 0 || out->write (mp3.data(), (size_t) enc);
    }

    bool finish() override
    {
        if (! gfp || ! out) return false;
        std::vector<unsigned char> mp3 (7200);
        const int enc = lame_encode_flush (gfp, mp3.data(), (int) mp3.size());
        bool ok = enc <= 0 || out->write (mp3.data(), (size_t) enc);
        lame_close (gfp); gfp = nullptr;
        out->flush(); out.reset();
        return ok;
    }

private:
    lame_global_flags* gfp = nullptr;
    std::unique_ptr<juce::FileOutputStream> out;
};
#endif

} // namespace

bool mp3ExportAvailable()
{
#if VPE_HAVE_MP3
    return true;
#else
    return false;
#endif
}

juce::String audioExportFilter()
{
    return mp3ExportAvailable() ? juce::String ("*.wav;*.flac;*.mp3") : juce::String ("*.wav;*.flac");
}

std::unique_ptr<AudioSink> createAudioSink (const juce::File& file, double sampleRate,
                                            int numChannels, juce::String& error)
{
    error.clear();
    const bool mp3 = file.getFileExtension().equalsIgnoreCase (".mp3");
    if (mp3)
    {
#if VPE_HAVE_MP3
        return std::make_unique<Mp3Sink> (file, sampleRate, numChannels, error);
#else
        error = juce::String::fromUTF8 ("此版本未内置 MP3 编码器，请导出 WAV / FLAC");
        return nullptr;
#endif
    }
    return std::make_unique<JuceSink> (file, sampleRate, numChannels, error);
}

} // namespace vpe
