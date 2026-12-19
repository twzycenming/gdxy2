#include "ui/EmoteWindow.h"

#include "ui/RichText.h"      // 共用表情表 RichText::GetSharedEmote
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// lua 分页表 + by
struct Range { int a, b; };
const Range kPage1[] = { { 0, 63 }, { 74, 99 } };
const Range kPage2[] = { { 101, 113 }, { 117, 153 }, { 184, 211 } };
const int kBy[2] = { 55, 63 };

const SDL_Color kJmzColor{ 187, 165, 75, 255 };

// lua 动画:显示(x,y) 用的是"帧 key"锚点（tca 的 key 基本都在底边中上，
// 例如 00.tca 24x22 key=(2,25)、120.tca 62x49 key=(-1,48)）。
// 所以可视矩形 = (x - keyX, y - keyY, w, h)，检查点(x,y) 命中也是这块矩形。
// 之前 C++ 用 Was::Render（key 锚点、还要过 GT 变换），命中却按"左上角"矩形算，
// 两者错开约一帧高（≈25~50px），于是点到的总是上一行那张 → 插进编号不对。
SDL_Rect EmoteRect(const Was* w, int x, int y)
{
    const WasFrame* f = w->GetFrame(w->GetCurrentFrame());
    if (!f) return SDL_Rect{ x, y, 0, 0 };
    return SDL_Rect{ x - f->keyX, y - f->keyY, f->width, f->height };
}

} // namespace

EmoteWindow::EmoteWindow() = default;

EmoteWindow::~EmoteWindow()
{
    // emotes_ 只是共享表情表的引用（RichText::Shutdown 统一销毁），这里只清指针
    emotes_.clear();
    if (panelImg_) panelImg_->Release();
    panelImg_ = nullptr;
    panelTex_ = nullptr;
    panelWas_.Destroy();
}

bool EmoteWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    panelImg_ = Image::CreateFromFile(ResDataPathGbk("gires/main/message_box2.tga").c_str());
    if (!panelImg_)
    {
        Log("[EMOTE] 背景缺失 gires/main/message_box2.tga\n");
        return false;
    }
    panelTex_ = panelImg_->AcquireTexture(r_);
    panelTexW_ = panelImg_->GetWidth();
    panelTexH_ = panelImg_->GetHeight();

    // 翻页按钮统一用 WasButton（贴图来自 message_box2.tga 九宫拉伸）
    pagePrev_ = std::make_unique<WasButton>();
    pagePrev_->InitFromTexture(r_, panelTex_, panelTexW_, panelTexH_);
    pagePrev_->SetStretch(true, 5);
    pagePrev_->SetFrameForState(0, 0, 0, 0);
    pagePrev_->SetText("上一页", 16, kJmzColor, true, TextAlign::Center);
    pagePrev_->OnClick = [this]() {
        page_ = 1;
        PageChanged();
        Log("[EMOTE] 翻页 → 第1页\n");
    };

    pageNext_ = std::make_unique<WasButton>();
    pageNext_->InitFromTexture(r_, panelTex_, panelTexW_, panelTexH_);
    pageNext_->SetStretch(true, 5);
    pageNext_->SetFrameForState(0, 0, 0, 0);
    pageNext_->SetText("下一页", 16, kJmzColor, true, TextAlign::Center);
    pageNext_->OnClick = [this]() {
        page_ = 2;
        PageChanged();
        Log("[EMOTE] 翻页 → 第2页\n");
    };

    windowX = (screenW - kPanelW) / 2;
    windowY = screenH - 460;

    BuildPageSlots();
    Layout();
    return true;
}

void EmoteWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = screenH - 460;
    Layout();
}

void EmoteWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    PageChanged();
    Open();
}

void EmoteWindow::Layout()
{
    // 上一页/下一页：60x25 九宫按钮，按页显隐（坐标照 lua）
    if (pagePrev_) pagePrev_->SetBounds(windowX + 195, windowY + 391, 60, 25);
    if (pageNext_) pageNext_->SetBounds(windowX + 292, windowY + 391, 60, 25);
}

bool EmoteWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool EmoteWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）
    return IsInWindow(mx, my);
}

void EmoteWindow::OnMove()
{
    BuildPageSlots();      // 槽位是绝对坐标，窗口拖动后要重排
}

void EmoteWindow::EnsureEmote(int id)
{
    if (id < 0 || id > 211) return;
    if (emotes_.count(id) || missing_.count(id)) return;

    // 和聊天框文本共用同一份动画对象（RichText::GetSharedEmote）：
    // 同一个表情在聊天框和表情窗里永远是同一帧、同一帧率，不会各跑各的。
    Was* w = RichText::GetSharedEmote(r_, id);
    if (!w)
    {
        missing_[id] = true;
        return;
    }
    emotes_[id] = w;
}

void EmoteWindow::BuildPageSlots()
{
    slots_.clear();
    const Range* ranges = (page_ == 1) ? kPage1 : kPage2;
    const int count = (page_ == 1) ? 2 : 3;

    int h = 0, l = 0;
    for (int r = 0; r < count; ++r)
    {
        for (int i = ranges[r].a; i <= ranges[r].b; ++i)
        {
            ++l;
            if (l > 10) { ++h; l = 1; }
            Slot s;
            s.id = i;
            s.x = windowX + 8 + h * kBy[page_ - 1];
            s.y = windowY + l * 39;
            slots_.push_back(s);
            EnsureEmote(i);
        }
    }
}

void EmoteWindow::PageChanged()
{
    BuildPageSlots();
}

void EmoteWindow::Update()
{
    // 表情推进统一由 RichText::UpdateSharedEmotes（每帧一次）负责，
    // 窗口自己不再推，避免同一对象被推进两次（那才是真的会跳帧）。
}

void EmoteWindow::Render()
{
    if (!IsOpen() || !r_) return;

    // 背景：message_box2.tga（60x60）九宫拉伸到 530x420
    //   lua 界面_表情.lua:19  self:取拉伸图像_宽高('gires/main/message_box2.tga', 530, 420)
    //   资源.lua:348 该图 p1=p2=p3=p4=5 → 四角各保留 5px 原样、中段拉伸。
    //   以前这里用 Blit 把 60x60 整张等比拉成 530x420，边框被拉粗 ~9 倍、整张变糊，
    //   所以看着像"被缩放"；改成九宫后边框宽度和 lua 完全一致。
    if (panelTex_)
    {
        UiDraw::NineSlice(r_, panelTex_, panelTexW_, panelTexH_,
                          windowX, windowY, kPanelW, kPanelH, 5);
    }

    for (const Slot& s : slots_)
    {
        auto it = emotes_.find(s.id);
        if (it == emotes_.end()) continue;
        Was* w = it->second;
        const WasFrame* f = w->GetFrame(w->GetCurrentFrame());
        if (!f || !f->tex) continue;

        // 不走 Was::Render（它会套 GT 地图变换 + key 锚点），窗口层直接 Blit
        const SDL_Rect dst = EmoteRect(w, s.x, s.y);
        if (getenv("GDXY2_EDRAW") && s.id == 15)
            Log("[EDRAW] %-18s t=%u f=%d dst=(%d,%d,%d,%d) slot=(%d,%d)\n",
                w->GetTag(), (unsigned)SDL_GetTicks(), w->GetCurrentFrame(),
                dst.x, dst.y, dst.w, dst.h, s.x, s.y);
        UiDraw::Blit(r_, f->tex, nullptr, &dst);

        if (s.id == hoverId_)
            UiDraw::Frame(r_, dst.x, dst.y, dst.w, dst.h, 255, 230, 120, 200);
    }

    // 上一页/下一页：message_box2.tga 九宫拉伸成 60x25 + 文字，统一走 WasButton
    if (pagePrev_)
    {
        pagePrev_->SetVisible(page_ == 2);
        if (page_ == 2) pagePrev_->Render();
    }
    if (pageNext_)
    {
        pageNext_->SetVisible(page_ == 1);
        if (page_ == 1) pageNext_->Render();
    }
}

bool EmoteWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    // 悬停高亮（鼠标移动时按同一套矩形判定）
    if (e.type == SDL_MOUSEMOTION)
    {
        if (pagePrev_) pagePrev_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (pageNext_) pageNext_->HandleEventAt(e, e.motion.x, e.motion.y);

        hoverId_ = -1;
        for (const Slot& s : slots_)
        {
            auto it = emotes_.find(s.id);
            if (it == emotes_.end()) continue;
            const SDL_Rect r = EmoteRect(it->second, s.x, s.y);
            if (e.motion.x >= r.x && e.motion.x < r.x + r.w &&
                e.motion.y >= r.y && e.motion.y < r.y + r.h)
            {
                hoverId_ = s.id;
                break;
            }
        }
        return consumed;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        const int mx = e.button.x, my = e.button.y;

        // 翻页按钮（lua 左键弹起），按当前页只让可见的那个参与命中
        bool pageHit = false;
        if (pagePrev_ && page_ == 2) pageHit |= pagePrev_->HandleEventAt(e, mx, my);
        if (pageNext_ && page_ == 1) pageHit |= pageNext_->HandleEventAt(e, mx, my);
        if (pageHit)
            return true;

        // 表情命中（lua 动画:检查点(x,y) = 与显示同一套 key 锚点矩形）
        for (const Slot& s : slots_)
        {
            auto it = emotes_.find(s.id);
            if (it == emotes_.end()) continue;
            const SDL_Rect r = EmoteRect(it->second, s.x, s.y);
            if (mx >= r.x && mx < r.x + r.w &&
                my >= r.y && my < r.y + r.h)
            {
                if (OnPick) OnPick(s.id);
                Close();                       // lua 点中后 置可见(false)
                return true;
            }
        }
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int mx = e.button.x, my = e.button.y;
        if (pagePrev_ && page_ == 2) pagePrev_->HandleEventAt(e, mx, my);
        if (pageNext_ && page_ == 1) pageNext_->HandleEventAt(e, mx, my);
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(e.button.x, e.button.y))
    {
        if (!consumed) KeepPendingDrag();      // 空白处：这一下照样能拖窗
        consumed = true;
    }

    return consumed;
}
