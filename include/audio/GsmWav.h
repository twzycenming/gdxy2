#pragma once

// ============================================================================
//  GsmWav —— 老客户端那批 "WAVE_FORMAT_GSM610" 音效的纯软件解码器
//
//  背景：
//    assets/data/sound 下 2369 个 wav，其中 2318 个是 GSM 6.10（fmt tag 0x0031，
//    blockAlign=65、bits=0，cbSize=2 → samplesPerBlock=320）。
//    头里的采样率/平均字节数是老工具随手写的（22050/44100/11025 与 1625 B/s 对不上），
//    只有 data 里的 65 字节块是真东西：一个块 = 两帧 × 160 采样。
//
//    PC 上以前靠 Windows ACM（msgsm32.acm）解，安卓/iOS 没有 ACM 就直接放弃了，
//    表现就是"手机上没有音效"。这里把 GSM 06.10 解码器（TU-Berlin 参考实现，
//    见 src/audio/gsm610/COPYRIGHT）编进程序，三端走同一条路，不再依赖系统编码器。
//
//  打包方式（踩过的坑）：
//    65 字节块 = 两帧 260bit 连成的 520bit 位流，LSB 优先（MS 的 WAV49）。
//    解的时候同一个块要调两次 gsm_decode，第二次的指针必须 **+33**，
//    帧 B 从第 33 字节接着走、剩下的 4bit 由 libgsm 的 frame_chain 接续。
//    两次都传块首会把帧 A 解两遍，出来是又响又刺耳的噪声。
//    这样解出来的 PCM 与 Windows ACM（PC 端 msgsm32.acm）逐样点一致。
//
//  采样率口径：
//    解码出来是"每帧 160 个采样"。老客户端是按 wav 头里的 rate 播的
//    （PC 端 ACM 就照头里的 22050/44100 走），所以这里默认沿用头里的 rate，
//    才能和 PC 端音高、时长完全一样；头里写了垃圾值才退回 8000。
//    需要 A/B 时用环境变量 GDXY2_GSM_RATE=8000 强转。
// ============================================================================

#include <cstdint>
#include <cstddef>
#include <vector>

namespace gsmwav
{

struct Result
{
    std::vector<uint8_t> pcm;   // 16bit 小端、单声道
    int rate     = 8000;        // 该按多少 Hz 播（见上面"采样率口径"）
    int channels = 1;
    int frames   = 0;           // 成功解出的 GSM 帧数（160 采样/帧）
};

// 只看 RIFF 头，判断是不是 GSM 6.10（含 WAVE_FORMAT_EXTENSIBLE 里带 0x0031 的）
bool IsGsmWav(const uint8_t* data, size_t size);

// rateOverride > 0 时强制用这个采样率（0 = 用 wav 头里的）
bool Decode(const uint8_t* data, size_t size, Result* out, int rateOverride = 0);

} // namespace gsmwav
