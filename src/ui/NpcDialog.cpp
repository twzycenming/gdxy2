#include "ui/NpcDialog.h"
#include "InputScale.h"

#include "core/NpcDialogData.h"
#include "ui/WasButton.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "res/Was.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{

// ----------------------------------------------------------------------------
//  TGA 读取（photo/npc/*.tga 是 32bit RLE 真彩 TGA，bottom-left 原点）
//  工程里没有 SDL_image，这里只实现 NPC 头像用到的两种：type 2（未压缩）/ type 10（RLE）
// ----------------------------------------------------------------------------
// 24bit TGA 没有 alpha 通道，原客户端（GGE 的图像类）是拿「左上角像素色」当透明色的：
//   photo/npc 里只有 2089.tga（九头魔）是 24bit，其余 273 个都是带 alpha 的 32bit。
//   以前这里把 24bit 一律按不透明处理 → 九头魔头像带一整块绿底（121,154,119）。
//   这里照原引擎口径抠掉该色，并且对边缘做软过渡 + 反预乘，避免留一圈绿边。
void KeyOutBackground(std::vector<uint8_t>& rgba, int w, int h, size_t keyIndex)
{
    const int kr = rgba[keyIndex + 0];
    const int kg = rgba[keyIndex + 1];
    const int kb = rgba[keyIndex + 2];
    const int kLo = 6;    // 通道差 ≤ 6 → 完全透明
    const int kHi = 26;   // 通道差 ≥ 26 → 完全不透明，中间线性过渡
    for (int i = 0, n = w * h; i < n; ++i)
    {
        uint8_t* p = &rgba[(size_t)i * 4];
        const int dr = std::abs((int)p[0] - kr);
        const int dg = std::abs((int)p[1] - kg);
        const int db = std::abs((int)p[2] - kb);
        const int d  = std::max(dr, std::max(dg, db));
        int a;
        if (d <= kLo)      a = 0;
        else if (d >= kHi) a = 255;
        else               a = (d - kLo) * 255 / (kHi - kLo);
        if (a > 0 && a < 255)   // 半透明：反预乘，把与底色混合过的颜色还原
        {
            const int t = a;
            auto unpre = [&](int c, int k) {
                const int v = ((c * 255) - k * (255 - t)) / t;
                return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
            };
            p[0] = unpre(p[0], kr);
            p[1] = unpre(p[1], kg);
            p[2] = unpre(p[2], kb);
        }
        p[3] = (uint8_t)a;
    }
}

SDL_Texture* LoadTga(SDL_Renderer* r, const std::string& path, int* outW, int* outH)
{
    if (outW) *outW = 0;
    if (outH) *outH = 0;

    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) return nullptr;
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (buf.size() < 18) return nullptr;

    const int idLen   = buf[0];
    const int cmapTyp = buf[1];
    const int imgTyp  = buf[2];
    int w = (int)(buf[12] | (buf[13] << 8));
    int h = (int)(buf[14] | (buf[15] << 8));
    const int bpp  = buf[16];
    const int desc = buf[17];

    if (cmapTyp != 0 || (imgTyp != 2 && imgTyp != 10) || (bpp != 24 && bpp != 32) ||
        w <= 0 || h <= 0 || w > 4096 || h > 4096)
        return nullptr;

    const size_t start = 18 + (size_t)idLen;
    const int  bppBytes = bpp / 8;
    std::vector<uint8_t> rgba((size_t)w * h * 4, 0);

    // 行序：desc 的 bit5 = top-left 原点；没有该位就是 bottom-up，需要上下翻转
    const bool topDown = (desc & 0x20) != 0;
    auto dstIndex = [&](int y, int x) -> size_t
    {
        const int row = topDown ? y : (h - 1 - y);
        return ((size_t)row * w + x) * 4;
    };

    size_t pos = start;
    int x = 0, y = 0;
    while (y < h && pos < buf.size())
    {
        int runLen = 1;
        bool raw = true;
        if (imgTyp == 10)
        {
            if (pos >= buf.size()) break;
            const uint8_t head = buf[pos++];
            runLen = (head & 0x7F) + 1;
            // TGA RLE 包头：bit7 = 1 表示「后面跟 1 个像素，重复 runLen 次」，
            //                bit7 = 0 表示「后面跟 runLen 个原样像素」。
            // （写反会得到每行错位的彩色条纹，之前就是这么花屏的）
            raw = (head & 0x80) == 0;
        }
        if (raw)      // 连续 runLen 个原像素
        {
            for (int i = 0; i < runLen; ++i)
            {
                if (pos + bppBytes > buf.size() || y >= h) break;
                const uint8_t b = buf[pos], g = buf[pos + 1], rr = buf[pos + 2];
                const uint8_t a = (bpp == 32) ? buf[pos + 3] : 0xFF;
                pos += bppBytes;
                const size_t di = dstIndex(y, x);
                rgba[di] = rr; rgba[di + 1] = g; rgba[di + 2] = b; rgba[di + 3] = a;
                if (++x >= w) { x = 0; ++y; }
            }
        }
        else          // RLE：同一个像素重复 runLen 次
        {
            if (pos + bppBytes > buf.size()) break;
            const uint8_t b = buf[pos], g = buf[pos + 1], rr = buf[pos + 2];
            const uint8_t a = (bpp == 32) ? buf[pos + 3] : 0xFF;
            pos += bppBytes;
            for (int i = 0; i < runLen; ++i)
            {
                if (y >= h) break;
                const size_t di = dstIndex(y, x);
                rgba[di] = rr; rgba[di + 1] = g; rgba[di + 2] = b; rgba[di + 3] = a;
                if (++x >= w) { x = 0; ++y; }
            }
        }
    }

    // 24bit（无 alpha）：按左上角像素色抠掉背景（只影响 photo 里的 2089.tga 九头魔）
    if (bpp == 24)
        KeyOutBackground(rgba, w, h, dstIndex(0, 0));

    SDL_Texture* tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA32,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) return nullptr;
    SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    if (outW) *outW = w;
    if (outH) *outH = h;
    return tex;
}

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
    if (!ReadLooseRes(rel, bytes)) { Log("[NPC] 素材缺失 %s\n", rel); return nullptr; }
    Was* w = new Was();
    if (!w->LoadFromMemory(r, bytes.data(), bytes.size())) { delete w; return nullptr; }
    return w;
}

void DrawStretch(SDL_Renderer* r, Was* w, int x, int y, int dw, int dh)
{
    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex || f->width <= 0 || f->height <= 0) return;
    SDL_Rect dst = { x, y, dw, dh };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

// 菜单文字色：lua 创建NPC文字按钮 —— 常态 (0,255,0)，经过 (255,255,0)
const SDL_Color kMenuNormal = { 0, 255, 0, 255 };
const SDL_Color kMenuHover  = { 255, 255, 0, 255 };

}   // namespace

NpcDialog::NpcDialog()
{
}

NpcDialog::~NpcDialog()
{
    Destroy();
}

bool NpcDialog::Init(SDL_Renderer* r, int screenW, int screenH)
{
    if (loaded_) return true;
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    PickAvatarArea();

    base_ = LoadWas(r, "gires2/0x768937BB.tcp");
    if (base_)
    {
        const WasFrame* f = base_->GetFrame(0);
        Log("[NPC] 窗体底图帧 %dx%d tex=%d 帧数=%d\n",
            f ? f->width : 0, f ? f->height : 0, (f && f->tex) ? 1 : 0, base_->GetFrameCount());
    }

    closeBtn_ = new WasButton();
    if (!closeBtn_->Init(r, ResDataPathGbk("ui/gban.tcp").c_str()))
        Log("[NPC] 关闭按钮素材 ui/gban.tcp 加载失败\n");
    closeBtn_->OnClick = [this]() { Close(); };

    text_.SetRenderer(r);
    text_.SetFont(14, false);
    text_.SetLineSpacing(2);
    text_.SetDefaultColor(0xFFFFFF);

    loaded_ = true;
    Log("[NPC] 对话窗口初始化 窗体底图=%d 关闭按钮=%dx%d\n",
        base_ ? 1 : 0,
        closeBtn_ ? closeBtn_->GetRect().w : 0,
        closeBtn_ ? closeBtn_->GetRect().h : 0);
    return true;
}

void NpcDialog::Destroy()
{
    for (WasButton* b : btnList_) delete b;
    btnList_.clear();
    items_.clear();

    delete closeBtn_; closeBtn_ = nullptr;
    delete base_;     base_ = nullptr;
    ReleaseAvatar();

    loaded_ = false;
    r_ = nullptr;
}

void NpcDialog::Resize(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    PickAvatarArea();
    if (open_) Layout();
}

// 头像区高度：lua 原典是 350（窗口 534x768 那一套，PC 上 800x600 也够用）。
//   移动端真机横屏只有 ~390 画布高，350 + 144 的窗体根本放不下 —— 正文和选项会被切在屏幕外，
//   看起来就是"对话框靠下、看不见内容、选项点不到"。所以短屏时把头像区压到 150
//   （整窗约 294，完整可见），宽屏/PC 一律维持 350。
//   2026-12-13：这条原来只给 iOS，安卓画布也是 872x393（同一量级），一并走这里 ——
//   否则安卓上 494 高的窗体在 393 的屏里会被裁掉底部约 100px，正好把菜单选项切没。
void NpcDialog::PickAvatarArea()
{
#if defined(GDXY2_ANDROID) || defined(GDXY2_IOS)
    avatarArea_ = (screenH_ < 560) ? 150 : 350;
#else
    avatarArea_ = 350;
#endif
}

void NpcDialog::ReleaseAvatar()
{
    if (avatar_) SDL_DestroyTexture(avatar_);
    avatar_ = nullptr;
    avatarW_ = avatarH_ = 0;
}

void NpcDialog::LoadAvatar(int avatarId)
{
    ReleaseAvatar();
    avatarId_ = avatarId;
    if (!r_ || avatarId <= 0) return;

    char rel[64];
    // lua 对话.lua:43-46：先 photo/npc/%04d.tga，失败回落 photo/hero/%d.tga
    snprintf(rel, sizeof(rel), "photo/npc/%04d.tga", avatarId);
    avatar_ = LoadTga(r_, ResDataPathGbk(rel), &avatarW_, &avatarH_);
    if (!avatar_) {
        snprintf(rel, sizeof(rel), "photo/hero/%d.tga", avatarId);
        avatar_ = LoadTga(r_, ResDataPathGbk(rel), &avatarW_, &avatarH_);
    }
    Log("[NPC] 头像 id=%d %s %dx%d\n", avatarId, avatar_ ? "OK" : "缺失", avatarW_, avatarH_);
}

void NpcDialog::AddMenu(int col, int row, const std::string& flag, const std::string& label)
{
    MenuItem it;
    it.flag  = flag;
    it.label = label.empty() ? flag : label;   // lua _添加按钮：txt = txt == '' and flag or txt
    it.col   = col;
    it.row   = row;
    items_.push_back(it);

    WasButton* b = new WasButton();
    b->SetBounds(0, 0, 290, 18);
    const int idx = (int)items_.size() - 1;
    b->OnClick = [this, idx]()
    {
        if (idx < 0 || idx >= (int)items_.size()) return;
        const std::string flag = items_[idx].flag;
        ++clickCount_;
        Log("[NPC] 选择选项 flag=%s (%s)\n", flag.c_str(), items_[idx].label.c_str());
        if (OnMenu) OnMenu(flag);
    };
    btnList_.push_back(b);
}

void NpcDialog::Parse(const std::string& talk)
{
    talk_ = talk;
    for (WasButton* b : btnList_) delete b;
    btnList_.clear();
    items_.clear();

    std::string body = talk;
    std::string menu;

    // lua _解析：t:find('\n?menu\n') → t:match('(.*)\n?menu\n(.*)')
    size_t mp = talk.find("\nmenu\n");
    int menuOff = 6;                                     // 匹配到的整段是 "\nmenu\n"
    if (mp == std::string::npos)
    {
        if (talk.size() >= 5 && talk.compare(0, 5, "menu\n") == 0) { mp = 0; menuOff = 5; }
        else if (talk.size() >= 6 && talk.compare(talk.size() - 6, 6, "\nmenu\n") == 0)
            { mp = talk.size() - 6; menuOff = 6; }
    }
    if (mp != std::string::npos)
    {
        body = talk.substr(0, mp);
        menu = talk.substr(mp + menuOff);
    }

    // 正文里的 \n → #r（lua a:gsub('\n', '#r')）
    body_.clear();
    for (char ch : body)
    {
        if (ch == '\n') body_ += "#r";
        else            body_ += ch;
    }

    text_.SetText(body_);

    if (!menu.empty())
    {
        // GGF.split(b, '\n')
        std::vector<std::string> lines;
        std::string cur;
        for (char ch : menu)
        {
            if (ch == '\n') { lines.push_back(cur); cur.clear(); }
            else            cur += ch;
        }
        if (!cur.empty()) lines.push_back(cur);

        int row = 0;
        for (const std::string& v : lines)
        {
            if (v.empty()) continue;
            // v:match('([^%s]+)%s*(.*)')
            size_t p = 0;
            while (p < v.size() && !(v[p] == ' ' || v[p] == '\t')) ++p;
            std::string left = v.substr(0, p);
            std::string right;
            size_t q = p;
            while (q < v.size() && (v[q] == ' ' || v[q] == '\t')) ++q;
            right = v.substr(q);

            // X:match('([^|]+)|?(.*)')
            auto splitFlag = [](const std::string& s, std::string* flag, std::string* txt)
            {
                size_t bar = s.find('|');
                if (bar == std::string::npos) { *flag = s; txt->clear(); return; }
                *flag = s.substr(0, bar);
                *txt  = s.substr(bar + 1);
            };

            std::string lf, lt, rf, rt;
            splitFlag(left, &lf, &lt);
            AddMenu(0, row, lf, lt);
            if (!right.empty())
            {
                splitFlag(right, &rf, &rt);
                AddMenu(1, row, rf, rt);
            }
            ++row;
        }
    }
}

void NpcDialog::Open(const std::string& npcName, int avatarId, const std::string& talk)
{
    npcName_ = npcName;
    open_ = true;
    dragReady_ = false;
    dragging_ = false;
    openTick_ = SDL_GetTicks();

    const std::string t = talk.empty() ? std::string(NpcDialogData::DefaultTalk()) : talk;
    Parse(t);
    LoadAvatar(avatarId);
    Layout();

    Log("[NPC] 打开对话 名称=%s 头像=%d 选项=%d 窗体高=%d 窗口=%dx%d @ %d,%d\n",
        npcName.c_str(), avatarId, (int)items_.size(), formH_,
        rect_.w, WindowHeight(), rect_.x, rect_.y);
    Log("[NPC] 台词=%s\n", t.c_str());
}

void NpcDialog::Close()
{
    if (!open_) return;
    open_ = false;
    dragReady_ = false;
    dragging_ = false;
    Log("[NPC] 关闭对话 名称=%s\n", npcName_.c_str());
}

void NpcDialog::Layout()
{
    // 窗口位置照 lua：((引擎.宽度-534)//2, (引擎.高度-768-100)//2)
    //   768 是 lua 里 创建窗口('对话',0,0,534,768) 的窗口高度。
    //   本工程窗口高度按内容走（350+窗体高），所以屏幕不够高时退回「按实际窗高 + 底部留 100」居中，
    //   避免 800x600 这种小窗口把头像顶部裁掉 134px。
    rect_.w = 534;
    rect_.x = (screenW_ - 534) / 2;
    rect_.y = (screenH_ - 768 - 100) / 2;

    // 窗体高度：zg = #menu*18 + 20 + 正文高；>144 才加高，否则 144
    int tw = 0, th = 0;
    text_.SetWidth(500);
    text_.Measure(&tw, &th);
    textH_ = th;

    const int need = (int)items_.size() > 0 ? (int)items_.size() * 18 + 20 + textH_ : 144;
    // 注意 lua 是按"菜单行数"算（同一行两列算一行），这里按 items 的行数算
    int rows = 0;
    for (const MenuItem& it : items_) rows = std::max(rows, it.row + 1);
    const int need2 = rows * 18 + 20 + textH_;
    formH_ = std::max(144, need2 > 144 ? need2 : 144);
    (void)need;

    rect_.h = avatarArea_ + formH_;

    // 768 那套位置在当前屏幕里放不下时（y 为负 = 头像会被裁掉），
    // 改成按实际窗高居中、底部照样留 100
    if (rect_.y < 0)
    {
        const int alt = (screenH_ - (avatarArea_ + formH_) - 100) / 2;
        rect_.y = alt > 0 ? alt : 0;
    }

#if defined(GDXY2_ANDROID) || defined(GDXY2_IOS)
    // 移动端：短横屏上加 100 的底部留白会把窗口顶出屏幕，直接按实际窗高居中
    rect_.y = (screenH_ - rect_.h) / 2;
#endif

    // 越界保护（lua 按 800x600 写死，这里只防跑出屏幕）
    if (rect_.x < 0) rect_.x = 0;
    if (rect_.y < 0) rect_.y = 0;
    if (rect_.x + rect_.w > screenW_) rect_.x = std::max(0, screenW_ - rect_.w);
    if (rect_.y + rect_.h > screenH_) rect_.y = std::max(0, screenH_ - rect_.h);

    SyncControlsToRect();
}

// 拖动后把关闭按钮和菜单按钮的命中框/显示坐标同步到新的 rect_ 位置
void NpcDialog::SyncControlsToRect()
{
    // 关闭按钮：创建关闭按钮1(-5,357) → x = 534-25+(-5) = 504，y = 头像区 + 7
    if (closeBtn_)
    {
        const SDL_Rect& cr = closeBtn_->GetRect();
        closeBtn_->SetBounds(rect_.x + 504, rect_.y + avatarArea_ + 7,
                             cr.w > 0 ? cr.w : 25, cr.h > 0 ? cr.h : 25);
    }
    LayoutMenu();
}

void NpcDialog::LayoutMenu()
{
    // 列表 置坐标(10, 正文高 + 10)（相对窗体），行高 18，列 0 / 275
    const int listX = rect_.x + 10;
    const int listY = rect_.y + avatarArea_ + textH_ + 10;

    for (size_t i = 0; i < items_.size() && i < btnList_.size(); ++i)
    {
        const MenuItem& it = items_[i];
        const int cx = listX + (it.col == 1 ? 275 : 0);
        const int cy = listY + it.row * 18;
        btnList_[i]->SetBounds(cx, cy, 290, 18);
    }
    // 自检/GUI 自动化用：把窗体和每个选项的命中框打出来（GDXY2_NPCDEBUG=1 才打）
    if (getenv("GDXY2_NPCDEBUG") && !items_.empty())
    {
        Log("[NPCMENU] %s rect=(%d,%d %dx%d) textH=%d list=(%d,%d) 行高18\n",
            npcName_.c_str(), rect_.x, rect_.y, rect_.w, rect_.h, textH_, listX, listY);
        for (size_t i = 0; i < items_.size() && i < btnList_.size(); ++i)
        {
            const SDL_Rect& b = btnList_[i]->GetRect();
            Log("[NPCMENU] 选项%d flag=%s 框=(%d,%d %dx%d) 文本=%s\n", (int)i + 1,
                items_[i].flag.c_str(), b.x, b.y, b.w, b.h, items_[i].label.c_str());
        }
    }
}

void NpcDialog::Update(float dt)
{
    if (!open_) return;
    text_.Update(dt);
    if (closeBtn_) closeBtn_->Update();
    for (WasButton* b : btnList_) b->Update();
}

bool NpcDialog::HandleEvent(const SDL_Event& e)
{
    if (!open_ || !r_) return false;

    if (getenv("GDXY2_NPCDEBUG") &&
        (e.type == SDL_MOUSEBUTTONUP || e.type == SDL_MOUSEBUTTONDOWN))
        Log("[NPCEVT] type=%d mx=%d my=%d open=%d\n", (int)e.type,
            (int)e.button.x, (int)e.button.y, open_ ? 1 : 0);

    if (e.type == SDL_KEYDOWN)
    {
        if (e.key.repeat == 0 && e.key.keysym.sym == SDLK_ESCAPE) { Close(); return true; }
        return true;      // 模态：按键全吞
    }

    int mx = -1, my = -1;
    switch (e.type)
    {
    case SDL_MOUSEMOTION:   mx = e.motion.x; my = e.motion.y; break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: mx = e.button.x; my = e.button.y; break;
    case SDL_MOUSEWHEEL:    inputs::Mouse(&mx, &my);      break;
    default: return false;
    }

    // lua 的对话窗口：右键点任意位置直接关闭（不需要对准关闭按钮）
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
    {
        Close();
        return true;
    }

    // lua 允许按住对话窗空白处左键拖动
    if (e.type == SDL_MOUSEMOTION && (dragReady_ || dragging_))
    {
        if (!(e.motion.state & SDL_BUTTON_LMASK))
        {
            dragReady_ = false;
            dragging_ = false;
        }
        else
        {
            const int dx = mx - dragStartX_;
            const int dy = my - dragStartY_;
            if (!dragging_)
            {
                if (dx <= -4 || dx >= 4 || dy <= -4 || dy >= 4)
                {
                    dragging_ = true;
                    dragReady_ = false;
                }
            }
            if (dragging_)
            {
                rect_.x = mx - dragOffX_;
                rect_.y = my - dragOffY_;
                SyncControlsToRect();
            }
            return true;
        }
    }

    // 拖动结束：吞掉弹起，避免误触关闭按钮/菜单/文本链接/无选项关窗
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        if (dragging_)
        {
            dragging_ = false;
            dragReady_ = false;
            return true;
        }
        dragReady_ = false;
    }

    // ① 关闭按钮（lua 创建关闭按钮1：左键弹起 → 父控件置可见(false)）
    if (closeBtn_ && closeBtn_->HandleEventAt(e, mx, my)) return true;

    // ② 菜单按钮（lua _添加按钮.左键弹起 → _发送选项(flag)）
    for (WasButton* b : btnList_)
        if (b->HandleEventAt(e, mx, my)) return true;

    // ②.5 模态：窗口内的左键「按下」也必须吞掉，并作为拖动待命点。
    //   地图的点击行走是在 SDL_MOUSEBUTTONDOWN 触发的（main.cpp 的 2541 段），
    //   原来只有「弹起」在这里处理，按下会 return false 漏下去 → 点面板空白处人物就走了。
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT
        && InRect(rect_, mx, my))
    {
        dragReady_ = true;
        dragging_ = false;
        dragStartX_ = mx;
        dragStartY_ = my;
        dragOffX_ = mx - rect_.x;
        dragOffY_ = my - rect_.y;
        return true;
    }

    // ③ 文本里的 #m(...) 链接（任务追踪.lua:130 文本回调左键弹起 同款）
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        std::string cb;
        if (HitLink(mx, my, &cb) && !cb.empty())
        {
            Log("[NPC] 点文本链接: %s\n", cb.c_str());
            if (OnLink) OnLink(cb);
            return true;
        }
    }

    // ④ 无选项时点窗口（头像区/窗体区）关闭（lua 对话:左键弹起 里 not 是否有选项 分支）
    //   刚打开 250ms 内的弹起不关：打开窗口的那次点击（以及它可能带出的第二次弹起事件）
    //   不能让窗口自己吃掉，否则表现成「点 NPC 一闪就消失」。
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        if (InRect(rect_, mx, my))
        {
            if (SDL_GetTicks() - openTick_ < 250) return true;
            if (!HasOptions()) { Close(); return true; }
            return true;     // 有选项但点空白：不关闭
        }
    }

    // 模态窗口打开期间，所有鼠标按下/弹起/滚轮都必须到这里结束。
    // 即使落在窗口矩形外，也不能继续传给背包、聊天栏或地图形成穿透；
    // MOUSEMOTION 仍放行给指针层更新手型，不触发任何下层点击行为。
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP ||
        e.type == SDL_MOUSEWHEEL)
        return true;
    return false;
}

bool NpcDialog::HitWidget(int mx, int my) const
{
    if (!open_ || !r_) return false;
    if (closeBtn_ && closeBtn_->HitTest(mx, my)) return true;
    for (WasButton* b : btnList_)
        if (b && b->HitTest(mx, my)) return true;
    // 正文里的 #m(...) / #[..$..#] 链接也算对话窗自己的点击目标
    return HitLink(mx, my, nullptr);
}

bool NpcDialog::HitLink(int mx, int my, std::string* out) const
{
    SDL_Rect box = { rect_.x + 10, rect_.y + avatarArea_ + 10, 500, std::max(1, textH_) };
    if (!InRect(box, mx, my)) return false;
    std::string cb;
    if (!text_.HitLink(mx - box.x, my - box.y, &cb) || cb.empty()) return false;
    if (out) *out = cb;
    return true;
}

bool NpcDialog::HoverFinger(int mx, int my) const
{
    if (!open_ || !r_) return false;
    if (closeBtn_ && closeBtn_->HitTest(mx, my)) return true;
    for (WasButton* b : btnList_)
        if (b->HitTest(mx, my)) return true;
    std::string cb;
    return HitLink(mx, my, &cb);
}

void NpcDialog::Render()
{
    if (!open_ || !r_) return;

    // ① 头像：spr:置中心(0, spr.高度-头像区) → 底边贴窗体上沿、左边贴窗口左边
    if (avatar_)
    {
        SDL_Rect clip = { rect_.x, rect_.y, 534, avatarArea_ };
        SDL_RenderSetClipRect(r_, &clip);
#if defined(GDXY2_ANDROID) || defined(GDXY2_IOS)
        // 移动端头像区被压到 150，原图（534x350 这种）若还按底边对齐就只剩半截身子、头被裁掉。
        // 这里等比缩小塞进头像区，水平居中，整张头像都能看见。
        int dw = avatarW_, dh = avatarH_;
        if (dh > avatarArea_ && dh > 0)
        {
            dw = (int)((long long)avatarW_ * avatarArea_ / dh);
            dh = avatarArea_;
        }
        if (dw > 534) dw = 534;
        SDL_Rect dst = { rect_.x + (534 - dw) / 2, rect_.y + avatarArea_ - dh, dw, dh };
        SDL_RenderCopy(r_, avatar_, nullptr, &dst);
#else
        SDL_Rect dst = { rect_.x + 0, rect_.y + avatarArea_ - avatarH_, avatarW_, avatarH_ };
        SDL_RenderCopy(r_, avatar_, nullptr, &dst);
#endif
        SDL_RenderSetClipRect(r_, nullptr);
    }

    // ② 窗体底图拉伸（lua 取拉伸精灵_高度('gires2/0x768937BB.tcp', zg)）
    if (base_) DrawStretch(r_, base_, rect_.x, rect_.y + avatarArea_, 534, formH_);
    else
    {
        UiDraw::Fill(r_, rect_.x, rect_.y + avatarArea_, 534, formH_, 20, 18, 14, 235);
        UiDraw::Frame(r_, rect_.x, rect_.y + avatarArea_, 534, formH_, 187, 165, 75, 255);
    }

    // ③ 正文（文本控件 (10,10,500,100) 相对窗体）
    {
        SDL_Rect clip = { rect_.x + 10, rect_.y + avatarArea_ + 10, 500, std::max(1, textH_) };
        SDL_RenderSetClipRect(r_, &clip);
        text_.Draw(r_, rect_.x + 10, rect_.y + avatarArea_ + 10);
        SDL_RenderSetClipRect(r_, nullptr);
    }

    // ④ 菜单文字（常态绿 / 悬停黄，按下再 -1,-1）
    for (size_t i = 0; i < items_.size() && i < btnList_.size(); ++i)
    {
        WasButton* b = btnList_[i];
        const SDL_Rect& br = b->GetRect();
        const int st = b->StateValue();
        TextStyle ts;
        ts.size = 14;
        ts.bold = false;
        ts.shadow = false;
        ts.color = (st == (int)WasButton::HOVER) ? kMenuHover : kMenuNormal;
        int off = (st == (int)WasButton::PRESSED) ? -1 : 0;
        TextRender::Get().Draw(items_[i].label, br.x + off, br.y + 1 + off, ts);
    }

    // ⑤ 关闭按钮
    if (closeBtn_) closeBtn_->Render();
}
