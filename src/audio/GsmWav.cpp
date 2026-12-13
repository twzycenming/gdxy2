#include "audio/GsmWav.h"

// GSM 06.10 参考实现（TU-Berlin，宽松许可，见 src/audio/gsm610/COPYRIGHT）。
// 这些 .c 必须以 C 编译（gsm610_priv.h 里对 C++ 有 #error），所以这里用 extern "C"。
extern "C"
{
#include "gsm610/gsm.h"
}

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace gsmwav
{
namespace
{

struct FmtInfo
{
    uint16_t tag        = 0;
    uint16_t channels   = 0;
    uint32_t rate       = 0;
    uint16_t blockAlign = 0;
};

// 遍历 RIFF 块，取 fmt / data
bool ParseRiff(const uint8_t* data, size_t size, FmtInfo* fmt,
               const uint8_t** pcm, size_t* pcmLen)
{
    if (!data || size < 44) return false;
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) return false;

    bool haveFmt = false;
    *pcm = nullptr;
    *pcmLen = 0;

    size_t pos = 12;
    while (pos + 8 <= size)
    {
        const uint8_t* id  = data + pos;
        uint32_t       sz  = 0;
        memcpy(&sz, data + pos + 4, 4);
        const uint8_t* body = data + pos + 8;
        if (sz > size - pos - 8) sz = (uint32_t)(size - pos - 8);   // 截断保护

        if (memcmp(id, "fmt ", 4) == 0 && sz >= 16)
        {
            memcpy(&fmt->tag,        body + 0,  2);
            memcpy(&fmt->channels,   body + 2,  2);
            memcpy(&fmt->rate,       body + 4,  4);
            memcpy(&fmt->blockAlign, body + 12, 2);
            // WAVE_FORMAT_EXTENSIBLE：真正编码在 SubFormat GUID 的头两个字节
            if (fmt->tag == 0xFFFE && sz >= 40) memcpy(&fmt->tag, body + 24, 2);
            haveFmt = true;
        }
        else if (memcmp(id, "data", 4) == 0)
        {
            *pcm    = body;
            *pcmLen = sz;
            if (haveFmt) break;
        }
        pos += 8 + (size_t)sz + (sz & 1);
    }
    return haveFmt && *pcm && *pcmLen > 0;
}

} // namespace

bool IsGsmWav(const uint8_t* data, size_t size)
{
    FmtInfo fmt;
    const uint8_t* pcm = nullptr;
    size_t pcmLen = 0;
    if (!ParseRiff(data, size, &fmt, &pcm, &pcmLen)) return false;
    return fmt.tag == 0x0031 || fmt.tag == 0x0032;   // 0x31 GSM 6.10 / 0x32 MS GSM
}

bool Decode(const uint8_t* data, size_t size, Result* out, int rateOverride)
{
    if (!out) return false;
    out->pcm.clear();
    out->frames = 0;

    FmtInfo fmt;
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;
    if (!ParseRiff(data, size, &fmt, &payload, &payloadLen)) return false;
    if (fmt.tag != 0x0031 && fmt.tag != 0x0032) return false;
    if (fmt.channels != 1) return false;             // GSM 6.10 只有单声道

    // 每块采样数：65 字节块 = 2 帧 = 320 采样（MS 的 WAV49 打包）；
    // 也有 33 字节/帧的裸 GSM 流，按 blockAlign 判断。
    int perBlock = 0;
    if (fmt.blockAlign == 65)      perBlock = 320;
    else if (fmt.blockAlign == 33) perBlock = 160;
    else if (fmt.blockAlign == 0)  perBlock = 320;
    else return false;

    gsm g = gsm_create();
    if (!g) return false;

    const bool wav49 = (perBlock == 320);
    if (wav49)
    {
        int on = 1;
        gsm_option(g, GSM_OPT_WAV49, &on);
    }

    const size_t blockBytes = wav49 ? 65 : 33;   // 65 字节块装 2 帧 / 33 字节块装 1 帧
    const size_t blocks     = payloadLen / blockBytes;

    out->pcm.reserve(blocks * (size_t)perBlock * 2);

    short samplesBuf[160];
    for (size_t b = 0; b < blocks; ++b)
    {
        gsm_byte* blk = (gsm_byte*)(payload + b * blockBytes);
        if (wav49)
        {
            // 65 字节块 = 两帧 260bit 连成一个 520bit 的位流（MS 的 WAV49 打包，LSB 优先）。
            // 关键：同一个块要解两次，而且第二次指针必须 +33 —— 帧 B 的位流从第 33 字节
            // 接着往下走，剩下那 4bit 由 libgsm 内部的 frame_chain 接续。
            // （两个都传块首会又把帧 A 解一遍，出来是又响又刺耳的噪声，这是之前的错。）
            for (int p = 0; p < 2; ++p)
            {
                memset(samplesBuf, 0, sizeof(samplesBuf));
                if (gsm_decode(g, blk + (p ? 33 : 0), samplesBuf) < 0)
                {
                    gsm_destroy(g);
                    return false;
                }
                const uint8_t* raw = (const uint8_t*)samplesBuf;
                out->pcm.insert(out->pcm.end(), raw, raw + 160 * 2);
                ++out->frames;
            }
        }
        else
        {
            memset(samplesBuf, 0, sizeof(samplesBuf));
            if (gsm_decode(g, blk, samplesBuf) < 0)
            {
                gsm_destroy(g);
                return false;
            }
            const uint8_t* raw = (const uint8_t*)samplesBuf;
            out->pcm.insert(out->pcm.end(), raw, raw + 160 * 2);
            ++out->frames;
        }
    }

    gsm_destroy(g);

    if (out->pcm.empty()) return false;

    out->channels = 1;
    // 采样率必须按 wav 头里的 rate 播 —— 这是 PC 端（Windows ACM 的 msgsm32）实际采用的。
    // 老工具转码时保留了源文件采样率（22050 居多，少数 44100 / 11025），
    // 帧内容仍是每帧 160 采样，所以播放率取头里的值才能和 PC 端听感、时长完全一致：
    // 例如 char/0001/hit.wav 头写 22050 → 5120 采样 = 0.23 秒，逐样点与 ACM 一致。
    // 头里写了垃圾值（<4k 或 >48k）时才退回 GSM 的物理帧率 8000。
    int rate = (int)fmt.rate;
    if (rateOverride > 0 && rateOverride >= 4000 && rateOverride <= 48000) rate = rateOverride;
    if (rate < 4000 || rate > 48000) rate = 8000;
    out->rate = rate;
    return true;
}

} // namespace gsmwav
