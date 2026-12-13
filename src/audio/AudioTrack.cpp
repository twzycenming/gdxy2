#include "AudioTrack.h"
#include "audio/GsmWav.h"      // GSM 6.10 软件解码（三端通用，不再依赖 Windows ACM）
#if defined(_WIN32)
#  include <windows.h>
#  include <mmsystem.h>
#  include <mmreg.h>
#  include <msacm.h>
#endif
#include <vector>
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// 安卓侧 stderr 被 utils.cpp 重定向进 debug.txt.raw（全缓冲，看不出实时），
// 音频解码这类要现场验证的日志直接再打一份到 logcat（tag 与 Log() 一致）。
#if defined(GDXY2_ANDROID) && !defined(GDXY2_IOS)
#  include <android/log.h>
#  define ATR_LOG(...) __android_log_print(ANDROID_LOG_INFO, "gdxy2log", __VA_ARGS__)
#else
#  define ATR_LOG(...) ((void)0)
#endif

// ---------------------------------------------------------------
// mixer ״̬��chunk ͨ������ Mix_OpenAudio �Ѿ����豸
// ---------------------------------------------------------------
// ---------------------------------------------------------------
//  GSM 6.10（WAVE_FORMAT_GSM610）等非 PCM 的 wav：
//  SDL_LoadWAV_RW 只认 PCM/ADPCM，解不了老客户端压过的战斗音效，
//  这里用系统 ACM（Microsoft GSM 6.10 Audio CODEC）解成 PCM16。
//  ACM 是 Windows 专有 → 只在 _WIN32 下存在；安卓/iOS 侧由
//  AudioTrack::LoadFromMemory 里的一句 if 直接跳过（见该函数）。
// ---------------------------------------------------------------
#if defined(_WIN32)
static bool DecodeAcmToPcm(const uint8_t* data, size_t size,
                           SDL_AudioSpec& outSpec, uint8_t** outPcm, Uint32* outLen)
{
    if (!data || size < 12) return false;
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) return false;

    const uint8_t* fmtChunk  = nullptr;
    size_t         fmtLen    = 0;
    const uint8_t* dataChunk = nullptr;
    size_t         dataLen   = 0;

    size_t off = 12;
    while (off + 8 <= size)
    {
        const uint8_t* id   = data + off;
        uint32_t       len  = *(const uint32_t*)(data + off + 4);
        const uint8_t* body = data + off + 8;
        if (off + 8 + (size_t)len > size) len = (uint32_t)(size - (off + 8));

        if (memcmp(id, "fmt ", 4) == 0) { fmtChunk = body; fmtLen = len; }
        else if (memcmp(id, "data", 4) == 0) { dataChunk = body; dataLen = len; }

        off += 8 + (size_t)len + (len & 1);
    }
    if (!fmtChunk || fmtLen < sizeof(WAVEFORMATEX) || !dataChunk || dataLen == 0) return false;

    const WAVEFORMATEX* src = (const WAVEFORMATEX*)fmtChunk;
    if (src->wFormatTag == WAVE_FORMAT_PCM) return false;      // PCM 交给 SDL
    if (src->nChannels == 0 || src->nSamplesPerSec == 0) return false;

    WAVEFORMATEX dst;
    memset(&dst, 0, sizeof(dst));
    dst.wFormatTag      = WAVE_FORMAT_PCM;
    dst.nChannels       = src->nChannels;
    dst.nSamplesPerSec  = src->nSamplesPerSec;
    dst.wBitsPerSample  = 16;
    dst.nBlockAlign     = (WORD)(dst.nChannels * 2);
    dst.nAvgBytesPerSec = dst.nSamplesPerSec * dst.nBlockAlign;

    HACMSTREAM hs = nullptr;
    if (acmStreamOpen(&hs, nullptr, (LPWAVEFORMATEX)src, &dst, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME) != 0)
    {
        fprintf(stderr, "[AudioTrack] ACM 打不开 GSM 流（系统没有 GSM 6.10 编码器）\n");
        return false;
    }

    DWORD dstBytes = 0;
    if (acmStreamSize(hs, (DWORD)dataLen, &dstBytes, 0) != 0 || dstBytes == 0)
    {
        acmStreamClose(hs, 0);
        return false;
    }
    dstBytes += dst.nBlockAlign * 4;      // 多留几帧，避免块对齐截断

    uint8_t* buf = (uint8_t*)malloc(dstBytes);
    if (!buf) { acmStreamClose(hs, 0); return false; }

    ACMSTREAMHEADER h;
    memset(&h, 0, sizeof(h));
    h.cbStruct    = sizeof(h);
    h.pbSrc       = (LPBYTE)dataChunk;
    h.cbSrcLength = (DWORD)dataLen;
    h.pbDst       = buf;
    h.cbDstLength = dstBytes;

    if (acmStreamPrepareHeader(hs, &h, 0) != 0)
    {
        free(buf); acmStreamClose(hs, 0); return false;
    }

    MMRESULT mr = acmStreamConvert(hs, &h, 0);
    acmStreamUnprepareHeader(hs, &h, 0);
    acmStreamClose(hs, 0);

    if (mr != 0 || h.cbDstLengthUsed == 0)
    {
        free(buf);
        return false;
    }

    outSpec.freq     = (int)dst.nSamplesPerSec;
    outSpec.format   = AUDIO_S16LSB;
    outSpec.channels = (Uint8)dst.nChannels;
    outSpec.silence  = 0;
    outSpec.samples  = 0;

    *outPcm = buf;
    *outLen = h.cbDstLengthUsed;
    return true;
}
#endif  // _WIN32  (DecodeAcmToPcm)

// ---------------------------------------------------------------
//  直接解 RIFF/WAVE 里的 PCM / IEEE float（不复制 PCM，只给指针）
//  目的：角色音效是 48kHz / 32bit float / 双声道，走 SDL_LoadWAV_RW 时
//  偶发解析失败（2.5MB 级的包更明显），而且要多占一份整块内存。
//  GSM / ADPCM 这些压缩格式一律返回 false，交给 SDL / ACM。
// ---------------------------------------------------------------
static bool DecodeWavPcmSimple(const uint8_t* data, size_t size,
                               SDL_AudioSpec& spec, Uint8** outPcm, Uint32* outLen)
{
    if (!data || size < 44) return false;
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) return false;

    uint16_t tag = 0, chans = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* pcm = nullptr;
    uint32_t pcmLen = 0;
    bool haveFmt = false;

    size_t pos = 12;
    while (pos + 8 <= size)
    {
        const uint8_t* id   = data + pos;
        uint32_t       sz   = 0;
        memcpy(&sz, data + pos + 4, 4);
        const uint8_t* body = data + pos + 8;
        if (sz > size - pos - 8) sz = (uint32_t)(size - pos - 8);   // 截断保护

        if (memcmp(id, "fmt ", 4) == 0 && sz >= 16)
        {
            memcpy(&tag,   body + 0,  2);
            memcpy(&chans, body + 2,  2);
            memcpy(&rate,  body + 4,  4);
            memcpy(&bits,  body + 14, 2);
            // WAVE_FORMAT_EXTENSIBLE：真正的编码看 SubFormat GUID 头两字节
            if (tag == 0xFFFE && sz >= 40) memcpy(&tag, body + 24, 2);
            haveFmt = true;
        }
        else if (memcmp(id, "data", 4) == 0)
        {
            pcm    = body;
            pcmLen = sz;
            if (haveFmt) break;
        }
        pos += 8 + (size_t)sz + (sz & 1);
    }

    if (!haveFmt || !pcm || pcmLen == 0) return false;
    if (chans == 0 || chans > 8 || rate == 0) return false;

    Uint16 fmt = 0;
    switch (tag)
    {
        case 1:                                  // PCM
            if      (bits == 8)  fmt = AUDIO_U8;
            else if (bits == 16) fmt = AUDIO_S16LSB;
            else if (bits == 32) fmt = AUDIO_S32LSB;
            else return false;
            break;
        case 3:                                  // IEEE float
            if (bits == 32) fmt = AUDIO_F32LSB;
            else return false;
            break;
        default:
            return false;                        // GSM / ADPCM 交给下面
    }

    spec.freq     = (int)rate;
    spec.format   = fmt;
    spec.channels = (Uint8)chans;
    spec.silence  = 0;
    spec.samples  = 0;
    *outPcm = (Uint8*)pcm;
    *outLen = pcmLen;
    return true;
}

static bool EnsureMixerReady(int& outFreq, Uint16& outFmt, int& outChans)
{
    static bool   s_ready = false;
    static int    s_freq  = 0;
    static Uint16 s_fmt   = 0;
    static int    s_chans = 0;

    if (!s_ready) {
        if (Mix_QuerySpec(&s_freq, &s_fmt, &s_chans) == 0) {
            fprintf(stderr, "[AudioTrack] mixer 未初始化: Mix_OpenAudio 未设置或失败，本音轨不播\n");
            return false;
        }
        Mix_AllocateChannels(MIX_CHANNELS * 2);   // Ĭ�� 8 �������� 16 ��
        fprintf(stderr, "[AudioTrack] mixer 就绪: freq=%d, ch=%d, fmt=0x%04X, 通道数=%d\n",
                s_freq, s_chans, (unsigned)s_fmt, MIX_CHANNELS * 2);
        s_ready = true;
    }
    outFreq  = s_freq;
    outFmt   = s_fmt;
    outChans = s_chans;
    return true;
}

// ---------------------------------------------------------------
// ������ PCM ת��˫���� / S16LE / ָ��������
// �����»��峤�ȣ��ֽڣ��������ɵ��÷� free��ʧ�ܷ��� 0
// ---------------------------------------------------------------
static Uint32 ConvertToMixerFormat(const SDL_AudioSpec& src,
                                   const Uint8* srcPcm, Uint32 srcLen,
                                   int dstFreq, int dstCh, Uint8** outBuf)
{
    *outBuf = nullptr;
    if (!srcPcm || srcLen == 0 || src.channels <= 0 || src.freq <= 0) return 0;

    int  srcBits        = (int)SDL_AUDIO_BITSIZE(src.format);
    bool srcIsFloat     = (src.format == AUDIO_F32 || src.format == AUDIO_F32LSB || src.format == AUDIO_F32MSB);
    int  bytesPerSample = srcBits / 8;
    if (bytesPerSample <= 0) return 0;

    size_t nSrcSamples = (size_t)srcLen / ((size_t)bytesPerSample * (size_t)src.channels);
    if (nSrcSamples == 0) return 0;

    double ratio       = (double)dstFreq / (double)src.freq;
    size_t nDstSamples = (size_t)((double)nSrcSamples * ratio) + 1;
    size_t outLen      = nDstSamples * (size_t)dstCh * 2;

    Uint8* out = (Uint8*)malloc(outLen);
    if (!out) return 0;

    // ȡ�� 0 �������� idx ����������һ���� [-1,1]
    auto readSample = [&](size_t idx) -> double {
        if (idx >= nSrcSamples) idx = nSrcSamples - 1;
        const Uint8* p = srcPcm + idx * (size_t)bytesPerSample * (size_t)src.channels;
        double v = 0.0;
        switch (bytesPerSample) {
            case 1: {                     // AUDIO_U8 / AUDIO_S8
                unsigned char b;
                memcpy(&b, p, 1);
                v = ((double)b - 128.0) / 128.0;
                break;
            }
            case 2: {                     // AUDIO_S16
                int16_t s;
                memcpy(&s, p, 2);
                v = (double)s / 32768.0;
                break;
            }
            case 4: {
                if (srcIsFloat) {
                    float f; memcpy(&f, p, 4); v = (double)f;
                } else {
                    int32_t s;
                    memcpy(&s, p, 4);
                    v = (double)s / 2147483648.0;
                }
                break;
            }
            default:
                break;
        }
        return v;
    };

    for (size_t i = 0; i < nDstSamples; ++i) {
        double srcPos = (double)i / ratio;
        size_t i0     = (size_t)srcPos;
        double frac   = srcPos - (double)i0;
        double v      = readSample(i0) * (1.0 - frac) + readSample(i0 + 1) * frac;
        int32_t s     = (int32_t)(v * 32767.0);
        if (s > 32767)  s = 32767;
        if (s < -32768) s = -32768;
        int16_t sv = (int16_t)s;
        for (int c = 0; c < dstCh; ++c) {
            size_t off = i * (size_t)dstCh * 2 + (size_t)c * 2;
            memcpy(out + off, &sv, 2);
        }
    }
    *outBuf = out;
    return (Uint32)outLen;
}

AudioTrack::~AudioTrack()
{
    Free();
}

bool AudioTrack::LoadFromMemory(const uint8_t* data, size_t size)
{
    if (!data || size < 12) return false;

    int    mixFreq  = 0;
    int    mixChans = 0;
    Uint16 mixFmt   = 0;
    if (!EnsureMixerReady(mixFreq, mixFmt, mixChans)) return false;
    if (mixFmt != AUDIO_S16LSB) {
        fprintf(stderr, "[AudioTrack] mixer 输出格式 0x%04X 不是 S16LE，暂不支持\n", (unsigned)mixFmt);
        return false;
    }

    SDL_AudioSpec src{};
    Uint8* srcPcm  = nullptr;
    Uint32 srcLen  = 0;
    bool   borrowed = false;   // srcPcm 指向 data 内部时不能 SDL_FreeWAV
    bool   acmPcm   = false;
    bool   gsmPcm   = false;   // 自己 malloc 的 GSM 解码结果

    // 先自己解一次 RIFF（PCM / IEEE float）：省掉 SDL_LoadWAV_RW 的整块拷贝，
    // 也避开它在大文件（2.5MB / 48k / 32f）上偶发的解析失败
    if (DecodeWavPcmSimple(data, size, src, &srcPcm, &srcLen)) {
        borrowed = true;
        fprintf(stderr, "[AudioTrack] 直接解 RIFF: %d Hz, %d 声道, fmt=0x%04X, %u bytes\n",
                src.freq, src.channels, (unsigned)src.format, (unsigned)srcLen);
    } else if (gsmwav::IsGsmWav(data, size)) {
        // ---- GSM 6.10（fmt tag 0x0031）----
        //   老客户端的音效绝大多数是这个格式（2318/2369 个）。
        //   以前 PC 走 Windows ACM（msgsm32.acm），安卓/iOS 没有 ACM 就只能放弃 ——
        //   所以手机上"只有音乐、没有音效"。这里用编进程序的 GSM 06.10 解码器，
        //   三端口径一致（与 ACM 逐样点一致），也不再依赖系统装没装 GSM 编码器。
        static int s_rateOverride = -1;
        if (s_rateOverride < 0) {
            const char* e = getenv("GDXY2_GSM_RATE");     // 自检口子：A/B 调音高用
            s_rateOverride = (e && *e) ? atoi(e) : 0;
        }
        gsmwav::Result gr;
        if (!gsmwav::Decode(data, size, &gr, s_rateOverride) || gr.pcm.empty()) {
            fprintf(stderr, "[AudioTrack] GSM 6.10 解码失败（%zu 字节）\n", size);
            ATR_LOG("[AudioTrack] GSM 6.10 解码失败（%zu 字节）", size);
            return false;
        }
        src.freq     = gr.rate;
        src.format   = AUDIO_S16LSB;
        src.channels = (Uint8)gr.channels;
        src.silence  = 0;
        src.samples  = 0;
        srcLen = (Uint32)gr.pcm.size();
        srcPcm = (Uint8*)malloc(srcLen);
        if (!srcPcm) return false;
        memcpy(srcPcm, gr.pcm.data(), srcLen);
        gsmPcm = true;
        fprintf(stderr, "[AudioTrack] GSM 6.10 解码: %d 帧 -> %d Hz, %u bytes (%.2f 秒)\n",
                gr.frames, gr.rate, (unsigned)srcLen,
                (double)srcLen / (double)(gr.rate * gr.channels * 2));
        ATR_LOG("[AudioTrack] GSM 6.10 解码: %d 帧 -> %d Hz, %u bytes (%.2f 秒)",
                gr.frames, gr.rate, (unsigned)srcLen,
                (double)srcLen / (double)(gr.rate * gr.channels * 2));
    } else {
        SDL_RWops* rw = SDL_RWFromConstMem(data, (int)size);
        if (!rw) {
            fprintf(stderr, "[AudioTrack] SDL_RWFromConstMem 失败: %s\n", SDL_GetError());
            return false;
        }
        if (!SDL_LoadWAV_RW(rw, /*freesrc=*/1, &src, &srcPcm, &srcLen)) {
#if defined(_WIN32)
            // 老客户端的战斗音效是 GSM 6.10 压缩的，SDL 解不了 → 走 ACM
            if (!DecodeAcmToPcm(data, size, src, &srcPcm, &srcLen)) {
                fprintf(stderr, "[AudioTrack] SDL_LoadWAV_RW / ACM 都无法解码\n");
                return false;
            }
            acmPcm = true;
            fprintf(stderr, "[AudioTrack] GSM->PCM: %d Hz, %d 声道, %u bytes\n",
                    src.freq, src.channels, (unsigned)srcLen);
#else
            // 安卓 / iOS：没有 Windows ACM，GSM 6.10 这类压缩 wav 放不了就当场返回。
            // 直接放弃这一条音轨，不弹窗、不崩溃、不重试 —— 游戏其余部分照常跑。
            fprintf(stderr, "[AudioTrack] 非 PCM wav（如 GSM 6.10）本平台不支持，已跳过\n");
            return false;
#endif
        }
    }
    fprintf(stderr, "[AudioTrack] WAV 源: %d Hz, %d 声道, fmt=0x%04X, %u bytes\n",
            src.freq, src.channels, (unsigned)src.format, (unsigned)srcLen);

    Uint8*  raw    = nullptr;
    Uint32  rawLen = 0;
    if (src.freq == mixFreq && src.channels == mixChans && src.format == mixFmt) {
        rawLen = srcLen;
        raw    = (Uint8*)malloc(rawLen);
        if (raw) memcpy(raw, srcPcm, rawLen);
    } else {
        rawLen = ConvertToMixerFormat(src, srcPcm, srcLen, mixFreq, mixChans, &raw);
    }
    if (acmPcm || gsmPcm) free(srcPcm); else if (!borrowed) SDL_FreeWAV(srcPcm);

    if (!raw || rawLen == 0) {
        fprintf(stderr, "[AudioTrack] PCM 转换失败\n");
        if (raw) free(raw);
        return false;
    }

    Mix_Chunk* ck = Mix_QuickLoad_RAW(raw, rawLen);
    if (!ck) {
        fprintf(stderr, "[AudioTrack] Mix_QuickLoad_RAW 失败: %s\n", Mix_GetError());
        free(raw);
        return false;
    }

    Stop();
    if (m_chunk) Mix_FreeChunk(m_chunk);
    if (m_raw)   free(m_raw);
    m_chunk = ck;
    m_raw   = raw;
    Mix_VolumeChunk(m_chunk, m_volume * MIX_MAX_VOLUME / 100);

    fprintf(stderr, "[AudioTrack] 加载成功: 源 %zu bytes -> mixer %u bytes (%.2f 秒)\n",
            size, (unsigned)rawLen,
            (double)rawLen / (double)(mixFreq * mixChans * 2));
    ATR_LOG("[AudioTrack] 加载成功: 源 %zu bytes -> mixer %u bytes (%.2f 秒)",
            size, (unsigned)rawLen,
            (double)rawLen / (double)(mixFreq * mixChans * 2));
    return true;
}

bool AudioTrack::Play(int loops)
{
    if (!m_chunk) return false;
    Stop();                                  // ����ͬһ���������·
    int ch = Mix_PlayChannel(-1, m_chunk, loops);
    if (ch < 0) {
        fprintf(stderr, "[AudioTrack] Mix_PlayChannel 失败: %s\n", Mix_GetError());
        return false;
    }
    m_channel = ch;
    return true;
}

void AudioTrack::Pause()
{
    if (m_channel >= 0) Mix_Pause(m_channel);
}

void AudioTrack::Resume()
{
    if (m_channel >= 0) Mix_Resume(m_channel);
}

void AudioTrack::Stop()
{
    if (m_channel >= 0) {
        Mix_HaltChannel(m_channel);
        m_channel = -1;
    }
}

void AudioTrack::Free()
{
    Stop();
    if (m_chunk) {
        Mix_FreeChunk(m_chunk);
        m_chunk = nullptr;
    }
    if (m_raw) {
        free(m_raw);                 // QuickLoad_RAW ���ӹ�����ڴ棬Ҫ�Լ��ͷ�
        m_raw = nullptr;
    }
}

bool AudioTrack::IsPlaying() const
{
    return m_channel >= 0 && Mix_Playing(m_channel) != 0;
}

bool AudioTrack::IsPaused() const
{
    return m_channel >= 0 && Mix_Paused(m_channel) != 0;
}

void AudioTrack::SetVolume(int volume)
{
    if (volume < 0)   volume = 0;
    if (volume > 100) volume = 100;
    m_volume = volume;
    if (m_chunk)
        Mix_VolumeChunk(m_chunk, volume * MIX_MAX_VOLUME / 100);
    if (m_channel >= 0)
        Mix_Volume(m_channel, volume * MIX_MAX_VOLUME / 100);
}
