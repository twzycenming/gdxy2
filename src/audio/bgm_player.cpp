// bgm_player.cpp
#include "bgm_player.h"
#include <SDL2/SDL.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace bgm {

static Mix_Music* g_music = nullptr;
// 当前 g_music 的 SDL_RWFromConstMem 所引用的压缩音频副本。
// SDL2_mixer 播放 MP3/OGG 时会在音频回调线程里持续读这块内存；调用方
// 传进来的临时 vector（mybuf / mapMusicBuf / battleMusicBuf）随时可能释放或重分配，
// 所以这里必须自己持有一份，直到 Mix_FreeMusic 之后才能释放。
static std::vector<uint8_t> g_rwBuf;

struct LoopCtx {
    const Uint8* pcm = nullptr;
    Uint32       total = 0;
    Uint32       pos   = 0;
};

static SDL_AudioDeviceID   g_dev       = 0;
static Uint8*              g_pcm       = nullptr;
static Uint32              g_pcm_len   = 0;
static LoopCtx             g_ctx;
static std::atomic<bool>   g_playing{false};
static std::mutex          g_mtx;
static std::atomic<bool> g_paused{false};
static std::atomic<int> g_volume{100};

static void audio_callback(void* userdata, Uint8* stream, int len) noexcept
{
    LoopCtx* ctx = static_cast<LoopCtx*>(userdata);
    if (g_paused.load() || !ctx || !ctx->pcm || ctx->total == 0) {
        SDL_memset(stream, 0, len);
        return;
    }
    int vol = g_volume.load();
    if (vol < 0)   vol = 0;
    if (vol > 100) vol = 100;
    int remain = len;
    Uint8* dst = stream;
    while (remain > 0) {
        Uint32 avail = ctx->total - ctx->pos;
        Uint32 take  = (avail > (Uint32)remain) ? (Uint32)remain : avail;
        SDL_memcpy(dst, ctx->pcm + ctx->pos, take);
        ctx->pos = (ctx->pos + take) % ctx->total;
        if (vol < 100) {
            for (Uint32 i = 0; i < take; ++i) {
                int s   = (int)dst[i] - 128;
                int out = 128 + (s * vol) / 100;
                if (out < 0)   out = 0;
                if (out > 255) out = 255;
                dst[i] = (Uint8)out;
            }
        }
        dst    += take;
        remain -= take;
    }
}

void pause()
{
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_music)
    {
        Mix_PauseMusic();
        g_paused.store(true);
        return;
    }
    if (g_dev && !g_paused.load())
    {
        g_paused.store(true);
        SDL_PauseAudioDevice(g_dev, 1);
    }
}

void resume()
{
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_music)
    {
        Mix_ResumeMusic();
        g_paused.store(false);
        return;
    }
    if (g_dev && g_paused.load())
    {
        g_paused.store(false);
        SDL_PauseAudioDevice(g_dev, 0);
    }
}

bool is_paused()
{
    if (g_music)
        return Mix_PausedMusic() != 0;
    return g_paused.load();
}

bool start_loop_from_memory(const uint8_t* data, size_t size)
{
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_dev || g_playing.load()) {
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
        if (g_pcm) { SDL_FreeWAV(g_pcm); g_pcm = nullptr; }
        g_ctx = {};
        g_playing.store(false);
    }
    if (!data || size < 12) {
        fprintf(stderr, "[bgm] 数据为空或太短\n");
        return false;
    }
    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            fprintf(stderr, "[bgm] 初始化音频子系统失败: %s\n", SDL_GetError());
            return false;
        }
    }
    SDL_RWops* rw = SDL_RWFromConstMem(data, (int)size);
    if (!rw) {
        fprintf(stderr, "[bgm] SDL_RWFromConstMem 失败: %s\n", SDL_GetError());
        return false;
    }
    SDL_AudioSpec wav_spec{};
    Uint8* pcm = nullptr;
    Uint32 pcm_len = 0;
    if (!SDL_LoadWAV_RW(rw, /*freesrc=*/1, &wav_spec, &pcm, &pcm_len)) {
        fprintf(stderr, "[bgm] SDL_LoadWAV_RW 失败: %s\n", SDL_GetError());
        return false;
    }
    g_pcm     = pcm;
    g_pcm_len = pcm_len;
    g_ctx.pcm   = pcm;
    g_ctx.total = pcm_len;
    g_ctx.pos   = 0;
    SDL_AudioSpec want = wav_spec;
    want.callback = audio_callback;
    want.userdata = &g_ctx;
    if (want.samples <= 0) want.samples = 4096;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(
        nullptr, 0, &want, nullptr,
        SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
    if (!dev) {
        fprintf(stderr, "[bgm] SDL_OpenAudioDevice 失败: %s\n", SDL_GetError());
        SDL_FreeWAV(g_pcm);
        g_pcm = nullptr;
        g_ctx = {};
        return false;
    }
    g_dev = dev;
    SDL_PauseAudioDevice(dev, 0);
    g_playing.store(true);
    g_paused.store(false);
    g_volume.store(100);
    fprintf(stderr, "[bgm] 循环播放启动: freq=%d, ch=%d, fmt=0x%04X, bytes=%u\n",wav_spec.freq, wav_spec.channels, wav_spec.format, pcm_len);
    return true;
}

bool is_playing()
{
    if (g_music)
    {
        return Mix_PlayingMusic() != 0;
    }
    return g_playing.load() && g_dev != 0;
}

void stop()
{
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_music)
    {
        Mix_HaltMusic();
        Mix_FreeMusic(g_music);
        g_music = nullptr;
    }
    // 必须等 Mix_FreeMusic 之后才能释放 RWops 引用的压缩数据
    g_rwBuf.clear();
    if (g_dev)
    {
        SDL_PauseAudioDevice(g_dev, 1);
        SDL_CloseAudioDevice(g_dev);
        g_dev = 0;
    }
    if (g_pcm)
    {
        SDL_FreeWAV(g_pcm);
        g_pcm = nullptr;
    }
    g_ctx = {};
    g_playing.store(false);
    g_paused.store(false);
}


void set_volume(int volume)
{
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    g_volume.store(volume);
    Mix_VolumeMusic(volume * MIX_MAX_VOLUME / 100);
}

int get_volume()
{
    return g_volume.load();
}

void adjust_volume(int delta)
{
    int v = g_volume.load() + delta;
    if (v < 0)   v = 0;
    if (v > 100) v = 100;
    g_volume.store(v);
    Mix_VolumeMusic(v * MIX_MAX_VOLUME / 100);
}

bool play_mp3_from_memory(const uint8_t* data,size_t size)
{
    if (!data || size == 0)
        return false;

    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_music)
    {
        Mix_HaltMusic();
        Mix_FreeMusic(g_music);
        g_music = nullptr;
    }
    g_rwBuf.clear();

    // 自己拷贝一份：调用方随后清空/析构原 buffer 不会影响正在流式解码的 RWops
    g_rwBuf.assign(data, data + size);
    SDL_RWops* rw = SDL_RWFromConstMem(g_rwBuf.data(), (int)g_rwBuf.size());
    if (!rw)
    {
        printf("SDL_RWFromConstMem失败\n");
        g_rwBuf.clear();
        return false;
    }

    g_music = Mix_LoadMUS_RW(rw, 1);
    if (!g_music)
    {
        printf("Mix_LoadMUS_RW失败: %s\n", Mix_GetError());
        g_rwBuf.clear();
        return false;
    }

    if (Mix_PlayMusic(g_music, -1) == -1)
    {
        printf("Mix_PlayMusic失败: %s\n", Mix_GetError());

        Mix_FreeMusic(g_music);
        g_music = nullptr;
        g_rwBuf.clear();
        return false;
    }

    return true;
}


} // namespace bgm

