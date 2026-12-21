#include "ui/TreeList.h"
#include "InputScale.h"

#include "res/Was.h"
#include "utils.hpp"
#include "ui/TextRender.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace
{

// 读散装资源（与 BagWindow 同一套口径：data 根下的 tcp/was 直接读内存给 Was 解析）
bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

Was* LoadWas(SDL_Renderer* r, const char* rel)
{
    std::vector<uint8_t> bytes;
    if (!ReadLooseRes(rel, bytes)) return nullptr;
    Was* w = new Was();
    if (!w->LoadFromMemory(r, bytes.data(), bytes.size())) { delete w; return nullptr; }
    return w;
}

// 拉伸画一整帧（lua 的 取拉伸图像_宽度 / 取拉伸图像_宽高）
void DrawStretch(SDL_Renderer* r, Was* w, int x, int y, int dw, int dh)
{
    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex || f->width <= 0 || f->height <= 0) return;
    SDL_Rect dst = { x, y, dw, dh };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

void DrawAt(SDL_Renderer* r, Was* w, int x, int y)
{
    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex) return;
    SDL_Rect dst = { x, y, f->width, f->height };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

} // namespace

bool TreeList::Init(SDL_Renderer* r)
{
    r_ = r;
    if (loaded_ || loadTried_) return loaded_;
    loadTried_ = true;
    plus_    = LoadWas(r, "gires4/经典红木/元件按钮/+按钮.tcp");
    minus_   = LoadWas(r, "gires4/经典红木/元件按钮/-按钮.tcp");
    track_   = LoadWas(r, "gires4/经典红木/元件按钮/竖滚动条.tcp");
    thumb_   = LoadWas(r, "gires4/经典红木/元件按钮/竖滚动块.tcp");
    upBtn_   = LoadWas(r, "gires4/经典红木/元件按钮/上键按钮.tcp");
    downBtn_ = LoadWas(r, "gires4/经典红木/元件按钮/下键按钮.tcp");
    loaded_  = (plus_ && minus_ && track_ && thumb_ && upBtn_ && downBtn_);
    Log("[TREELIST] 素材 +按钮=%d -按钮=%d 滚动条=%d 滚动块=%d 上键=%d 下键=%d\n",
        plus_ ? 1 : 0, minus_ ? 1 : 0, track_ ? 1 : 0,
        thumb_ ? 1 : 0, upBtn_ ? 1 : 0, downBtn_ ? 1 : 0);
    return loaded_;
}

void TreeList::SetBounds(int x, int y, int w, int h)
{
    x_ = x; y_ = y; w_ = w; h_ = h;
    Dirty();
    ClampScroll();
}

void TreeList::Clear()
{
    rows_.clear();
    order_.clear();
    selRow_ = 0;
    hoverRow_ = 0;
    nextId_ = 1;
    contentH_ = 0;
    // lua 清空 不动滚动位置（重填列表后仍在原处），这里同样保留 scroll_ 并夹取
    Dirty();
    ClampScroll();
}

int TreeList::AddCategory(const std::string& name)
{
    Row r;
    r.id = nextId_++;
    r.category = true;
    r.level = 1;
    r.text = name;
    r.parent = 0;
    rows_.push_back(r);
    Dirty();
    return r.id;
}

int TreeList::AddItem(int catRowId, const std::string& name, int nid, bool canCancel)
{
    int catIdx = -1;
    for (int i = 0; i < (int)rows_.size(); ++i)
        if (rows_[i].id == catRowId && rows_[i].category) { catIdx = i; break; }
    if (catIdx < 0) return 0;

    Row r;
    r.id = nextId_++;
    r.category = false;
    r.level = 2;
    r.text = name;
    r.nid = nid;
    r.canCancel = canCancel;
    r.parent = catRowId;
    rows_.push_back(r);

    rows_[catIdx].count++;
    Dirty();
    return r.id;
}

void TreeList::UpdateCategoryCount(int catRowId)
{
    for (Row& c : rows_)
    {
        if (c.id != catRowId || !c.category) continue;
        c.count = 0;
        for (const Row& r : rows_)
            if (!r.category && r.parent == catRowId) c.count++;
        break;
    }
    Dirty();
}

void TreeList::SetExpanded(int catRowId, bool on)
{
    for (Row& c : rows_)
    {
        if (c.id != catRowId || !c.category) continue;
        if (c.expanded == on) return;
        c.expanded = on;
        Dirty();
        ClampScroll();
        if (OnExpandChanged) OnExpandChanged(catRowId, on);
        return;
    }
}

bool TreeList::IsExpanded(int catRowId) const
{
    for (const Row& c : rows_)
        if (c.id == catRowId && c.category) return c.expanded;
    return false;
}

void TreeList::SetSelectedRow(int rowId)
{
    if (selRow_ == rowId) return;
    selRow_ = rowId;
}

int TreeList::SelectedNid() const
{
    for (const Row& r : rows_)
        if (r.id == selRow_ && !r.category) return r.nid;
    return 0;
}

bool TreeList::SelectedCanCancel() const
{
    for (const Row& r : rows_)
        if (r.id == selRow_ && !r.category) return r.canCancel;
    return false;
}

std::string TreeList::SelectedText() const
{
    for (const Row& r : rows_)
        if (r.id == selRow_) return r.text;
    return "";
}

void TreeList::SelectNid(int nid)
{
    for (const Row& r : rows_)
        if (!r.category && r.nid == nid) { selRow_ = r.id; return; }
}

bool TreeList::SelectName(const std::string& name)
{
    for (const Row& r : rows_)
        if (!r.category && r.text == name) { selRow_ = r.id; return true; }
    return false;
}

int TreeList::ContentHeight() const
{
    return (int)order_.size() * rowH_;
}

void TreeList::EnsureLayout()
{
    if (!layoutDirty_) return;
    layoutDirty_ = false;

    order_.clear();
    for (const Row& c : rows_)
    {
        if (!c.category) continue;                 // 分类行先出现在 order_ 里（插入顺序）
        order_.push_back((int)(&c - rows_.data()));
        if (!c.expanded) continue;
        for (const Row& r : rows_)
            if (!r.category && r.parent == c.id)
                order_.push_back((int)(&r - rows_.data()));
    }
    // 没有分类的行（理论上不会出现）：全部兜底显示
    std::vector<int> lone;
    for (int i = 0; i < (int)rows_.size(); ++i)
        if (!rows_[i].category && !rows_[i].parent) lone.push_back(i);
    for (int i : lone) order_.push_back(i);

    contentH_ = (int)order_.size() * rowH_;
    if (selRow_) {
        // 选中行若被折叠起来，就把它的分类展开（lua 打开窗口按 _当前选中 定位）
        for (const Row& r : rows_) {
            if (r.id != selRow_) continue;
            if (!r.category && r.parent) {
                for (Row& c : rows_)
                    if (c.id == r.parent && !c.expanded) { c.expanded = true; layoutDirty_ = true; break; }
                if (layoutDirty_) { EnsureLayout(); return; }
            }
        }
    }
}

void TreeList::ClampScroll()
{
    EnsureLayout();
    const int maxScroll = std::max(0, contentH_ - h_);
    scroll_ = std::max(0, std::min(scroll_, maxScroll));
}

void TreeList::ScrollBy(int dy)
{
    scroll_ += dy;
    ClampScroll();
}

int TreeList::RowAt(int mx, int my) const
{
    const int idx = (my - y_ + scroll_) / std::max(1, rowH_);
    if (my < y_ || my >= y_ + h_) return -1;
    if (idx < 0 || idx >= (int)order_.size()) return -1;
    return order_[idx];
}

bool TreeList::InExpandButton(int rowIndex, int mx, int my) const
{
    if (rowIndex < 0 || rowIndex >= (int)rows_.size()) return false;
    const Row& r = rows_[rowIndex];
    if (!r.category) return false;

    // 屏幕上该行的 y
    int lineIdx = -1;
    for (int i = 0; i < (int)order_.size(); ++i)
        if (order_[i] == rowIndex) { lineIdx = i; break; }
    if (lineIdx < 0) return false;
    const int ry = y_ + lineIdx * rowH_ - scroll_;
    // lua 收展按钮 (0,0,19,19) + 精灵 置中心(-5,-5) → 实际命中/显示都在 +5,+3
    const int bx = x_ + 5;
    const int by = ry + 3;
    return mx >= bx && mx < bx + ExpandBtnSize() && my >= by && my < by + ExpandBtnSize();
}

bool TreeList::HoverFinger(int mx, int my) const
{
    if (!loaded_) return false;
    if (mx < x_ || mx >= x_ + w_ || my < y_ || my >= y_ + h_) return false;

    // 收展按钮
    int idx = RowAt(mx, my);
    if (idx >= 0 && InExpandButton(idx, mx, my)) return true;

    // 滚动条按钮（只有内容超出时才画）
    if (contentH_ > h_) {
        const int sx = x_ + w_ + 2;
        if (mx >= sx && mx < sx + 18) {
            if (my >= y_ && my < y_ + 15) return true;                    // 上键
            if (my >= y_ + h_ - 15 && my < y_ + h_) return true;          // 下键
            return true;                                                  // 滚动条整体算可交互
        }
    }
    return false;
}

bool TreeList::HandleEvent(const SDL_Event& e)
{
    if (!loaded_) return false;
    EnsureLayout();

    switch (e.type)
    {
    case SDL_MOUSEMOTION:
    {
        // lua 列表:获得鼠标 → 焦点行；失去鼠标 → 焦点行清 0（黄条 (255,255,0,128)）
        const int mx = e.motion.x, my = e.motion.y;
        int hid = 0;
        if (mx >= x_ && mx < x_ + w_ && my >= y_ && my < y_ + h_)
        {
            const int idx = RowAt(mx, my);
            if (idx >= 0 && idx < (int)rows_.size()) hid = rows_[idx].id;
        }
        hoverRow_ = hid;
        return false;
    }
    case SDL_MOUSEWHEEL:
    {
        int mx = 0, my = 0;
        inputs::Mouse(&mx, &my);
        if (mx < x_ || mx >= x_ + w_ + 23 || my < y_ || my >= y_ + h_) return false;
        if (contentH_ <= h_) return false;
        ScrollBy(-e.wheel.y * rowH_);
        return true;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    {
        const int mx = e.button.x, my = e.button.y;
        if (mx < x_ || mx >= x_ + w_ || my < y_ || my >= y_ + h_) return false;
        if (e.button.button != SDL_BUTTON_LEFT || e.type != SDL_MOUSEBUTTONUP) return false;

        const int idx = RowAt(mx, my);
        if (idx < 0) return false;
        const Row& r = rows_[idx];

        // 收展按钮：切换展开（lua 收展按钮 选中事件 → 置展开）
        if (InExpandButton(idx, mx, my)) {
            SetExpanded(r.id, !r.expanded);
            return true;
        }
        // 点已选中的分类行 = 收/展（GUI\列表.lua:617-626）
        if (r.category && selRow_ == r.id) {
            SetExpanded(r.id, !r.expanded);
            return true;
        }
        selRow_ = r.id;
        if (OnSelectItem) OnSelectItem(r.id, r.nid, r.canCancel);
        return true;
    }
    default:
        break;
    }
    return false;
}

void TreeList::Render(SDL_Renderer* r)
{
    if (!r) r = r_;
    if (!r) return;
    EnsureLayout();
    {
        // 诊断开关：GDXY2_TREELISTLOG=1 时打一遍列表布局（行数/内容高/滚动）
        static int lastContent = -1;
        if (getenv("GDXY2_TREELISTLOG") && lastContent != contentH_) {
            lastContent = contentH_;
            Log("[TREELIST] render 行=%d 内容高=%d 视口高=%d 滚动=%d\n",
                (int)order_.size(), contentH_, h_, scroll_);
        }
    }

    // 列表区域裁剪
    SDL_Rect clip = { x_, y_, w_, h_ };
    SDL_RenderSetClipRect(r, &clip);

    // 选中/悬停背景
    for (int i = 0; i < (int)order_.size(); ++i)
    {
        const Row& row = rows_[order_[i]];
        const int ry = y_ + i * rowH_ - scroll_;
        if (ry + rowH_ < y_ || ry > y_ + h_) continue;

        if (row.id == selRow_) {
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(r, 0, 0, 240, 128);
            SDL_Rect sel = { x_, ry, w_, rowH_ };
            SDL_RenderFillRect(r, &sel);
        }
        // lua GUI列表：焦点精灵黄条画在选中精灵之后（同 GUI\列表.lua:111-124）
        if (row.id == hoverRow_) {
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(r, 255, 255, 0, 128);
            SDL_Rect hov = { x_, ry, w_, rowH_ };
            SDL_RenderFillRect(r, &hov);
        }

        // 分类行：收展按钮（lua 按钮 (0,0,19,19) + 精灵 置中心(-5,-5) → 画在 +5,+3）+ 名称 x=25
        int textX = x_ + indent_ * row.level;
        if (row.category) {
            const int bx = x_ + 5;
            DrawAt(r, row.expanded ? minus_ : plus_, bx, ry + 3);
            textX = x_ + 25;                                   // lua: 精灵 置中心(-按钮.宽度) → +19，留 6px 字距
        } else {
            textX = x_ + indent_ * row.level;                  // lua: 层数 * 缩进宽度（2 层 = 40）
        }

        TextStyle st;
        st.size = fontSize_;
        st.color.r = cr_; st.color.g = cg_; st.color.b = cb_; st.color.a = 255;
        const int ty = ry + (rowH_ - st.size) / 2;
        TextRender::Get().Draw(row.text, textX, ty, st);

        // 分类行的数量 "[N]"（lua 数量文本固定 x=75；名字过长时顺延，避免压字）
        if (row.category) {
            char buf[32];
            snprintf(buf, sizeof(buf), "[%d]", row.count);
            const int nameW = TextRender::Get().Width(row.text, st.size, st.bold);
            const int countX = std::max(x_ + 75, textX + nameW + 6);
            TextRender::Get().Draw(buf, countX, ty, st);
        }
    }

    SDL_RenderSetClipRect(r, nullptr);

    // 竖滚动条（lua 创建我的滑块：滑块在列表右侧，宽 23）
    if (contentH_ > h_) {
        const int sx = x_ + w_ + 2;
        const int trackH = h_;
        DrawStretch(r, track_, sx, y_, 18, trackH);
        DrawAt(r, upBtn_, sx, y_);
        DrawAt(r, downBtn_, sx, y_ + trackH - 15);

        const int thumbH = std::max(20, (int)((float)h_ * h_ / contentH_));
        const int maxScroll = std::max(1, contentH_ - h_);
        const int travel = std::max(1, (trackH - 30) - thumbH);
        const int ty = y_ + 15 + (int)((float)scroll_ / maxScroll * travel);
        DrawStretch(r, thumb_, sx + 2, ty, 14, thumbH);
    }
}
