#include "ui/MountSkillWindow.h"

#include "core/MountStore.hpp"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "utils.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace
{
const int kListX = 35, kListY = 46, kListW = 266, kListH = 55;
const int kDescX = 36, kDescY = 120, kDescW = 266, kDescH = 178;
const int kBarX = 143, kBarY = 316, kBarW = 128, kBarH = 15;
const int kProX = 147, kProY = 316, kProW = 125;
const int kRowH = 20;

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::string p = ResDataPathGbk(rel);
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
}

TextStyle ListStyle(bool selected)
{
    TextStyle st;
    st.size = 16;
    st.color = selected ? SDL_Color{ 255, 232, 150, 255 }
                        : SDL_Color{ 240, 235, 220, 255 };
    st.shadow = true;
    return st;
}
} // namespace

MountSkillWindow::MountSkillWindow() = default;

MountSkillWindow::~MountSkillWindow()
{
    closeBtn_.reset();
    panelWas_.Destroy();
    progressWas_.Destroy();
}

bool MountSkillWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r)
        SDL_GetRendererOutputSize(r, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        if (ReadLooseRes("gires2/0x5A8AA272.tcp", buf))
            panelWas_.LoadFromMemory(r, buf.data(), buf.size());
        if (!panelWas_.GetFrame(0))
            Log("[MOUNTSKILL] 背景 gires2/0x5A8AA272.tcp 缺失，使用纯色兜底\n");

        std::vector<uint8_t> pbuf;
        if (ReadLooseRes("gires4/经典红木/元件按钮/水平进度条-1.tcp", pbuf))
            progressWas_.LoadFromMemory(r, pbuf.data(), pbuf.size());
        if (!progressWas_.GetFrame(0))
            Log("[MOUNTSKILL] 进度条素材缺失，使用矩形兜底\n");

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        desc_.SetRenderer(r);
        desc_.SetFont(15);
        desc_.SetWidth(kDescW);
        desc_.SetDefaultColor(0xFFFFFF);

        inited_ = true;
    }

    windowX = (screenW_ - kPanelW) / 2;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    Layout();
    return true;
}

void MountSkillWindow::SetMount(const MountStore::Mount& mount)
{
    mount_ = mount;
    valid_ = true;
    selected_ = -1;     // lua 打开时技能列表没有选中行，熟练控件默认置位置(50)
    RefreshDescription();
}

bool MountSkillWindow::SelectSkillIndex(int index)
{
    if (!valid_ || index < 0 || index >= (int)mount_.skills.size()) return false;
    selected_ = index;
    RefreshDescription();
    return true;
}

void MountSkillWindow::Layout()
{
    if (!inited_) return;
    if (closeBtn_) closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
}

void MountSkillWindow::RefreshDescription()
{
    const MountStore::Skill* s = CurrentSkill();
    if (!s)
    {
        desc_.Clear();
        Log("[MOUNTSKILL] 未选中技能：说明清空，进度条按 lua 初始 50%%\n");
        return;
    }
    const std::string text = MountStore::SkillDescription(mount_, *s);
    desc_.SetText(text);
    Log("[MOUNTSKILL] 选中技能=%s 熟练度=%d 说明长度=%d\n",
        s->name.c_str(), s->proficiency, (int)text.size());
}

const MountStore::Skill* MountSkillWindow::CurrentSkill() const
{
    if (!valid_ || selected_ < 0 || selected_ >= (int)mount_.skills.size())
        return nullptr;
    return &mount_.skills[(size_t)selected_];
}

void MountSkillWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        return;
    }
    windowX = (screenW_ - kPanelW) / 2;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    Layout();
    Open();
}

void MountSkillWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW_ - kPanelW) / 2;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    Layout();
}

bool MountSkillWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool MountSkillWindow::IsDragArea(int mx, int my) const
{
    return IsInWindow(mx, my) && my < windowY + 24 &&
           !(mx >= windowX + kPanelW - 26 && my < windowY + 24);
}

void MountSkillWindow::OnMove()
{
    Layout();
}

bool MountSkillWindow::ListHit(int mx, int my, int* index) const
{
    if (!index) return false;
    if (mx < windowX + kListX || mx >= windowX + kListX + kListW ||
        my < windowY + kListY || my >= windowY + kListY + kListH)
        return false;
    const int row = (my - (windowY + kListY)) / kRowH;
    if (row < 0 || row >= (int)mount_.skills.size()) return false;
    *index = row;
    return true;
}

void MountSkillWindow::Render()
{
    if (!IsOpen()) return;
    if (const WasFrame* f = panelWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, f->width, f->height };
        SDL_Rect dst{ windowX, windowY, kPanelW, kPanelH };
        UiDraw::Blit(r_, f->tex, &src, &dst);
    }
    else
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 28, 22, 18, 245);

    // 技能列表
    UiDraw::Fill(r_, windowX + kListX, windowY + kListY, kListW, kListH, 20, 16, 12, 130);
    if (mount_.skills.empty())
    {
        TextStyle st;
        st.size = 15;
        st.color = SDL_Color{ 210, 205, 190, 255 };
        SDL_Rect box{ windowX + kListX + 4, windowY + kListY, kListW - 8, kRowH };
        TextRender::Get().DrawIn("暂无技能", box, st);
    }
    for (int i = 0; i < (int)mount_.skills.size(); ++i)
    {
        const int y = windowY + kListY + i * kRowH;
        if (i == selected_)
            UiDraw::Fill(r_, windowX + kListX, y, kListW, kRowH, 0, 0, 190, 90);
        SDL_Rect box{ windowX + kListX + 4, y, kListW - 8, kRowH };
        TextRender::Get().DrawIn(mount_.skills[(size_t)i].name, box,
                                 ListStyle(i == selected_));
    }

    // 描述
    UiDraw::Fill(r_, windowX + kDescX, windowY + kDescY, kDescW, kDescH, 20, 16, 12, 90);
    desc_.Draw(r_, windowX + kDescX, windowY + kDescY);

    // 熟练度文本 + 进度条（lua：进度条在 (143,316)，文本在 (147,316)）
    const MountStore::Skill* s = CurrentSkill();
    const int pro = s ? s->proficiency : 0;
    // lua：打开时 熟练控件:置位置(50)，选中技能后置位置(熟练度/100000*100)
    const double ratio = s ? std::min(1.0, std::max(0.0, pro / 100000.0)) : 0.5;

    UiDraw::Fill(r_, windowX + kBarX, windowY + kBarY, kBarW, kBarH, 30, 25, 20, 230);
    if (const WasFrame* f = progressWas_.GetFrame(0))
    {
        const int srcW = std::min(f->width, std::max(1, (int)(f->width * ratio)));
        SDL_Rect src{ 0, 0, srcW, f->height };
        SDL_Rect dst{ windowX + kBarX, windowY + kBarY, std::max(1, (int)(kBarW * ratio)), kBarH };
        SDL_RenderCopy(r_, f->tex, &src, &dst);
    }
    else
    {
        UiDraw::Fill(r_, windowX + kBarX, windowY + kBarY,
                     std::max(1, (int)(kBarW * ratio)), kBarH, 180, 120, 40, 220);
    }

    TextStyle pst;
    pst.size = 16;
    pst.color = SDL_Color{ 255, 245, 210, 255 };
    pst.shadow = true;
    SDL_Rect pbox{ windowX + kProX, windowY + kProY, kProW, kBarH };
    TextRender::Get().DrawIn(s ? std::to_string(pro) : "", pbox, pst);

    if (closeBtn_) closeBtn_->Render();
}

void MountSkillWindow::Update()
{
    desc_.Update(1.0f / 60.0f);
}

bool MountSkillWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        int idx = -1;
        if (ListHit(mx, my, &idx))
        {
            selected_ = idx;
            RefreshDescription();
            consumed = true;
        }
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);
    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();
    return consumed;
}
