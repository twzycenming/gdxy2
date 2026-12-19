#include "PartnerWindow.h"
#include "InputScale.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "core/utils.hpp"
#include "res/ImageRenderer.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"

namespace {
// Windows 上 std::ifstream 只认当前代码页，中文路径要转 GBK（和 LoginScene 里同名工具同口径）
bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out)
{
    std::ifstream in(Utf8ToGbk(path).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}
}

PartnerWindow::PartnerWindow() = default;
PartnerWindow::~PartnerWindow()
{
    ReleasePreview();
    if (bg_) { bg_->Release(); bg_ = nullptr; }
}

bool PartnerWindow::Init(SDL_Renderer* renderer)
{
    this->renderer = renderer;

    bg_ = Image::CreateFromFile(ResDataPathGbk("ui/hb.png").c_str());

    closeBtn_.Init(renderer, ResDataPathGbk("gires3/button/close.tcp").c_str());
    closeBtn_.OnClick = [this]() { Close(); };

    fightBtn_.Init(renderer, MultiSelectButton::Style::Button,
                   "gires4/经典红木/元件按钮/按钮.tcp", "参战", "休息", 50, 25);
    fightBtn_.OnClick = [this]() {
        if (selected_ < 0 || selected_ >= (int)entries_.size()) return;
        ToggleFight(selected_);
    };

    // 15 条 = lua 界面_伙伴.lua renderData 的 15 行（nid 1..15）
    //   末 6 列是本窗口新增的真实参数：种族 性别 外形 技能 辅助技能 是否参战
    //   （种族/性别/外形/技能/辅助技能 都要原样传给 main.cpp 的「招募机器人」）
    entries_ = {
        //  名字      门派     等级        资质 性别  气血    魔法    攻击      速度  动画        种族 性别 外形 技能 辅助 参战
        { "逍遥生", "睡人",   "基于玩家等级", "SSS", "男", 100000, 100000, "0",      600, "逍遥生",   1, 1,  1, 2, 0, false },
        { "飞剑侠", "混人",   "基于玩家等级", "SSS", "男", 100000, 100000, "0",      600, "飞剑侠",   1, 1, 40, 1, 0, false },
        { "飞燕女", "毒人",   "基于玩家等级", "SSS", "女", 200000, 500000, "-",      400, "飞燕女",   1, 2,  5, 3, 0, false },
        { "夺命妖", "牛魔",   "基于玩家等级", "SSS", "男", 100000, 100000, "423453", 1000, "夺命妖",   2, 1,  8, 1, 4, false },
        { "虎头怪", "抽魔",   "基于玩家等级", "SSS", "男", 100000, 100000, "423453", 1000, "虎头怪",   2, 1,  9, 1, 0, false },
        { "狐美人", "抽魔",   "基于玩家等级", "SSS", "女", 100000, 100000, "423453",  800, "狐美人",   2, 2, 10, 1, 0, false },
        { "逆天魔", "速魔",   "基于玩家等级", "SSS", "男", 100000, 100000, "0",      1000, "逆天魔",   2, 1, 42, 1, 2, false },
        { "媚灵狐", "盘魔",   "基于玩家等级", "SSS", "女", 100000, 100000, "0",       800, "媚灵狐",   2, 2, 43, 1, 3, false },
        { "武尊神", "五庄观", "基于玩家等级", "SSS", "男", 100000, 100000, "0",       600, "武尊神",   3, 1, 44, 1, 0, false },
        { "玄天姬", "普陀山", "基于玩家等级", "SSS", "女", 100000, 100000, "0",       600, "玄天姬",   3, 2, 45, 2, 0, false },
        { "剑祭魂", "回血",   "基于玩家等级", "SSS", "男", 100000, 100000, "0",      -600, "剑祭魂",   4, 1, 62, 3, 0, false },
        { "墨衣行", "鬼火",   "基于玩家等级", "SSS", "女", 100000, 100000, "0",       600, "墨衣行",   4, 2, 65, 1, 0, false },
        { "无涯子", "遗忘",   "基于玩家等级", "SSS", "男", 100000, 100000, "0",      -600, "无涯子",   4, 1, 61, 3, 2, false },
        { "幽梦影", "减抗",   "基于玩家等级", "SSS", "女", 100000, 100000, "0",       600, "幽梦影",   4, 2, 64, 1, 4, false },
        { "俏千金", "冰人",   "基于玩家等级", "SSS", "女", 200000, 500000, "-",       400, "俏千金",   1, 2,  4, 4, 0, false },
    };

    fighting_.clear();
    Log("[PARTNER] 初始化 底图=%d 伙伴=%d 参战=%d\n",
        bg_ ? 1 : 0, (int)entries_.size(), fightBtn_.GetRect().w);
    return bg_ != nullptr;
}

void PartnerWindow::ClearFighting()
{
    for (auto& e : entries_) e.fighting = false;
    fighting_.clear();
    RefreshFightButton();
    Log("[PARTNER] 清空参战标记\n");
}

// 自检用：等价于点一次「参战」按钮（不改窗口选中态，只切参战标记）
//   自检要能不看队长状态直接置参战，所以跳过「必须先当队长」的前置检查
void PartnerWindow::DebugToggleFight(int index)
{
    ToggleFight(index, true);
}

// lua: 参战按钮 左键弹起 —— 对当前选中伙伴在「参战/休息」之间切换
void PartnerWindow::ToggleFight(int index, bool skipLeaderCheck)
{
    if (index < 0 || index >= (int)entries_.size()) return;
    Entry& e = entries_[index];

    if (e.fighting) {
        e.fighting = false;
        Log("[PARTNER] 伙伴 %d %s → 休息（踢出机器人）\n", index, e.name);
    } else {
        // ---- 前置：自己必须是队长（lua 招募机器人只对队长生效）----
        if (!skipLeaderCheck && leaderCheck_ && !leaderCheck_()) {
            Log("[PARTNER] 参战被拒：角色当前不是队长（不是组建者），提示改用 ALT+T 建队\n");
            if (OnTip)
                OnTip("#R请先把自己设为队长#W：#Y按 ALT+T#W（组队快捷键）再 #Y点一下自己#W 创建队伍，"
                      "头顶出现队长标志后，伙伴才能参战。");
            return;
        }
        if (FightingCount() >= kMaxFighting) {
            // lua 机器人.lua: 取队伍人数() >= 5 → "您好,您的队伍人数已满"
            Log("[PARTNER] 队伍已满（最多 5 人 = 主角 + %d 伙伴），%s 不参战\n",
                kMaxFighting, e.name);
            if (OnTip) OnTip("#R您的队伍人数已满#W（主角 + 4 名伙伴）。");
            return;
        }
        e.fighting = true;
        Log("[PARTNER] 伙伴 %d %s → 参战（招募机器人 种族=%d 性别=%d 外形=%d 技能=%d 辅助=%d）\n",
            index, e.name, e.race, e.sexId, e.shape, e.skill, e.auxSkill);
    }

    // 重建参战列表（顺序跟列表顺序一致 → 上场位置稳定 2..5）
    fighting_.clear();
    for (int i = 0; i < (int)entries_.size(); ++i) {
        const Entry& it = entries_[i];
        if (!it.fighting) continue;
        PartnerPick p;
        p.index    = i;
        p.name     = it.name;
        p.race     = it.race;
        p.sex      = it.sexId;
        p.shape    = it.shape;
        p.skill    = it.skill;
        p.auxSkill = it.auxSkill;
        p.hp       = it.hp;
        p.mp       = it.mp;
        p.atk      = (it.atk && it.atk[0] != '-') ? atoi(it.atk) : 0;
        p.spd      = it.spd;
        fighting_.push_back(p);
    }

    RefreshFightButton();

    if (OnFightChanged) {
        const Entry& cur = entries_[index];
        PartnerPick p;
        p.index    = index;
        p.name     = cur.name;
        p.race     = cur.race;
        p.sex      = cur.sexId;
        p.shape    = cur.shape;
        p.skill    = cur.skill;
        p.auxSkill = cur.auxSkill;
        p.hp       = cur.hp;
        p.mp       = cur.mp;
        p.atk      = (cur.atk && cur.atk[0] != '-') ? atoi(cur.atk) : 0;
        p.spd      = cur.spd;
        OnFightChanged(p, cur.fighting);
    }
}

// 按钮文字：选中伙伴已参战 → 显示「休息」，否则「参战」（lua 多选按钮的选中/未选中两态）
void PartnerWindow::RefreshFightButton()
{
    const bool on = (selected_ >= 0 && selected_ < (int)entries_.size() &&
                     entries_[selected_].fighting);
    fightBtn_.SetLabels(on ? "休息" : "参战", on ? "休息" : "参战");
}

void PartnerWindow::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
}

void PartnerWindow::CenterOn(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
    Layout();
}

void PartnerWindow::Layout()
{
    windowX = (screenW_ - kW) / 2;
    windowY = (screenH_ - kH) / 2;
    windowX = std::max(0, windowX);
    windowY = std::max(0, windowY);

    LayoutWidgets();
}

// 只按当前 windowX/windowY 摆子控件，不动窗口自身位置（拖动时用）
void PartnerWindow::LayoutWidgets()
{
    closeBtn_.SetBounds(windowX + 534, windowY + 4, 20, 20);
    fightBtn_.SetBounds(windowX + 260, windowY + 315, 50, 25);
}

void PartnerWindow::OnMove()
{
    LayoutWidgets();
}

void PartnerWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen()) { Close(); return; }
    selected_ = -1;
    scroll_ = 0;
    RefreshFightButton();
    Layout();
    Open();
    Activate();      // 打开即设为活动窗：第一下点击就能直接选列表/点按钮，不用先"点一下激活"
    Log("[PARTNER] 打开伙伴窗口 %dx%d @ %d,%d（已参战 %d 个）\n",
        kW, kH, windowX, windowY, FightingCount());
}

void PartnerWindow::Update()
{
    if (!IsOpen()) return;
    closeBtn_.Update();
    fightBtn_.Update();
    if (previewWas_) previewWas_->Update();   // 外部喂 dt 会影响其它使用点，这里用自带时钟
}

// ==================== 中央伙伴动画（magic.tcp）====================
//   位置口径仍按 lua 界面_伙伴.lua 伙伴:显示 → self.动画:显示(x + 290, y + 260)。
//   动画素材用 shape/char/<外形>/magic.tcp（循环播放），和 LoginScene 的创建页预览同一套做法：
//     · 同一外形直接复用，不重复解码
//     · 换外形先销毁旧的（SDL 纹理一起释放），峰值内存固定
//     · 关窗/Clear 全部释放，不把纹理带出窗口
void PartnerWindow::SyncPreview()
{
    const int shape = (selected_ >= 0 && selected_ < (int)entries_.size())
                      ? entries_[selected_].shape : 0;
    if (shape <= 0) { ReleasePreview(); return; }
    if (previewWas_ && previewShape_ == shape) return;   // 同一外形，不重复解码

    ReleasePreview();       // ★ 先放掉旧的，再建新的
    if (!renderer) return;

    char rel[64];
    snprintf(rel, sizeof(rel), "shape/char/%04d/magic.tcp", shape);
    std::vector<uint8_t> buf;
    if (!ReadFileBytes(ResDataPath(rel), buf) || buf.empty())
    {
        Log("[PARTNER] 预览动画 外形=%d 的 %s 读不到\n", shape, rel);
        return;
    }
    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(renderer, buf.data(), buf.size()))
    {
        Log("[PARTNER] 预览动画 外形=%d 的 magic.tcp 解析失败（%zu 字节）\n", shape, buf.size());
        return;
    }
    w->SetIgnoreTransform(true);   // UI 层绘制：不吃世界层缩放/旋转（和角色/NPC 的 UI 绘制同口径）
    w->SetLoop(true);
    w->SetDirection(4);            // 默认朝下；magic 若只有 1 组会自动折成 0
    w->Play();
    previewShape_ = shape;
    previewWas_   = std::move(w);
    Log("[PARTNER] 预览动画 外形=%d magic.tcp 已加载（%zu KB，%d 帧）\n",
        shape, buf.size() / 1024, previewWas_->GetTotalFrames());
}

void PartnerWindow::ReleasePreview()
{
    if (previewWas_) {
        Log("[PARTNER] 释放预览动画 外形=%d\n", previewShape_);
        previewWas_.reset();     // unique_ptr → Was 析构，纹理引用计数归还
    }
    previewShape_ = 0;
}

void PartnerWindow::Close()
{
    ReleasePreview();         // 关窗即释放，不把动画带出窗口
    UIWindow::Close();
}

void PartnerWindow::DrawList()
{
    const int x = windowX + 55;
    const int y = windowY + 70;
    const int w = 130;
    const int rowH = 28;

    const int visibleRows = 280 / rowH;
    const int maxScroll = std::max(0, (int)entries_.size() - visibleRows);
    scroll_ = std::max(0, std::min(scroll_, maxScroll));

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{235, 225, 190, 255};
    st.shadow = true;

    for (int i = 0; i < visibleRows; ++i)
    {
        const int idx = i + scroll_;
        if (idx >= (int)entries_.size()) break;
        const int ry = y + i * rowH;

        if (idx == selected_)
            UiDraw::Fill(renderer, x + 1, ry, w - 2, rowH - 1, 120, 60, 20, 160);

        // lua 界面_伙伴.lua：已参战的列表项文字前缀 (*)
        std::string name = entries_[idx].name;
        if (entries_[idx].fighting) name = "(*)" + name;
        TextRender::Get().Draw(name, x + 8, ry + 6, st);
    }
}

void PartnerWindow::DrawDetail()
{
    if (selected_ < 0 || selected_ >= (int)entries_.size()) return;
    const Entry& e = entries_[selected_];

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{235, 225, 190, 255};
    st.shadow = true;

    auto line = [&](const std::string& text, int x, int y) {
        TextRender::Get().Draw(text, windowX + x, windowY + y, st);
    };

    // lua 界面_伙伴.lua:326-339：8 个文本框 x=425，
    // y=75 / 100 / 130 / 159 / 186 / 214 / 242 / 270
    line(e.name, 425, 75);
    line(e.sect, 425, 100);
    line(e.level, 425, 130);
    line(e.qual, 425, 159);
    line(std::to_string(e.hp), 425, 186);
    line(std::to_string(e.mp), 425, 214);
    line(e.atk, 425, 242);
    line(std::to_string(e.spd), 425, 270);
}

void PartnerWindow::Render()
{
    if (!IsOpen() || !renderer) return;

    if (bg_)
        ImageRenderer::Draw(renderer, bg_, (float)windowX, (float)windowY, 1.0f, 0);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kW, kH, 38, 30, 20, 245);
        UiDraw::Frame(renderer, windowX, windowY, kW, kH, 180, 150, 90, 255);
    }

    DrawList();
    DrawDetail();
    // lua 伙伴:显示(x,y) → self.动画:显示(x + 290, y + 260)：动画锚点就是"脚底点"
    if (previewWas_) previewWas_->Render(renderer, windowX + 290, windowY + 260);
    RefreshFightButton();
    fightBtn_.SetEnabled(selected_ >= 0);
    fightBtn_.Render();
    closeBtn_.Render();
}

bool PartnerWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    const int mx = (e.type == SDL_MOUSEMOTION) ? e.motion.x :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.x : -1;
    const int my = (e.type == SDL_MOUSEMOTION) ? e.motion.y :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.y : -1;

    // ★ 不许穿透到地图：只要左键**按在窗口矩形内**（底图 / 列表行 / 空白处都算），这一下就吃掉。
    //   必须放在 IsActive() 早退之前 —— 第一次点进来时本窗口还没被激活（基类只是在这一下把它设成
    //   活动窗口，返回值仍是 false），不放这里的话这一下会继续走到 main.cpp 的「点击地图寻路」，
    //   角色就朝窗口下面的地面走了（= 穿透）。
    const bool inWin = (mx >= 0 && my >= 0 && IsInWindow(mx, my));
    if (inWin && e.type == SDL_MOUSEBUTTONDOWN) consumed = true;

    if (!IsActive()) return consumed;

    consumed |= closeBtn_.HandleEvent(e);

    if (mx >= 0 && my >= 0)
    {
        consumed |= fightBtn_.HandleEventAt(e, mx, my);
    }

    if (e.type == SDL_MOUSEWHEEL)
    {
        int wx = 0, wy = 0;
        inputs::Mouse(&wx, &wy);
        if (IsInWindow(wx, wy))
        {
            scroll_ -= e.wheel.y * 2;
            scroll_ = std::max(0, scroll_);
            consumed = true;
        }
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        const int x = windowX + 55, y = windowY + 70;
        if (mx >= x && mx < x + 130 && my >= y && my < y + 280)
        {
            const int row = (my - y) / 28;
            const int idx = row + scroll_;
            if (idx >= 0 && idx < (int)entries_.size())
            {
                if (idx != selected_)
                {
                    selected_ = idx;          // 只换选中项，不清参战标记（lua 逐 nid 记）
                    SyncPreview();            // lua: 左键弹起 → 刷新属性 → 重建 动画
                }
                RefreshFightButton();
                consumed = true;
            }
        }
    }
    return consumed;
}

bool PartnerWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW &&
           my >= windowY && my < windowY + kH;
}

bool PartnerWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；行/按钮会认领按下
    return IsInWindow(mx, my);
}
