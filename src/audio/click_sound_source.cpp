/*
 * src/audio/click_sound_source.cpp
 *
 * Each instance subscribes to the global input service and owns an audio
 * thread that is woken by an event the moment a mouse button goes down.
 *
 * Restart semantics: a new click restarts the sound from the beginning
 * (the old playback is abandoned, never layered).  Audio is pushed in 5 ms
 * chunks, at most ~15 ms ahead of real time, so an abandoned clip can only
 * have a few milliseconds queued - and OBS overwrites queued samples that the
 * new clip's timestamps overlap.
 *
 * Thread ownership:
 *   Audio thread : run(), pushChunk()
 *   UI thread    : update()  (settings guarded by _mtx)
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <obs-module.h>
#include <util/base.h>
#include <util/bmem.h>
#include <util/platform.h> /* os_gettime_ns */

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "click_sound_source.h"
#include "../input/input_service.h"
#include "../util/text_util.h"

namespace {

constexpr uint64_t LEAD_NS      = 15ull * 1000000ull;  /* queue at most 15 ms ahead */
constexpr uint32_t CHUNK_MS     = 5;
constexpr size_t   MAX_WAV_BYTES = 32u * 1024u * 1024u;
constexpr double   MAX_CLIP_SEC = 10.0;

struct Clip {
    std::vector<float> samples; /* interleaved */
    uint32_t rate = 44100;
    uint32_t channels = 1;
    size_t frames() const { return channels ? samples.size() / channels : 0; }
};

inline uint16_t le16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t le32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

/* Parse a WAV held in memory.  (Files are read with Win32 APIs: a FILE* from
 * obs.dll's C runtime must never be used with this module's own CRT.) */
bool parseWav(const std::vector<uint8_t> &file, Clip &out) {
    if (file.size() < 12 || std::memcmp(file.data(), "RIFF", 4) || std::memcmp(file.data() + 8, "WAVE", 4))
        return false;

    uint16_t tag = 0, ch = 0, bits = 0;
    uint32_t rate = 0;
    bool haveFmt = false, haveData = false;
    const uint8_t *data = nullptr;
    size_t dataSize = 0;

    size_t pos = 12;
    while (pos + 8 <= file.size()) {
        const uint8_t *c = &file[pos];
        const size_t sz = le32(c + 4);
        const size_t body = pos + 8;
        if (!std::memcmp(c, "fmt ", 4)) {
            if (sz < 16 || sz > 1024 || body + sz > file.size())
                return false;
            const uint8_t *b = &file[body];
            tag = le16(b);
            ch = le16(b + 2);
            rate = le32(b + 4);
            bits = le16(b + 14);
            if (tag == 0xFFFE && sz >= 26)
                tag = le16(b + 24); /* WAVE_FORMAT_EXTENSIBLE sub-format */
            haveFmt = true;
        } else if (!std::memcmp(c, "data", 4)) {
            data = &file[body];
            dataSize = std::min(sz, file.size() - body); /* tolerate truncated files */
            haveData = true;
            break;
        }
        pos = body + sz + (sz & 1); /* RIFF chunks are padded to even sizes */
    }

    if (!haveFmt || !haveData || rate == 0 || ch < 1 || ch > 2)
        return false;

    const bool isFloat = (tag == 3 && bits == 32);
    const bool isPcm = (tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32));
    if (!isFloat && !isPcm)
        return false;

    const size_t bytes = bits / 8u;
    size_t frames = dataSize / (bytes * ch);
    frames = std::min(frames, static_cast<size_t>(MAX_CLIP_SEC * rate));
    out.samples.assign(frames * ch, 0.0f);
    out.rate = rate;
    out.channels = ch;

    for (size_t i = 0; i < frames * ch; ++i) {
        const uint8_t *p = data + i * bytes;
        float v = 0.0f;
        if (isFloat) {
            float tmp;
            std::memcpy(&tmp, p, 4);
            v = tmp;
        } else if (bits == 8) {
            v = (static_cast<int>(p[0]) - 128) / 128.0f;
        } else if (bits == 16) {
            v = static_cast<int16_t>(le16(p)) / 32768.0f;
        } else if (bits == 24) {
            int32_t s24 = (p[0] << 8) | (p[1] << 16) | (static_cast<int32_t>(p[2]) << 24);
            v = static_cast<float>(s24 >> 8) / 8388608.0f;
        } else {
            v = static_cast<int32_t>(le32(p)) / 2147483648.0f;
        }
        out.samples[i] = std::max(-1.0f, std::min(1.0f, v));
    }
    return !out.samples.empty();
}

/* Read a whole file (UTF-8 path) with Win32 APIs. */
bool readFileBytes(const std::string &utf8Path, std::vector<uint8_t> &out) {
    const std::wstring w = mhUtf8ToWide(utf8Path);
    if (w.empty())
        return false;
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size;
    bool ok = false;
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && static_cast<uint64_t>(size.QuadPart) <= MAX_WAV_BYTES) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size();
    }
    CloseHandle(h);
    return ok;
}

/* Always-available fallback: a short synthesized "tick". */
std::shared_ptr<const Clip> synthClick() {
    auto c = std::make_shared<Clip>();
    c->rate = 48000;
    c->channels = 1;
    const size_t n = static_cast<size_t>(c->rate * 0.060);
    c->samples.resize(n);
    uint32_t rng = 12345u;
    for (size_t i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(c->rate);
        const float env = std::exp(-t * 90.0f);
        rng = rng * 1664525u + 1013904223u;
        const float noise = (static_cast<float>(rng >> 9) / 4194304.0f - 1.0f) * (t < 0.004f ? 0.5f : 0.0f);
        c->samples[i] = (std::sin(6.2831853f * 1800.0f * t) * 0.6f + noise) * env;
    }
    return c;
}

std::shared_ptr<const Clip> loadClip(const char *userPath) {
    std::string path = userPath ? userPath : "";
    char *def = nullptr;
    if (path.empty()) {
        def = obs_module_file("MouseClickSound.wav");
        if (def)
            path = def;
    }
    std::shared_ptr<const Clip> result;
    if (!path.empty()) {
        std::vector<uint8_t> bytes;
        if (readFileBytes(path, bytes)) {
            auto c = std::make_shared<Clip>();
            if (parseWav(bytes, *c))
                result = c;
            else
                blog(LOG_WARNING, "[mouse-highlight] unsupported WAV (need 8/16/24/32-bit PCM or 32-bit float, mono/stereo): %s",
                     path.c_str());
        } else {
            blog(LOG_WARNING, "[mouse-highlight] cannot read click sound: %s", path.c_str());
        }
    }
    bfree(def);
    return result ? result : synthClick();
}

class ClickSoundSource;
std::mutex s_regMtx;
std::vector<ClickSoundSource *> s_sources;

class ClickSoundSource {
public:
    ClickSoundSource(obs_source_t *src) : _src(src) {
        { std::lock_guard<std::mutex> lk(s_regMtx); s_sources.push_back(this); }
        blog(LOG_DEBUG, "[mouse-highlight] click sound: subscribing");
        _sub = InputService::subscribe(true);
        blog(LOG_DEBUG, "[mouse-highlight] click sound: subscribed (%p)", (void *)_sub);
        if (_sub)
            _thread = std::thread(&ClickSoundSource::run, this);
    }

    ~ClickSoundSource() {
        { std::lock_guard<std::mutex> lk(s_regMtx); s_sources.erase(std::remove(s_sources.begin(), s_sources.end(), this), s_sources.end()); }
        _quit.store(true);
        if (_sub && _sub->wakeEvent)
            SetEvent(static_cast<HANDLE>(_sub->wakeEvent));
        if (_thread.joinable())
            _thread.join();
        InputService::unsubscribe(_sub);
    }

    void update(obs_data_t *s) {
        blog(LOG_DEBUG, "[mouse-highlight] click sound: loading clip");
        auto clip = loadClip(obs_data_get_string(s, "wav_path"));
        blog(LOG_INFO, "[mouse-highlight] click sound ready: %llu frames @ %u Hz, %u ch",
             static_cast<unsigned long long>(clip->frames()), static_cast<unsigned>(clip->rate),
             static_cast<unsigned>(clip->channels));
        std::lock_guard<std::mutex> lk(_mtx);
        _clip = clip;
        _master = obs_data_get_bool(s, "master_sound");
        _left = obs_data_get_bool(s, "left_enabled");
        _right = obs_data_get_bool(s, "right_enabled");
        _middle = obs_data_get_bool(s, "middle_enabled");
        auto vol = [&](const char *k) {
            return static_cast<float>(std::max<int64_t>(0, std::min<int64_t>(100, obs_data_get_int(s, k)))) / 100.0f;
        };
        _vol[0] = vol("left_volume");
        _vol[1] = vol("right_volume");
        _vol[2] = vol("middle_volume");
    }

private:
public:
    /* Settings-window preview: behaves like a click of that button. */
    void preview(int button) {
        _previewBtn.store(button);
        if (_sub && _sub->wakeEvent)
            SetEvent(static_cast<HANDLE>(_sub->wakeEvent));
    }

private:
    void run() {
        HANDLE ev = static_cast<HANDLE>(_sub->wakeEvent);
        std::shared_ptr<const Clip> clip;
        float gain = 1.0f;
        uint64_t t0 = 0;
        size_t sent = 0;
        bool playing = false;
        std::vector<float> buf;

        while (!_quit.load()) {
            WaitForSingleObject(ev, playing ? 2 : 100);
            if (_quit.load())
                break;

            bool trigger = false;
            int btn = 0;
            bool master, l, r, m;
            {
                std::lock_guard<std::mutex> lk(_mtx);
                master = _master; l = _left; r = _right; m = _middle;
            }
            MhEvent e;
            while (_sub->ring.pop(e)) {
                if (!master)
                    continue;
                if (e.type == MhEventType::LButtonDown && l) { trigger = true; btn = 0; }
                else if (e.type == MhEventType::RButtonDown && r) { trigger = true; btn = 1; }
                else if (e.type == MhEventType::MButtonDown && m) { trigger = true; btn = 2; }
            }
            const int pb = _previewBtn.exchange(-1);
            if (pb >= 0 && pb <= 2) { /* preview ignores the per-button enable, honours volume */
                trigger = true;
                btn = pb;
            }

            if (trigger) { /* restart: abandon whatever was playing */
                if (playing)
                    blog(LOG_DEBUG, "[mouse-highlight] click sound: restarted (previous clip abandoned at frame %llu)",
                         static_cast<unsigned long long>(sent));
                std::lock_guard<std::mutex> lk(_mtx);
                clip = _clip;
                gain = _vol[btn];
                t0 = os_gettime_ns();
                sent = 0;
                playing = clip && clip->frames() > 0;
            }
            if (!playing)
                continue;

            const size_t total = clip->frames();
            const size_t chunkFrames = std::max<size_t>(1, static_cast<size_t>(clip->rate) * CHUNK_MS / 1000u);
            const uint64_t now = os_gettime_ns();
            while (playing && !_quit.load()) {
                const uint64_t ts = t0 + static_cast<uint64_t>(sent) * 1000000000ull / clip->rate;
                if (ts > now + LEAD_NS)
                    break;
                const size_t frames = std::min(chunkFrames, total - sent);
                buf.resize(frames * clip->channels);
                const float *src = &clip->samples[sent * clip->channels];
                for (size_t i = 0; i < buf.size(); ++i)
                    buf[i] = src[i] * gain;

                struct obs_source_audio a = {};
                a.data[0] = reinterpret_cast<const uint8_t *>(buf.data());
                a.frames = static_cast<uint32_t>(frames);
                a.speakers = clip->channels == 1 ? SPEAKERS_MONO : SPEAKERS_STEREO;
                a.format = AUDIO_FORMAT_FLOAT;
                a.samples_per_sec = clip->rate;
                a.timestamp = ts;
                obs_source_output_audio(_src, &a);

                sent += frames;
                if (sent >= total) {
                    playing = false;
                    blog(LOG_DEBUG, "[mouse-highlight] click sound: clip finished");
                }
            }
        }
    }

    obs_source_t *_src;
    InputSubscription *_sub = nullptr;
    std::thread _thread;
    std::atomic<bool> _quit{false};

    std::mutex _mtx;
    std::shared_ptr<const Clip> _clip;
    float _vol[3] = {1.0f, 1.0f, 1.0f};
    bool _master = true;
    bool _left = true, _right = true, _middle = true;
    std::atomic<int> _previewBtn{-1};
};

ClickSoundSource *S(void *d) { return static_cast<ClickSoundSource *>(d); }

const char *getName(void *) { return obs_module_text("ClickSoundName"); }

void *create(obs_data_t *settings, obs_source_t *source) {
    auto *c = new ClickSoundSource(source);
    c->update(settings);
    return c;
}
void destroy(void *d) { delete S(d); }
void update(void *d, obs_data_t *s) { S(d)->update(s); }

void getDefaults(obs_data_t *s) { ClickSoundApi::defaults(s); }

obs_properties_t *getProperties(void *) {
    obs_properties_t *p = obs_properties_create();
    obs_properties_add_bool(p, "master_sound", obs_module_text("Prop.sound_master"));
    obs_properties_add_path(p, "wav_path", obs_module_text("Prop.sound_wav_path"), OBS_PATH_FILE,
                            "WAV (*.wav)", nullptr);
    obs_properties_add_bool(p, "left_enabled", obs_module_text("Prop.sound_left"));
    obs_properties_add_int_slider(p, "left_volume", obs_module_text("Prop.sound_left_volume"), 0, 100, 1);
    obs_properties_add_bool(p, "right_enabled", obs_module_text("Prop.sound_right"));
    obs_properties_add_int_slider(p, "right_volume", obs_module_text("Prop.sound_right_volume"), 0, 100, 1);
    obs_properties_add_bool(p, "middle_enabled", obs_module_text("Prop.sound_middle"));
    obs_properties_add_int_slider(p, "middle_volume", obs_module_text("Prop.sound_middle_volume"), 0, 100, 1);
    return p;
}

} // namespace

extern "C" void mh_register_click_sound(void) {
    struct obs_source_info info = {};
    info.id = "mouse_click_sound";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_AUDIO;
    info.get_name = getName;
    info.create = create;
    info.destroy = destroy;
    info.update = update;
    info.get_defaults = getDefaults;
    info.get_properties = getProperties;
    obs_register_source(&info);
}

void ClickSoundApi::defaults(obs_data_t *s) {
    obs_data_set_default_string(s, "wav_path", "");
    obs_data_set_default_bool(s, "master_sound", true);
    obs_data_set_default_bool(s, "left_enabled", true);
    obs_data_set_default_bool(s, "right_enabled", true);
    obs_data_set_default_bool(s, "middle_enabled", true);
    obs_data_set_default_int(s, "left_volume", 100);
    obs_data_set_default_int(s, "right_volume", 100);
    obs_data_set_default_int(s, "middle_volume", 100);
}

void ClickSoundApi::previewAll(int button) {
    std::lock_guard<std::mutex> lk(s_regMtx);
    for (ClickSoundSource *s : s_sources)
        s->preview(button);
}
