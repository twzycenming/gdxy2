// ============================================================================
//  NoticeWindow.cpp -- 系统提示弹窗（对齐 lua 界面\窗口\界面\提示窗口.lua）
//   · 居中一列，每条 2 秒自动消失
//   · 底图 gires4/经典红木/元件按钮/透明框_2.tcp 九宫拉伸（lua 取拉伸精灵_宽高）
//   · 文本 300 宽、相对条目 (15,20)，富文本标记与聊天框同一套
//   · 弹一条播一次 sound/addon/sysmsg.wav
// ============================================================================

#include "ui/NoticeWindow.h"

#include "res/Was.h"
#include "ui/RichText.h"
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "audio/AudioTrack.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <fstream>

namespace
{
// 与 ChatBox/BagWindow 同一套：解包目录（GBK 路径）读原始素材
bool ReadLoose(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}
}

NoticeWindow& NoticeWindow::Get()
{
    static NoticeWindow inst;
    return inst;
}

bool NoticeWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_  = screenW;
    screenH_  = screenH;

    if (!frame_)
    {
        std::vector<uint8_t> bytes;
        Was* w = new Was();
        if (ReadLoose("gires4/经典红木/元件按钮/透明框_2.tcp", bytes) &&
            w->LoadFromMemory(r, bytes.data(), bytes.size()))
            frame_ = w;
        else
        {
            delete w;
            Log("[NOTICE] 底图缺失 gires4/经典红木/元件按钮/透明框_2.tcp（用纯色兜底）\n");
        }
    }

    if (!sfx_)
    {
        std::vector<uint8_t> bytes;
        AudioTrack* a = new AudioTrack();
        if (ReadLoose("sound/addon/sysmsg.wav", bytes) &&
            a->LoadFromMemory(bytes.data(), bytes.size()))
            sfx_ = a;
        else
        {
            delete a;
            Log("[NOTICE] 音效缺失 sound/addon/sysmsg.wav（弹窗静音）\n");
        }
    }

    ready_ = true;
    return true;
}

void NoticeWindow::PlaySound()
{
    if (!sfx_) return;
    sfx_->Stop();
    sfx_->SetVolume(100);
    if (!sfx_->Play()) Log("[NOTICE] 音效播放失败 sound/addon/sysmsg.wav\n");
}

void NoticeWindow::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
    Layout();   // 换分辨率后整列重新居中（lua 引擎.宽度/高度 变化时同样立即居中）
}

void NoticeWindow::Add(const std::string& markup, float seconds)
{
    if (!renderer_) return;

    Item it;
    it.text = markup;
    // lua 控件.时间 = os.time() + 2 —— 用墙钟（SDL_GetTicks）而不是逐帧累加，
    // 否则登录/读图那种一帧卡 1 秒多的长帧会把刚弹出来的提示直接跳过。
    it.expireAt = SDL_GetTicks() + (Uint32)(((seconds > 0.0f) ? seconds : 2.0f) * 1000.0f);
    it.rt   = std::unique_ptr<RichText>(new RichText());
    it.rt->SetRenderer(renderer_);
    it.rt->SetFont(15, false);          // lua 创建我的文本('提示文本', 15, 20, 300, 150)
    it.rt->SetWidth(300);
    it.rt->SetLineSpacing(2);
    it.rt->SetText(markup);

    int tw = 0, th = 0;
    it.rt->Measure(&tw, &th);
    if (tw < 290) tw = 290;             // lua: if w < 290 then w = 290
    it.w = tw + 30;                     // lua: 置拉伸(w + 30, h + 40)
    it.h = th + 40;

    items_.push_back(std::move(it));
    PlaySound();                        // lua 窗口层:提示窗口 → 界面音效 sysmsg.wav
    Layout();

    Log("[NOTICE] 弹窗: %s\n", markup.c_str());
}

void NoticeWindow::Clear()
{
    items_.clear();
}

void NoticeWindow::Update(float dt)
{
    if (items_.empty()) return;

    bool changed = false;
    Uint32 now = SDL_GetTicks();
    for (auto& it : items_)
    {
        if (now >= it.expireAt) changed = true;
        if (it.rt) it.rt->Update(dt);
    }
    if (changed)
    {
        items_.erase(std::remove_if(items_.begin(), items_.end(),
                                    [now](const Item& i) { return now >= i.expireAt; }),
                     items_.end());
        Layout();
    }
}

// lua 提示列表:居中() —— 整列高度求和，竖直居中；窗口 320 宽水平居中
void NoticeWindow::Layout()
{
    if (items_.empty()) return;

    int all = 0;
    for (auto& it : items_) all += it.h;

    // lua 里若整列超出屏高就从最早的开始删，直到放得下
    while (all > screenH_ && !items_.empty())
    {
        all -= items_.front().h;
        items_.erase(items_.begin());
    }

    int y = (screenH_ - all) / 2;
    if (y < 0) y = 0;
    for (auto& it : items_)
    {
        it.x = (screenW_ - it.w) / 2;   // 引擎.宽度2 - 160（320 宽居中）
        it.y = y;
        y += it.h;
    }
}

void NoticeWindow::Render()
{
    if (!renderer_ || items_.empty()) return;
    for (auto& it : items_)
    {
        if (frame_)
        {
            const WasFrame* f = frame_->GetFrame(0);
            if (f && f->tex)
                UiDraw::NineSlice(renderer_, f->tex, f->width, f->height,
                                  it.x, it.y, it.w, it.h, 12);
        }
        else
        {
            UiDraw::Fill(renderer_, it.x, it.y, it.w, it.h, 0, 0, 0, 205);
            UiDraw::Frame(renderer_, it.x, it.y, it.w, it.h, 150, 118, 60, 255);
        }

        if (it.rt) it.rt->Draw(renderer_, it.x + 15, it.y + 20);   // lua 文本 (15,20)
    }
}

bool NoticeWindow::HandleEvent(const SDL_Event& e)
{
    if (items_.empty()) return false;

    int mx = -1, my = -1;
    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        mx = e.button.x; my = e.button.y;
        if (e.button.button == SDL_BUTTON_RIGHT)
        {
            Clear();                                  // lua 提示列表:右键弹起 → 清空
            Log("[NOTICE] 右键清空全部提示\n");
            return true;
        }
        if (e.button.button != SDL_BUTTON_LEFT) return false;
    }
    else
    {
        return false;
    }

    for (size_t i = 0; i < items_.size(); ++i)
    {
        const Item& it = items_[i];
        if (mx >= it.x && mx < it.x + it.w && my >= it.y && my < it.y + it.h)
        {
            items_.erase(items_.begin() + (long)i);   // lua 左键弹起 → 删除该条
            Layout();
            Log("[NOTICE] 点击关闭一条提示（剩 %d 条）\n", (int)items_.size());
            return true;
        }
    }
    return false;
}
