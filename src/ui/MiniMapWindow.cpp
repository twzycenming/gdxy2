#include "MiniMapWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/utils.hpp"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"

namespace
{
bool ReadLoose(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

const char* kFilterNames[5] = { "全部", "传送", "普通", "任务", "商业" };
} // namespace

MiniMapWindow::MiniMapWindow() = default;

MiniMapWindow::~MiniMapWindow() = default;

bool MiniMapWindow::Init(SDL_Renderer* renderer)
{
    this->renderer = renderer;

    std::vector<uint8_t> bytes;
    if (ReadLoose("gires4/经典红木/窗口底图/小地图底图.tcp", bytes))
        bgFrame_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    bytes.clear();
    if (ReadLoose("gires/scene/point.tca", bytes))
        heroPoint_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    bytes.clear();
    if (ReadLoose("gires/scene/抵达.tcp", bytes))
        destIcon_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    else
        Log("[MINIMAP] 目的地素材缺失: gires/scene/抵达.tcp\n");

    // lua 界面_小地图.lua：分类='传送' 的 NPC 不画名字，画 gires3/button/驿站.tcp
    bytes.clear();
    if (ReadLoose("gires3/button/驿站.tcp", bytes))
        stationIcon_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    closeBtn_.Init(renderer, ResDataPathGbk("ui/gban.tcp").c_str());   // lua 创建关闭按钮1
    closeBtn_.OnClick = [this]() { Close(); };

    for (int i = 0; i < 5; ++i)
    {
        // lua：gires4/水墨书卷/元件按钮/多选框.tcp 帧1 常态 / 帧2 选中；置中心(0,0) 贴左上
        filters_[i].Init(renderer, MultiSelectButton::Style::Checkbox,
                         "gires4/水墨书卷/元件按钮/多选框.tcp", "", "", 30, 28);
        filters_[i].SetSpriteTopLeft(true);
        filters_[i].SetSelected(true, false);
    }
    filters_[0].OnToggle = [this](bool on) {
        filterAll_ = on;
        for (int i = 1; i < 5; ++i) filters_[i].SetSelected(on, false);
        filterTeleport_ = filterNormal_ = filterTask_ = filterBusiness_ = on;
    };
    filters_[1].OnToggle = [this](bool on) { filterTeleport_ = on; };
    filters_[2].OnToggle = [this](bool on) { filterNormal_ = on; };
    filters_[3].OnToggle = [this](bool on) { filterTask_ = on; };
    filters_[4].OnToggle = [this](bool on) { filterBusiness_ = on; };

    Log("[MINIMAP] 初始化 底图=%d 主角点=%d 抵达=%d 关闭=%d\n",
        bgFrame_.GetFrame(0) ? 1 : 0, heroPoint_.GetFrame(0) ? 1 : 0,
        destIcon_.GetFrame(0) ? 1 : 0, closeBtn_.GetRect().w);
    return true;
}

void MiniMapWindow::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
}

void MiniMapWindow::CenterOn(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
    if (thumbW_ > 0 || thumbH_ > 0)
        Layout(w, h, false);
}

bool MiniMapWindow::LoadMapImage(int mapId)
{
    mapImage_.Destroy();
    thumbW_ = thumbH_ = 0;

    char rel[128];
    snprintf(rel, sizeof(rel), "smap/patch_2011/%d.tcp", mapId % 10000);
    std::vector<uint8_t> bytes;
    if (!ReadLoose(rel, bytes)) return false;
    if (!mapImage_.LoadFromMemory(renderer, bytes.data(), bytes.size())) return false;

    const WasFrame* f = mapImage_.GetFrame(0);
    if (!f) return false;
    thumbW_ = f->width;
    thumbH_ = f->height;
    return true;
}

void MiniMapWindow::Layout(int screenW, int screenH, bool centerWindow)
{
    screenW_ = screenW;
    screenH_ = screenH;
    // lua：取拉伸精灵_宽高('…/小地图底图.tcp', 地图.宽度 + 52, 地图.高度 + 64)
    winW_ = thumbW_ + 52;
    winH_ = thumbH_ + 64;

    // lua 打开小地图当前：置坐标((引擎.宽度 - 宽)//2, (引擎.高度 - 高)//2)，没有 max(0) 夹取；
    //   打开小地图预览：不重新居中，沿用上次坐标（初始 0,0）
    if (centerWindow)
    {
        windowX = (screenW - winW_) / 2;
        windowY = (screenH - winH_) / 2;
    }

    SyncChildBounds();
}

// 窗口拖动（UIWindow 只改 windowX/windowY）不会自动带着子控件走，
// 这里每帧比对一次窗口位置，变了就把复选框/关闭按钮按新位置重排
// （只动子控件，不碰窗口自身坐标，所以不能用 Layout —— 那个会把窗口重新居中）。
void MiniMapWindow::SyncChildBounds()
{
    // 位置或窗口尺寸任一变化都要重排：
    //   打开大地图预览/换地图时窗口可能不移动，但 缩略图+52/+64 的窗口尺寸变了，
    //   关闭按钮（x = 宽-25）和底部复选框（y = 高-20）就会停在旧位置。
    if (childBoundsX_ == windowX && childBoundsY_ == windowY &&
        childBoundsW_ == winW_ && childBoundsH_ == winH_) return;

    // lua 创建关闭按钮1(0,5)：x = 宽度 - 25 + 0，y = 5（素材 ui/gban.tcp 24x23）
    closeBtn_.SetBounds(windowX + winW_ - 25, windowY + 5,
                        closeBtn_.GetRect().w, closeBtn_.GetRect().h);

    // lua：创建我的多选按钮(v.."按钮", 27 + k*56 - 56, -20)，命中盒 30x28
    for (int i = 0; i < 5; ++i)
        filters_[i].SetBounds(FilterX(i), FilterY(), 30, 28);

    childBoundsX_ = windowX;
    childBoundsY_ = windowY;
    childBoundsW_ = winW_;
    childBoundsH_ = winH_;
}

bool MiniMapWindow::ToggleCurrent(int mapId, int mapPixelW, int mapPixelH,
                                  float heroTileX, float heroTopTileY,
                                  const std::string& mapName, int screenW, int screenH)
{
    if (!renderer) return false;
    if (IsOpen()) { Close(); return false; }

    mapId_ = mapId;
    mapPixelW_ = std::max(1, mapPixelW);
    mapPixelH_ = std::max(1, mapPixelH);
    mapName_ = mapName;
    previewMode_ = false;
    hasHero_ = true;
    heroX_ = heroTileX;
    heroY_ = heroTopTileY;
    hoverInMap_ = false;              // 重新打开时先清掉上一次残留的悬停坐标
    hasDest_ = false;                 // 重新打开 → 旧路径/目的地不保留
    pathDots_.clear();
    destX_ = destY_ = 0.0f;
    moving_ = false;

    if (!LoadMapImage(mapId))
    {
        thumbW_ = std::min(600, mapPixelW_ / 2);
        thumbH_ = std::min(430, mapPixelH_ / 2);
        Log("[MINIMAP] 缩略图缺失 图%d，使用空白底\n", mapId);
    }
    Layout(screenW, screenH, true);   // 打开小地图当前 → 重新居中
    npcMarks_ = Anim::GetMiniMapNpcs(mapId, std::max(1, mapPixelH_ / 20));
    Open();
    Activate();                       // 小地图在最上层，按键/点击归它，别落到背后的世界地图
    Log("[MINIMAP] 当前地图 图%d %s 窗口=%dx%d @ %d,%d 主角格=%.1f,%.1f\n",
        mapId, mapName.c_str(), winW_, winH_, windowX, windowY, heroX_, heroY_);
    return true;
}

bool MiniMapWindow::OpenPreview(int mapId, int mapPixelW, int mapPixelH,
                                const std::string& mapName, int screenW, int screenH)
{
    if (!renderer) return false;

    mapId_ = mapId;
    mapPixelW_ = std::max(1, mapPixelW);
    mapPixelH_ = std::max(1, mapPixelH);
    mapName_ = mapName;
    previewMode_ = true;
    hasHero_ = false;
    hoverInMap_ = false;              // 重新打开时先清掉上一次残留的悬停坐标
    hasDest_ = false;
    pathDots_.clear();
    destX_ = destY_ = 0.0f;
    moving_ = false;

    if (!LoadMapImage(mapId))
    {
        thumbW_ = std::min(600, mapPixelW_ / 2);
        thumbH_ = std::min(430, mapPixelH_ / 2);
        Log("[MINIMAP] 预览缩略图缺失 图%d，使用空白底\n", mapId);
    }
    Layout(screenW, screenH, false);  // 打开小地图预览 → 不重新居中，沿用上次坐标
    npcMarks_ = Anim::GetMiniMapNpcs(mapId, std::max(1, mapPixelH_ / 20));
    Open();
    Activate();
    Log("[MINIMAP] 预览 图%d %s 窗口=%dx%d @ %d,%d\n",
        mapId, mapName.c_str(), winW_, winH_, windowX, windowY);
    return true;
}

void MiniMapWindow::Update()
{
    closeBtn_.Update();
    for (auto& f : filters_) f.Update();
}

// 主角实时位置（顶部起算的格子坐标，口径同 ToggleCurrent 的 heroX_/heroY_）
void MiniMapWindow::UpdateHeroTile(float heroTileX, float heroTopTileY)
{
    if (!IsOpen()) return;
    hasHero_ = true;
    heroX_ = heroTileX;
    heroY_ = heroTopTileY;
}

void MiniMapWindow::SetMoving(bool moving)
{
    moving_ = moving;
}

// 路径点/目的地（世界像素）→ 小地图区域本地像素（除以缩小比例：× thumb/mapPixel）
void MiniMapWindow::SetPath(bool hasDest, const std::vector<std::pair<float,float>>& dotWorldPx,
                            float destWorldX, float destWorldY)
{
    pathDots_.clear();
    hasDest_ = hasDest;
    if (!hasDest || mapPixelW_ <= 0 || mapPixelH_ <= 0 || thumbW_ <= 0 || thumbH_ <= 0)
    {
        destX_ = destY_ = 0.0f;
        return;
    }

    const float sx = (float)thumbW_ / (float)mapPixelW_;
    const float sy = (float)thumbH_ / (float)mapPixelH_;
    pathDots_.reserve(dotWorldPx.size());
    for (const auto& p : dotWorldPx)
        pathDots_.push_back(std::make_pair(p.first * sx, p.second * sy));
    destX_ = destWorldX * sx;
    destY_ = destWorldY * sy;
}

// lua 地图区域:获得鼠标(x,y)：
//   self.xy = require('GGE.坐标')(x - cx, y - cy) * self.缩小比例
//   self:置提示('X:%d Y:%d', self.xy.x // 20, (self.地图高度 - self.xy.y) // 20)
// 缩小比例 = 坐标(地图.宽 / (小地图.宽 - 52), 地图.高 / (小地图.高 - 64))，
// 而 小地图.宽 - 52 / 小地图.高 - 64 就是缩略图的宽高，所以这里直接用 thumbW_/thumbH_。
// 注意 Y 是 lua 的显示坐标（从地图底边起算），不能写成 rows - floor(...)，两者差 1 格。
bool MiniMapWindow::MapTileAt(int mx, int my, int& gx, int& gy) const
{
    if (mapPixelW_ <= 0 || mapPixelH_ <= 0 || thumbW_ <= 0 || thumbH_ <= 0)
        return false;

    const float px = (float)(mx - MapX()) * (float)mapPixelW_ / (float)thumbW_;
    const float py = (float)(my - MapY()) * (float)mapPixelH_ / (float)thumbH_;
    const int cols = std::max(1, mapPixelW_ / 20);
    const int rows = std::max(1, mapPixelH_ / 20);

    gx = (int)std::floor(px / 20.0f);
    gy = (int)std::floor(((float)mapPixelH_ - py) / 20.0f);
    gx = std::max(0, std::min(gx, cols - 1));
    gy = std::max(0, std::min(gy, rows - 1));
    return true;
}

void MiniMapWindow::DrawMapArea()
{
    const int x = MapX();
    const int y = MapY();

    if (mapImage_.GetFrame(0))
        mapImage_.Render(renderer, x, y);
    else
    {
        UiDraw::Fill(renderer, x, y, thumbW_, thumbH_, 40, 50, 40, 255);
        UiDraw::Frame(renderer, x, y, thumbW_, thumbH_, 120, 120, 120, 255);
    }

    DrawNpcMarks();   // lua 小地图:显示() 先画 NPC 精灵，地图区域的主角点后画

    // lua 地图区域:显示 → if __rol.是否移动 and self.目的地 then 画路径红点 + 抵达标记
    if (moving_ && hasDest_)
    {
        // 路径精灵 = SDL.精灵(0,0,0,4,4):置颜色(255,0,0) → 4x4 纯红方块
        for (const auto& p : pathDots_)
            UiDraw::Fill(renderer, x + (int)p.first, y + (int)p.second, 4, 4, 255, 0, 0, 255);

        // 目标精灵 = gires/scene/抵达.tcp :置中心(9,27) → 左上有 (x - 9, y - 27)
        if (destIcon_.GetFrame(0))
        {
            destIcon_.SetAnchor(Was::Anchor::TopLeft);
            destIcon_.Render(renderer, x + (int)destX_ - 9, y + (int)destY_ - 27);
        }
    }

    if (hasHero_ && mapPixelW_ > 0 && mapPixelH_ > 0 && thumbW_ > 0 && thumbH_ > 0)
    {
        const float mapW = (float)mapPixelW_ / 20.0f;
        const float mapH = (float)mapPixelH_ / 20.0f;
        // 缩略图和工程世界坐标都是"y 从顶部往下"，heroY_ 已按这个口径传进来
        // （信息栏/寻路用的是 lua 显示坐标：y 从底部数，换算见 main.cpp ToggleMiniMap）
        const int px = x + (int)(heroX_ / mapW * thumbW_);
        const int py = y + (int)(heroY_ / mapH * thumbH_);
        if (heroPoint_.GetFrame(0))
        {
            heroPoint_.SetAnchor(Was::Anchor::FrameCenter);   // lua 主角精灵:置中心(5,5)
            heroPoint_.Render(renderer, px, py);
        }
        else
        {
            UiDraw::Fill(renderer, px - 2, py - 2, 5, 5, 255, 80, 40, 255);
        }
    }
}

// lua 地图区域:获得鼠标 → 置提示('X:%d Y:%d', x // 20, (地图高度 - y) // 20)
// 单独抽出来，由 main 在自绘鼠标指针之后调用，保证提示框压住指针（lua 提示层在鼠标层之上）。
void MiniMapWindow::RenderHoverTip()
{
    if (!isOpen || !renderer || !hoverInMap_) return;

    int gx = 0, gy = 0;
    if (!MapTileAt(hoverX_, hoverY_, gx, gy)) return;

    char buf[64];
    snprintf(buf, sizeof(buf), "X:%d Y:%d", gx, gy);
    TextStyle ts;
    ts.size   = 12;
    ts.color  = SDL_Color{ 235, 225, 180, 255 };
    ts.shadow = true;
    int tw = 0, th = 0;
    TextRender::Get().Measure(buf, ts.size, false, &tw, &th);
    // 横向优先放鼠标左侧；纵向优先放上方，顶部放不下再翻到下方
    const int boxW = tw + 6;
    const int boxH = th + 4;
    const int bx = UiDraw::TipX(hoverX_, boxW, screenW_, 8);
    const int by = UiDraw::TipY(hoverY_, boxH, screenH_, false, 10);
    UiDraw::Fill(renderer, bx, by, boxW, boxH, 0, 0, 0, 160);
    TextRender::Get().Draw(buf, bx + 3, by + 2, ts);
}

// lua 界面_小地图.lua「载入」+「刷新npc显示」：
//   xy = GGE.坐标(v.x,v.y) // 地图区域.缩小比例
//   分类 普通/任务/商业 → 分别用绿/黄/青名字精灵，其它白色
//   分类 传送 → gires3/button/驿站.tcp，置中心(-xy.x-15, -xy.y-15)
void MiniMapWindow::DrawNpcMarks()
{
    if (npcMarks_.empty() || mapPixelW_ <= 0 || mapPixelH_ <= 0 ||
        thumbW_ <= 0 || thumbH_ <= 0) return;

    const float cols = std::max(1.0f, (float)mapPixelW_ / 20.0f);
    const float rows = std::max(1.0f, (float)mapPixelH_ / 20.0f);
    const int   x    = MapX();
    const int   y    = MapY();

    TextStyle st;
    st.size   = 12;
    st.bold   = true;
    st.shadow = true;

    for (const auto& m : npcMarks_)
    {
        if (!CategoryVisible(m.category)) continue;

        const int mx = x + (int)(m.tileX / cols * (float)thumbW_);
        const int my = y + (int)(m.tileY / rows * (float)thumbH_);

        if (m.category == "传送")
        {
            if (stationIcon_.GetFrame(0))
                stationIcon_.Render(renderer, mx + 15, my + 15);
            continue;
        }

        st.color = SDL_Color{255, 255, 255, 255};
        if      (m.category == "普通") st.color = SDL_Color{  0, 255,   0, 255};
        else if (m.category == "任务") st.color = SDL_Color{255, 255,   0, 255};
        else if (m.category == "商业") st.color = SDL_Color{  0, 255, 255, 255};

        int tw = 0, th = 0;
        TextRender::Get().Measure(m.name, st.size, st.bold, &tw, &th);
        // 置中心(-xy.x - 26 + (npc.宽度 // 2), -xy.y - 32 + 6)
        //   → 左上角 = 地图区域左上 + xy - (宽/2, 6)
        TextRender::Get().Draw(m.name, mx - tw / 2, my - 6, st);
    }
}

bool MiniMapWindow::CategoryVisible(const std::string& category) const
{
    if (category == "传送") return filterTeleport_;
    if (category == "普通") return filterNormal_;
    if (category == "任务") return filterTask_;
    if (category == "商业") return filterBusiness_;
    return false;
}

void MiniMapWindow::DrawFilters()
{
    // lua：创建文本(v.."文本", 47 + k*56 - 56, -18, 50, 14) + __res.F50（simsun 12 号粗体）
    TextStyle st;
    st.size = 12;
    st.bold = true;
    st.color = SDL_Color{255, 255, 255, 255};
    st.shadow = true;

    for (int i = 0; i < 5; ++i)
    {
        filters_[i].Render();
        TextRender::Get().Draw(kFilterNames[i],
            windowX + 47 + i * 56, FilterTextY(), st);
    }
}

void MiniMapWindow::Render()
{
    if (!isOpen || !renderer) return;

    SyncChildBounds();   // 拖动窗口后复选框/关闭按钮要跟着窗口走

    // 自检钩子：GDXY2_MMHOVER="窗口内x,y" 强行把悬停坐标放到指定点（截图看提示用）
    {
        static bool hoverInit = false;
        if (!hoverInit) {
            hoverInit = true;
            if (const char* hv = std::getenv("GDXY2_MMHOVER")) {
                int fx = 0, fy = 0;
                if (sscanf(hv, "%d,%d", &fx, &fy) == 2) {
                    hoverInMap_ = true; hoverX_ = fx; hoverY_ = fy;
                }
            }
        }
    }

    if (bgFrame_.GetFrame(0))
        UiDraw::NineSlice(renderer, bgFrame_.GetFrame(0)->tex,
                          bgFrame_.GetFrame(0)->width, bgFrame_.GetFrame(0)->height,
                          windowX, windowY, winW_, winH_, 50);   // lua 资源.lua：四边各 50
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, winW_, winH_, 35, 28, 18, 240);
        UiDraw::Frame(renderer, windowX, windowY, winW_, winH_, 180, 150, 90, 255);
    }

    DrawMapArea();
    DrawFilters();
    closeBtn_.Render();
}

bool MiniMapWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    const int mx = (e.type == SDL_MOUSEMOTION) ? e.motion.x :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.x : -1;
    const int my = (e.type == SDL_MOUSEMOTION) ? e.motion.y :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.y : -1;

    // 左键落点在小地图窗内 → 本次按下/抬起都归小地图处理。
    // 否则小地图在地图区域上的按下会返回 false，事件被背后的世界地图接走并激活，
    // 抬起时小地图已不活动，点击就“穿透”到世界地图了。
    bool pressRelease = false;
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(e.button.x, e.button.y))
    {
        pressInMiniMap_ = true;
        KeepPendingDrag();     // 边框空白可以拖窗；地图区域 IsDragArea 里已经排除
    }
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        pressInMiniMap_)
        consumed = true;
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
        pressInMiniMap_)
    {
        pressRelease = true;      // 等地图点击逻辑跑完再收口，避免提前把 consumed 置真
        pressInMiniMap_ = false;
    }

    // 地图区域悬停（lua 地图区域:获得鼠标）：只要窗口开着就跟踪，
    // 不依赖“窗口是否激活”，否则未点过窗口时提示永远不刷新。
    if (mx >= 0 && my >= 0)
    {
        hoverX_ = mx; hoverY_ = my;
        hoverInMap_ = (mx >= MapX() && mx < MapX() + thumbW_ &&
                       my >= MapY() && my < MapY() + thumbH_);
    }
    else if (e.type == SDL_MOUSEMOTION || e.type == SDL_WINDOWEVENT)
    {
        hoverInMap_ = false;
    }

    if (!IsActive()) return consumed;

    SyncChildBounds();   // 拖动途中（同一帧里 UIWindow 已改 windowX/Y）就让命中盒跟上
    consumed |= closeBtn_.HandleEvent(e);

    for (auto& f : filters_)
    {
        if (mx >= 0 && my >= 0)
            consumed |= f.HandleEventAt(e, mx, my);
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        if (!consumed && pressRelease &&
            mx >= MapX() && mx < MapX() + thumbW_ &&
            my >= MapY() && my < MapY() + thumbH_)
        {
            int gx = 0, gy = 0;
            MapTileAt(mx, my, gx, gy);   // 与 lua 获得鼠标共用同一套反算
            Log("[MINIMAP] 点击地图 图%d 格(%d,%d)\n", mapId_, gx, gy);
            if (OnNavigate) OnNavigate(mapId_, gx, gy);
            consumed = true;
        }
    }
    if (pressRelease) consumed = true;   // 在小地图内按下并抬起：不再让世界地图/地图层收到这次点击
    return consumed;
}

bool MiniMapWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + winW_ &&
           my >= windowY && my < windowY + winH_;
}

bool MiniMapWindow::IsDragArea(int mx, int my) const
{
    // 过滤多选框叠在地图下沿，不参与拖动
    if (!(mx >= windowX && mx < windowX + winW_ &&
          my >= windowY && my < windowY + winH_))
        return false;

    // 地图区域用于点击寻路 / Ctrl 移动，不参与拖动
    if (thumbW_ > 0 && thumbH_ > 0 &&
        mx >= MapX() && mx < MapX() + thumbW_ &&
        my >= MapY() && my < MapY() + thumbH_)
        return false;

    // 子控件（关闭按钮、过滤多选框）自己吃点击，不拖动窗口
    const SDL_Rect& cr = closeBtn_.GetRect();
    if (mx >= cr.x && mx < cr.x + cr.w && my >= cr.y && my < cr.y + cr.h)
        return false;
    for (int i = 0; i < 5; ++i)
    {
        const SDL_Rect& fr = filters_[i].GetRect();
        if (mx >= fr.x && mx < fr.x + fr.w && my >= fr.y && my < fr.y + fr.h)
            return false;
    }

    // lua 窗口：非地图、非控件的边框区域都能拖动（顶边 / 左右 / 底边）
    return true;
}
void MiniMapWindow::OnMove()
{
    // 拖动窗口：关闭按钮 + 5 个筛选框跟着走
    SyncChildBounds();
}
