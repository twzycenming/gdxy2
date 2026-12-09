#include "DamageNumber.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Was.h"
#include "WdfManager.hpp"
#include "utils.hpp"

// 解包资源目录（与 WDF 同一份美术资源）

static bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = fread(out.data(), 1, (size_t)n, f);
    fclose(f);
    return got == (size_t)n;
}

static std::string ToBackslash(std::string s)
{
    for (auto& c : s) if (c == '/') c = '\\';
    return s;
}

Was* DamageNumber::Load(const char* resPath)
{
    if (!renderer_) return nullptr;

    std::vector<uint8_t> buf;
    std::string bs = ToBackslash(resPath);
    bool ok = false;

    // ① 解包目录优先：WDF 里存在同名的其它 "x0.tcp"（11×14），与 Lua 用的
    //    gires2/ffs/tcp/x0.tcp（11×18）不是同一张，尺寸会对不上
    std::string loose = ResDataPath(resPath);
    if (ReadFileBytes(loose, buf) && !buf.empty()) ok = true;
    // ② WDF：先原样（带目录），再退化成纯文件名
    if (!ok && WdfManager::Instance().GetResourceByName(bs.c_str(), buf) && !buf.empty()) ok = true;
    if (!ok) {
        std::string base = bs;
        size_t p = base.find_last_of('\\');
        if (p != std::string::npos) base = base.substr(p + 1);
        if (WdfManager::Instance().GetResourceByName(base.c_str(), buf) && !buf.empty()) ok = true;
    }
    if (!ok) {
        Log("[DMG] MISS %s\n", resPath);
        return nullptr;
    }

    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(renderer_, buf.data(), buf.size())) {
        Log("[DMG] decode fail %s (%u bytes)\n", resPath, (unsigned)buf.size());
        return nullptr;
    }
    Was* raw = w.get();
    pool_.push_back(std::move(w));
    return raw;
}

bool DamageNumber::Ensure()
{
    if (tried_) return loaded_;
    tried_ = true;
    if (!renderer_) return false;

    int got = 0;
    for (int i = 0; i < 10; ++i) {
        char p[64];
        snprintf(p, sizeof(p), "gires2/ffs/tcp/x%d.tcp", i);
        digitX_[i] = Load(p);
        snprintf(p, sizeof(p), "gires2/ffs/tcp/d%d.tcp", i);
        digitD_[i] = Load(p);
        if (digitX_[i]) ++got;
    }
    signMinus_   = Load("gires2/ffs/tcp/-.tcp");
    signPlus_    = Load("gires2/ffs/tcp/+.tcp");
    // 中文名按 GBK 字节传（WDF 哈希与磁盘文件名都是 GBK）：致命 / 狂暴
    tagZhiMing_  = Load("gires2/ffs/tcp/\xd6\xc2\xc3\xfc.tcp");
    tagKuangBao_ = Load("gires2/ffs/tcp/\xbf\xf1\xb1\xa9.tcp");

    loaded_ = (got == 10);
    const WasFrame* f0 = digitX_[0] ? digitX_[0]->GetFrame(0) : nullptr;
    Log("[DMG] load digits=%d/10 sign-=%d 致命=%d 狂暴=%d -> %s  x0=%dx%d scale=%.2f\n",
        got, signMinus_ ? 1 : 0, tagZhiMing_ ? 1 : 0, tagKuangBao_ ? 1 : 0,
        loaded_ ? "OK" : "FALLBACK",
        f0 ? f0->width : 0, f0 ? f0->height : 0, (double)scale_);
    return loaded_;
}

void DamageNumber::DrawOne(SDL_Renderer* r, Was* w, int x, int topY, int maxH, Uint8 alpha,
                           int cr, int cg, int cb, int* outW)
{
    if (!w) { if (outW) *outW = 0; return; }
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex) { if (outW) *outW = 0; return; }

    int dw = (int)(f->width  * scale_);
    int dh = (int)(f->height * scale_);
    // 竖直居中：符号(- 18x15 / + 17x19)与数字(11x14/13x14)高度不同，
    // 统一按整体最高者居中对齐，否则 - 号会贴在上沿
    int y = topY + (maxH - dh) / 2;
    SDL_Rect dst = { x, y, dw, dh };

    SDL_SetTextureColorMod(f->tex, (Uint8)cr, (Uint8)cg, (Uint8)cb);
    SDL_SetTextureAlphaMod(f->tex, alpha);
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
    // 还原，避免影响别的绘制
    SDL_SetTextureColorMod(f->tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(f->tex, 255);

    if (outW) *outW = dw;
}

bool DamageNumber::Draw(SDL_Renderer* r, int cx, int topY, int value, int tag, Uint8 alpha)
{
    if (!r) return false;
    if (renderer_ != r) { renderer_ = r; tried_ = false; loaded_ = false; }
    if (!Ensure()) return false;

    // ---- 文本：与 Lua 一致的 "%+d"（正数带 +，负数带 -）----
    char txt[32];
    snprintf(txt, sizeof(txt), "%+d", value);
    // 去掉前导符号后只剩数字，符号用 gires2/ffs/tcp/+.tcp / -.tcp
    const char* digits = txt;
    char signCh = 0;
    if (digits[0] == '+' || digits[0] == '-') { signCh = digits[0]; ++digits; }

    // ---- 颜色（对应 Lua 调色键）----
    //   Lua 0x01010101 红=掉血 / 绿=回血 / 蓝=魔法（蓝伤）
    int cr = 255, cg = 245, cb = 210;            // 默认：白偏暖
    if (tag == 1)      { cr = 255; cg = 70;  cb = 70;  }   // 致命 红
    else if (tag == 2) { cr = 255; cg = 170; cb = 40;  }   // 狂暴 橙
    else if (tag == 3) { cr = 120; cg = 190; cb = 255; }   // 魔法（蓝伤）蓝
    else if (tag == 4) { cr = 110; cg = 235; cb = 110; }   // 回血（气血.lua 0x02020202）绿
    else if (tag < 0)  { cr = 190; cg = 190; cb = 190; }   // 躲避 灰

    int n = (int)strlen(digits);

    // ---- 位图选择：严格对齐 Lua _数字:初始化 ----
    //  Lua 是 string.format("%+d", n):reverse():gmatch(".") 从右往左数：
    //    #self.spr >= 4 -> 'gires2/ffs/tcp/d%d.tcp'（13~15×17，大号）
    //    else           -> 'gires2/ffs/tcp/x%d.tcp'（9~11×14，小号）
    //  即“个/十/百/千”4 位用 x，再往左的高位用 d —— 首位数字更大就是这个原因。
    // ---- 间距：Lua 每位 x 累加“该位宽度”（-5 是整行统一左移，对间距无影响），
    //      所以步进 = 位图宽度，不做重叠。
    int total = 0;
    int maxH  = 1;
    Was* sign = (signCh == '-') ? signMinus_ : (signCh == '+') ? signPlus_ : nullptr;
    Was* suffix = nullptr;
    if (tag == 1) suffix = tagZhiMing_;
    if (tag == 2) suffix = tagKuangBao_;
    // Lua: tp(致命/狂暴) 是最后 table.insert(self.spr, 1, v) -> 排在最左
    if (suffix) {
        const WasFrame* f = suffix->GetFrame(0);
        if (f) {
            total += (int)(f->width * scale_);
            int h = (int)(f->height * scale_); if (h > maxH) maxH = h;
        }
    }
    if (sign) {
        const WasFrame* f = sign->GetFrame(0);
        if (f) {
            total += (int)(f->width * scale_);
            int h = (int)(f->height * scale_); if (h > maxH) maxH = h;
        }
    }
    for (int i = 0; i < n; ++i) {
        const int fromRight = n - 1 - i;                 // 0 = 个位
        Was* w = (fromRight < 4) ? digitX_[digits[i] - '0'] : digitD_[digits[i] - '0'];
        if (!w) continue;
        const WasFrame* f = w->GetFrame(0);
        if (!f) continue;
        total += (int)(f->width * scale_);
        int h = (int)(f->height * scale_); if (h > maxH) maxH = h;
    }
    const int kTight = 5;   // Lua: v.x = x + w - 5 —— 每个字左收 5px，整行看起来是贴在一起的
    int x = cx - total / 2;
    if (suffix) {                     // Lua：致命/狂暴 图标在最左
        int adv = 0;
        DrawOne(r, suffix, x, topY, maxH, alpha, 255, 255, 255, &adv);
        x += adv;
    }
    if (sign) {                       // 再画 +/-（Lua：符号也是素材）
        int adv = 0;
        DrawOne(r, sign, x, topY, maxH, alpha, cr, cg, cb, &adv);
        x += adv;
    }
    for (int i = 0; i < n; ++i) {
        const int fromRight = n - 1 - i;
        Was* w = (fromRight < 4) ? digitX_[digits[i] - '0'] : digitD_[digits[i] - '0'];
        int adv = 0;
        DrawOne(r, w, x, topY, maxH, alpha, cr, cg, cb, &adv);
        x += adv;                    // 步进 = 位图宽度（Lua 每位 宽度）
    }
    return true;
}
