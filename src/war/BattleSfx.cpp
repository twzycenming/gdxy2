#include "BattleSfx.h"
#include "AudioTrack.h"
#include "utils.hpp"

#include <SDL2/SDL_mixer.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <windows.h>


// ----------------------------------------------------------------
//  缓存：一条 wav 只解码一次；超过上限就释放最早那条
// ----------------------------------------------------------------
struct SfxEntry
{
    std::string              path;
    AudioTrack*              track = nullptr;
    unsigned long long       stamp = 0;
};

static std::vector<SfxEntry> s_cache;
static unsigned long long    s_stamp   = 0;
static bool                  s_enabled = true;
static const size_t          kCacheMax = 96;

static bool FileExists(const char* p)
{
    DWORD a = GetFileAttributesA(p);
    return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static std::vector<unsigned char> ReadAll(const char* p)
{
    std::vector<unsigned char> out;
    FILE* f = fopen(p, "rb");
    if (!f) return out;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz > 0)
    {
        out.resize((size_t)sz);
        if (fread(&out[0], 1, (size_t)sz, f) != (size_t)sz) out.clear();
    }
    fclose(f);
    return out;
}

static AudioTrack* GetTrack(const std::string& path)
{
    for (size_t i = 0; i < s_cache.size(); ++i)
        if (s_cache[i].path == path)
        {
            s_cache[i].stamp = ++s_stamp;
            return s_cache[i].track;
        }

    if (s_cache.size() >= kCacheMax)
    {
        // 淘汰最久未用的一条
        size_t worst = 0;
        for (size_t i = 1; i < s_cache.size(); ++i)
            if (s_cache[i].stamp < s_cache[worst].stamp) worst = i;
        if (s_cache[worst].track) { s_cache[worst].track->Free(); delete s_cache[worst].track; }
        s_cache[worst] = s_cache.back();
        s_cache.pop_back();
    }

    std::vector<unsigned char> data = ReadAll(path.c_str());
    if (data.empty()) return nullptr;

    AudioTrack* t = new AudioTrack();
    if (!t->LoadFromMemory(&data[0], data.size()))
    {
        delete t;
        return nullptr;
    }

    SfxEntry e;
    e.path  = path;
    e.track = t;
    e.stamp = ++s_stamp;
    s_cache.push_back(e);
    return t;
}

static void PlayFile(const std::string& path)
{
    if (!s_enabled || path.empty()) return;
    AudioTrack* t = GetTrack(path);
    if (!t) return;
    t->Stop();
    t->Play(0);
}

namespace BattleSfx
{
    void PlayChar(int shape, const char* act)
    {
        if (!s_enabled || shape <= 0 || !act || !act[0]) return;

        char rel[128];
        snprintf(rel, sizeof(rel), "%s/char/%04d/%s.wav", ResDataPath("sound").c_str(), shape, act);
        if (!FileExists(rel)) return;      // 该外形没有这个动作音效（如 2098 没有 die.wav）
        PlayFile(rel);
        Log("[SFX] %s\n", rel);
    }

    void PlayEffect(int id)
    {
        if (!s_enabled || id <= 0) return;

        char rel[128];
        snprintf(rel, sizeof(rel), "%s/effect/%04d.wav", ResDataPath("sound").c_str(), id);
        if (!FileExists(rel)) return;
        PlayFile(rel);
        Log("[SFX] effect %d\n", id);
    }

    void PlayMagic(int id)
    {
        if (!s_enabled || id <= 0) return;

        char rel[160];
        snprintf(rel, sizeof(rel), "%s/magic/%04d.wav", ResDataPath("sound").c_str(), id);
        if (FileExists(rel)) { PlayFile(rel); Log("[SFX] magic %d\n", id); return; }

        snprintf(rel, sizeof(rel), "%s/effect/%04d.wav", ResDataPath("sound").c_str(), id);
        if (FileExists(rel)) { PlayFile(rel); Log("[SFX] effect %d\n", id); return; }

        Log("[SFX] 技能音效缺失 %d（sound/magic 与 sound/effect 都没有）\n", id);
    }

    void PlayAddon(const char* name)
    {
        if (!s_enabled || !name || !name[0]) return;

        char rel[192];
        snprintf(rel, sizeof(rel), "%s/addon/%s.wav", ResDataPath("sound").c_str(), name);
        if (!FileExists(rel)) return;      // 该动画没有自带音效
        PlayFile(rel);
        Log("[SFX] addon %s\n", name);
    }

    void Clear()
    {
        for (size_t i = 0; i < s_cache.size(); ++i)
            if (s_cache[i].track) { s_cache[i].track->Free(); delete s_cache[i].track; }
        s_cache.clear();
    }

    void SetEnabled(bool on) { s_enabled = on; }
    bool Enabled()           { return s_enabled; }
}
