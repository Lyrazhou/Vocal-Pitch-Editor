#include "ProjectFile.h"
#include "Version.h"
#include <juce_core/juce_core.h>
#include <cstring>

namespace vpe
{

static const char MAGIC[4] = { 'X', 'X', 'Y', 'P' };

// ------------------------------------------------------------------ crc32
static uint32_t crc32Update (uint32_t crc, const void* data, size_t n)
{
    static uint32_t table[256];
    static bool init = false;
    if (! init)
    {
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    auto* p = (const unsigned char*) data;
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xffu] ^ (crc >> 8);
    return ~crc;
}

// ------------------------------------------------------------------ json helpers
static juce::var getVar (const juce::var& obj, const char* key, const juce::var& def = juce::var())
{
    if (auto* o = obj.getDynamicObject())
    {
        const auto& v = o->getProperty (juce::Identifier (key));
        if (! v.isVoid()) return v;
    }
    return def;
}
static double getNum (const juce::var& obj, const char* key, double def)
{
    const auto v = getVar (obj, key);
    if (v.isDouble() || v.isInt() || v.isInt64()) return (double) v;
    if (v.isString()) return v.toString().getDoubleValue();   // 17-digit form written by num()
    return def;
}
// juce::JSON prints doubles with ~15 digits; 17 significant digits round-trip exactly
static juce::var num (double v) { return juce::String (v, 17); }
static bool getBool (const juce::var& obj, const char* key, bool def)
{
    const auto v = getVar (obj, key);
    return v.isBool() ? (bool) v : def;
}
static juce::String getStr (const juce::var& obj, const char* key)
{
    return getVar (obj, key).toString();
}
static void put (juce::DynamicObject& o, const char* k, const juce::var& v) { o.setProperty (juce::Identifier (k), v); }

// ------------------------------------------------------------------ io helpers
namespace
{
struct PayloadWriter
{
    explicit PayloadWriter (juce::OutputStream& o) : os (o) {}
    template <typename T> bool w (const T& v) { return os.write (&v, sizeof (T)); }
    bool wbytes (const void* p, size_t n) { return os.write (p, n); }
    juce::OutputStream& os;
    bool ok = true;
};

struct PayloadReader
{
    explicit PayloadReader (juce::InputStream& i) : is (i) {}
    template <typename T> T r (bool& ok)
    {
        T v {};
        if (ok && is.read (&v, sizeof (T)) != (int) sizeof (T)) { ok = false; v = T {}; }
        return v;
    }
    bool tag (const char* t, bool& ok)
    {
        char b[4] {};
        if (ok && is.read (b, 4) != 4) { ok = false; return false; }
        return std::memcmp (b, t, 4) == 0;
    }
    juce::InputStream& is;
};

bool allFinite (const float* p, size_t n)
{
    for (size_t i = 0; i < n; ++i) if (! std::isfinite (p[i])) return false;
    return true;
}
} // namespace

// ------------------------------------------------------------------ public
bool isProjectFile (const juce::File& f) { return f.hasFileExtension ("vpe"); }

juce::File autosaveFolder()
{
    auto d = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("XianXiuYin_autosave");
    return d;
}

juce::File autosaveFileFor (const juce::File& projectFile)
{
    const auto name = projectFile.getFileNameWithoutExtension() + ".autosave.vpe";
    if (projectFile != juce::File() && projectFile.getParentDirectory().isDirectory())
        return projectFile.getParentDirectory().getChildFile (name);
    return autosaveFolder().getChildFile (name);
}

bool hasProjectMagic (const juce::File& f)
{
    juce::FileInputStream in (f);
    if (! in.openedOk()) return false;
    char b[5] {};
    return in.read (b, 5) == 5 && std::memcmp (b, MAGIC, 4) == 0;
}

bool saveProjectFile (const juce::File& file, const Project& p, const ProjectViewState& view,
                      const ProjectFileMeta& meta, juce::String& err)
{
    if (p.audio.numSamples <= 0 || p.audio.ch.empty())
    {
        err = juce::String::fromUTF8 ("没有可保存的音频");
        return false;
    }

    // ---- JSON
    auto root = new juce::DynamicObject();
    auto ns = p.snapshot();
    put (*root, "format", "vpe-project");
    put (*root, "formatVersion", VPE_FILE_VERSION);
    put (*root, "app", productNameUtf8() + " (XianXiuYin)");
    put (*root, "appVersion", meta.appVersion.isNotEmpty() ? meta.appVersion : versionString());
    put (*root, "created", (juce::int64) (meta.created.toMilliseconds() > 0 ? meta.created : juce::Time::getCurrentTime()).toMilliseconds());
    put (*root, "saved", (juce::int64) juce::Time::getCurrentTime().toMilliseconds());
    put (*root, "sourcePath", meta.sourcePath);
    put (*root, "title", p.title);
    put (*root, "harvest", meta.harvest);
    put (*root, "nextNoteId", p.peekNextNoteId());

    auto audio = new juce::DynamicObject();
    put (*audio, "sampleRate", p.audio.sampleRate);
    put (*audio, "numSamples", (juce::int64) p.audio.numSamples);
    put (*audio, "numChannels", p.audio.numChannels);
    put (*audio, "embedded", true);
    put (*root, "audio", juce::var (audio));

    auto st = new juce::DynamicObject();
    put (*st, "transitionMs", num (p.transitionMs));
    put (*st, "snap", p.snapEnabled);
    put (*st, "scaleEnabled", p.scale.enabled);
    put (*st, "scaleRoot", p.scale.root);
    put (*st, "scaleType", p.scale.type);
    put (*st, "sensitivity", num (p.detect.sensitivity));
    put (*st, "minNoteMs", num (p.detect.minNoteMs));
    put (*root, "settings", juce::var (st));

    auto vw = new juce::DynamicObject();
    put (*vw, "viewT0", num (view.viewT0));
    put (*vw, "pxPerSec", num (view.pxPerSec));
    put (*vw, "topMidi", view.topMidi);
    put (*vw, "pxPerSemitone", view.pxPerSemitone);
    put (*vw, "playhead", num (view.playhead));
    put (*vw, "loopOn", view.loopOn);
    put (*vw, "loopA", num (view.loopA));
    put (*vw, "loopB", num (view.loopB));
    put (*root, "view", juce::var (vw));

    juce::Array<juce::var> notes;
    notes.ensureStorageAllocated ((int) ns->notes.size());
    for (auto& n : ns->notes)
    {
        auto o = new juce::DynamicObject();
        put (*o, "id", n.id);
        put (*o, "s", num (n.start));
        put (*o, "e", num (n.end));
        put (*o, "o", num (n.origMidi));
        put (*o, "t", num (n.targetMidi));
        put (*o, "v", num ((double) n.vibrato));
        put (*o, "d", num ((double) n.drift));
        put (*o, "sel", n.selected);
        notes.add (juce::var (o));
    }
    put (*root, "notes", juce::var (notes));

    const juce::String jsonStr = juce::JSON::toString (juce::var (root), false);
    const auto jbytes = jsonStr.toRawUTF8();
    const uint32_t jlen = (uint32_t) std::strlen (jbytes);

    // ---- payload (in memory, then gzip)
    juce::MemoryOutputStream payload;
    {
        PayloadWriter w (payload);
        w.wbytes ("JSON", 4);
        w.w (jlen);
        w.wbytes (jbytes, jlen);

        w.wbytes ("AUDO", 4);
        const uint32_t chs = (uint32_t) p.audio.ch.size();
        w.w (chs);
        w.w ((uint64_t) p.audio.numSamples);
        w.w (p.audio.sampleRate);
        const size_t n = (size_t) p.audio.numSamples;
        const bool sameLen = std::all_of (p.audio.ch.begin(), p.audio.ch.end(), [n] (const std::vector<float>& c) { return c.size() == n; });
        if (! sameLen || ! payload.getData())
        {
            err = juce::String::fromUTF8 ("内部音频数据不完整");
            return false;
        }
        if (chs == 1) w.wbytes (p.audio.ch[0].data(), n * sizeof (float));
        else
        {
            std::vector<float> inter ((size_t) chs * n);
            for (size_t i = 0; i < n; ++i)
                for (uint32_t c = 0; c < chs; ++c) inter[i * chs + c] = p.audio.ch[c][i];
            w.wbytes (inter.data(), inter.size() * sizeof (float));
            std::vector<float>().swap (inter);
        }

        w.wbytes ("F0TR", 4);
        const uint32_t frames = (uint32_t) p.track.frameCount();
        w.w (frames);
        w.w (p.track.framePeriod);
        w.w (p.track.sampleRate);
        w.w ((int32_t) p.track.hopSamples);
        w.w ((int32_t) p.track.fftSize);
        if (frames)
        {
            w.wbytes (p.track.f0.data(), frames * sizeof (double));
            std::vector<float> rms = p.track.rms;
            rms.resize (frames, 0.0f);
            w.wbytes (rms.data(), frames * sizeof (float));
        }

        const uint32_t crc = crc32Update (0, payload.getData(), payload.getDataSize());
        w.wbytes ("ENDE", 4);
        w.w (crc);
    }

    // ---- file = magic + version + gzip(payload)
    juce::TemporaryFile tmp (file);
    {
        auto os = std::make_unique<juce::FileOutputStream> (tmp.getFile());
        if (! os->openedOk()) { err = juce::String::fromUTF8 ("无法写入：") + file.getFullPathName(); return false; }
        const uint8_t ver = VPE_FILE_VERSION;
        os->write (MAGIC, 4);
        os->write (&ver, 1);
        {
            // level 3: ~10x faster than the default level 6, file only slightly larger
            juce::GZIPCompressorOutputStream gz (*os, 3, false);
            gz.write (payload.getData(), payload.getDataSize());
            gz.flush();
        }
        os->flush();
        if (os->getStatus().failed()) { err = juce::String::fromUTF8 ("写入失败（磁盘空间不足？）"); return false; }
    }
    if (! tmp.overwriteTargetFileWithTemporary()) { err = juce::String::fromUTF8 ("无法替换文件：") + file.getFullPathName(); return false; }
    return true;
}

bool loadProjectFile (const juce::File& file, Project& p, ProjectViewState& view,
                      ProjectFileMeta& meta, juce::String& err)
{
    juce::FileInputStream raw (file);
    if (! raw.openedOk()) { err = juce::String::fromUTF8 ("无法打开文件"); return false; }
    char magic[5] {};
    if (raw.read (magic, 5) != 5 || std::memcmp (magic, MAGIC, 4) != 0) { err = juce::String::fromUTF8 ("不是弦修音工程文件 (.vpe)"); return false; }
    const int ver = (unsigned char) magic[4];
    if (ver < 1 || ver > VPE_FILE_VERSION)
    {
        err = juce::String::fromUTF8 ("工程文件格式版本 ") + juce::String (ver) + juce::String::fromUTF8 (" 不受此版本支持，请升级弦修音。");
        return false;
    }

    juce::MemoryOutputStream pay;
    {
        juce::GZIPDecompressorInputStream gz (&raw, false, juce::GZIPDecompressorInputStream::zlibFormat, -1);
        if (pay.writeFromInputStream (gz, -1) < 12) { err = juce::String::fromUTF8 ("工程文件不完整（无法解压）"); return false; }
    }
    // trailing "ENDE" + crc32 over everything before it
    const size_t psize = pay.getDataSize();
    {
        const auto* base = (const unsigned char*) pay.getData();
        uint32_t crcStored = 0;
        std::memcpy (&crcStored, base + psize - 4, 4);
        const uint32_t crc = crc32Update (0, base, psize - 8);
        if (std::memcmp (base + psize - 8, "ENDE", 4) != 0 || crc != crcStored)
        {
            err = juce::String::fromUTF8 ("工程文件校验失败（文件已损坏或被截断）");
            return false;
        }
    }
    pay.setPosition (0);
    juce::MemoryInputStream gz (pay.getData(), pay.getDataSize(), false);
    PayloadReader r (gz);
    bool ok = true;

    if (! r.tag ("JSON", ok)) { err = juce::String::fromUTF8 ("工程文件已损坏（缺少数据头）"); return false; }
    const uint32_t jlen = r.r<uint32_t> (ok);
    if (! ok || jlen == 0 || jlen > 64u * 1024u * 1024u) { err = juce::String::fromUTF8 ("工程文件已损坏（元信息长度错误）"); return false; }
    std::vector<char> jbuf (jlen + 1, 0);
    if (gz.read (jbuf.data(), (int) jlen) != (int) jlen) { err = juce::String::fromUTF8 ("工程文件不完整"); return false; }

    juce::var jroot;
    if (juce::JSON::parse (juce::String::fromUTF8 (jbuf.data(), (int) jlen), jroot).failed() || ! jroot.getDynamicObject())
    {
        err = juce::String::fromUTF8 ("工程文件元信息无法解析");
        return false;
    }
    if (getStr (jroot, "format") != "vpe-project") { err = juce::String::fromUTF8 ("不是弦修音工程文件"); return false; }

    // ---- audio
    if (! r.tag ("AUDO", ok)) { err = juce::String::fromUTF8 ("工程文件缺少音频数据"); return false; }
    const uint32_t chs = r.r<uint32_t> (ok);
    const uint64_t n = r.r<uint64_t> (ok);
    const double sr = r.r<double> (ok);
    if (! ok || chs < 1 || chs > 2 || n == 0 || n > (1ull << 34) || sr < 1000.0 || sr > 1000000.0)
    {
        err = juce::String::fromUTF8 ("工程文件音频数据无效");
        return false;
    }

    AudioSourceData a;
    a.sampleRate = sr;
    a.numChannels = (int) chs;
    a.numSamples = (juce::int64) n;
    a.ch.assign (chs, std::vector<float> ((size_t) n, 0.0f));
    {
        std::vector<float> inter;
        float* dst0 = a.ch[0].data();
        if (chs == 1)
        {
            if (gz.read (dst0, (int) (n * sizeof (float))) != (int) (n * sizeof (float))) { err = juce::String::fromUTF8 ("工程文件音频数据不完整"); return false; }
        }
        else
        {
            inter.resize ((size_t) n * chs);
            if (gz.read (inter.data(), (int) (inter.size() * sizeof (float))) != (int) (inter.size() * sizeof (float))) { err = juce::String::fromUTF8 ("工程文件音频数据不完整"); return false; }
            for (size_t i = 0; i < (size_t) n; ++i) { a.ch[0][i] = inter[i * chs]; a.ch[1][i] = inter[i * chs + 1]; }
        }
        for (auto& c : a.ch)
            if (! allFinite (c.data(), c.size())) { err = juce::String::fromUTF8 ("工程文件音频数据损坏"); return false; }
    }

    // ---- pitch track
    F0Track t;
    if (! r.tag ("F0TR", ok)) { err = juce::String::fromUTF8 ("工程文件缺少音高数据"); return false; }
    const uint32_t frames = r.r<uint32_t> (ok);
    t.framePeriod = r.r<double> (ok);
    t.sampleRate = r.r<double> (ok);
    t.hopSamples = (int) r.r<int32_t> (ok);
    t.fftSize = (int) r.r<int32_t> (ok);
    if (! ok || frames > (uint32_t) (n / std::max (1, t.hopSamples) + 16) || t.hopSamples <= 0 || t.fftSize < 64)
    {
        err = juce::String::fromUTF8 ("工程文件音高数据无效");
        return false;
    }
    t.f0.assign (frames, 0.0);
    t.rms.assign (frames, 0.0f);
    if (frames)
    {
        if (gz.read (t.f0.data(), (int) (frames * sizeof (double))) != (int) (frames * sizeof (double))) { err = juce::String::fromUTF8 ("工程文件音高数据不完整"); return false; }
        if (gz.read (t.rms.data(), (int) (frames * sizeof (float))) != (int) (frames * sizeof (float))) { err = juce::String::fromUTF8 ("工程文件音高数据不完整"); return false; }
    }

    // ---- notes & settings
    std::vector<Note> notes;
    {
        auto* arr = getVar (jroot, "notes").getArray();
        if (arr)
        {
            notes.reserve ((size_t) arr->size());
            for (auto& v : *arr)
            {
                Note nt;
                nt.id = (int) getNum (v, "id", 0);
                nt.start = getNum (v, "s", 0.0);
                nt.end = getNum (v, "e", 0.0);
                nt.origMidi = getNum (v, "o", 60.0);
                nt.targetMidi = getNum (v, "t", nt.origMidi);
                nt.vibrato = (float) juce::jlimit (0.0, 2.0, getNum (v, "v", 1.0));
                nt.drift = (float) juce::jlimit (0.0, 1.0, getNum (v, "d", 0.0));
                nt.selected = getBool (v, "sel", false);
                if (! (nt.end > nt.start)) continue;
                nt.start = std::max (0.0, nt.start);
                nt.end = std::min (a.duration(), nt.end);
                notes.push_back (nt);
            }
        }
    }
    const auto st = getVar (jroot, "settings");
    const auto vw = getVar (jroot, "view");

    // ---- commit
    p.audio = std::move (a);
    p.track = std::move (t);
    meta.title = getStr (jroot, "title");
    if (meta.title.isEmpty()) meta.title = file.getFileNameWithoutExtension();
    p.title = meta.title;
    meta.sourcePath = getStr (jroot, "sourcePath");
    p.filePath = meta.sourcePath;
    meta.appVersion = getStr (jroot, "appVersion");
    meta.harvest = getBool (jroot, "harvest", false);
    meta.created = juce::Time ((juce::int64) getNum (jroot, "created", 0.0));
    meta.saved = juce::Time ((juce::int64) getNum (jroot, "saved", 0.0));

    p.transitionMs = juce::jlimit (0.0, 200.0, getNum (st, "transitionMs", 30.0));
    p.snapEnabled = getBool (st, "snap", true);
    p.scale.enabled = getBool (st, "scaleEnabled", false);
    p.scale.root = juce::jlimit (0, 11, (int) getNum (st, "scaleRoot", 0));
    p.scale.type = juce::jlimit (0, (int) ScaleSettings::NumTypes - 1, (int) getNum (st, "scaleType", 0));
    p.detect.sensitivity = (float) juce::jlimit (0.0, 1.0, getNum (st, "sensitivity", 0.5));
    p.detect.minNoteMs = (float) juce::jlimit (10.0, 1000.0, getNum (st, "minNoteMs", 70.0));

    p.restoreNotes (std::move (notes), (int) getNum (jroot, "nextNoteId", 1));

    view.viewT0 = std::max (0.0, getNum (vw, "viewT0", 0.0));
    view.pxPerSec = juce::jlimit (6.0, 5000.0, getNum (vw, "pxPerSec", 180.0));
    view.topMidi = juce::jlimit (12, 127, (int) getNum (vw, "topMidi", 84));
    view.pxPerSemitone = juce::jlimit (4, 80, (int) getNum (vw, "pxPerSemitone", 18));
    view.playhead = juce::jlimit (0.0, p.duration(), getNum (vw, "playhead", 0.0));
    view.loopOn = getBool (vw, "loopOn", false);
    view.loopA = getNum (vw, "loopA", 0.0);
    view.loopB = getNum (vw, "loopB", -1.0);
    return true;
}

} // namespace vpe
