#pragma once

#include <cstdint>
#include <cstddef>
#include <SDL2/SDL_mixer.h>

// ==================================================================
//  AudioTrack：基于 SDL2_mixer 的独立音轨（chunk 通道）
//
//  和 BGM 完全对等的控制面：
//    Play / Pause / Resume / Stop / Free / SetVolume / IsPlaying / IsPaused
//
//  为什么用 chunk 通道而不是 Mix_Music：
//    SDL2_mixer 同一时刻只有一个 music 通道，WAV 走 Mix_Music 会把正在播的
//    MP3 BGM 顶掉；chunk 通道则和 music 通道并存，能同时出声，
//    每条音轨还有自己的通道号，暂停/停止/音量互不影响。
//
//  为什么不用 Mix_LoadWAV_RW：
//    本工程现有的 SDL2_mixer.dll 在"WAV 采样率与 mixer 不同"时会走内部重采样，
//    该路径有 bug：8bit/22050 直接卡死，16bit/22050 触发 0xC0000005。
//    所以这里先用 SDL_LoadWAV_RW 解码，再自己转成 mixer 的目标格式
//    （44100/16bit/双声道），最后用 Mix_QuickLoad_RAW 交给通道播放。
// ==================================================================
class AudioTrack
{
public:
    AudioTrack() = default;
    ~AudioTrack();

    // 从内存加载 WAV（RIFF/WAVE），任意采样率/位深/声道都会被转成 mixer 格式
    bool LoadFromMemory(const uint8_t* data, size_t size);
    bool IsLoaded() const { return m_chunk != nullptr; }

    bool Play(int loops = 0);      // loops = -1 表示无限循环
    void Pause();
    void Resume();
    void Stop();                   // 停止但保留已解码数据，可以再 Play
    void Free();                   // 停止并释放 chunk 与 PCM 缓冲

    bool IsPlaying() const;
    bool IsPaused() const;

    void SetVolume(int volume);    // 0~100，播放中调用立即生效
    int  GetVolume() const { return m_volume; }

    int  Channel() const { return m_channel; }

private:
    AudioTrack(const AudioTrack&) = delete;
    AudioTrack& operator=(const AudioTrack&) = delete;

    Mix_Chunk* m_chunk   = nullptr;
    Uint8*     m_raw     = nullptr;   // 自己转好的 PCM，Mix_QuickLoad_RAW 不负责释放
    int        m_channel = -1;
    int        m_volume  = 100;
};
