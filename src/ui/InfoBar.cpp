#include "InfoBar.h"
#include "InputScale.h"
#include "MobileSafeArea.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/utils.hpp"
#include "res/Image.h"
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

bool LoadWas(SDL_Renderer* r, const char* rel, Was& out, const char* tag)
{
    std::vector<uint8_t> bytes;
    if (!ReadLoose(rel, bytes))
    {
        Log("[INFOBAR] 素材缺失: %s（%s）\n", rel, tag);
        return false;
    }
    if (!out.LoadFromMemory(r, bytes.data(), bytes.size()))
    {
        Log("[INFOBAR] 素材解析失败: %s（%s）\n", rel, tag);
        return false;
    }
    return true;
}
} // namespace

InfoBar::InfoBar() = default;

bool InfoBar::Init(SDL_Renderer* renderer, int screenW, int screenH)
{
    r_ = renderer;
    screenW_ = screenW;
    screenH_ = screenH;

    LoadWas(r_, "gires2/0xCA7D8BEC.tcp", bg_, "信息栏底图");
    LoadWas(r_, "gires2/0xD46E8931.tcp", infoIcon_, "信息键");

    mapBtn_.Init(r_, ResDataPathGbk("gires2/0x2091E1E4.tcp").c_str());
    // 缩略图：素材原本只画成静态图标，这里做成和「当前地图」同款 11x11 三态按钮
    thumbBtn_.Init(r_, ResDataPathGbk("gires2/0x2091E1E4.tcp").c_str());
    worldBtn_.Init(r_, ResDataPathGbk("gires2/0x2091E1E4.tcp").c_str());
    mallBtn_.Init(r_, ResDataPathGbk("gires4/通用/坐标栏/多宝入口.tcp").c_str());
    assistBtn_.Init(r_, ResDataPathGbk("gires4/经典红木/元件按钮/小按钮.tcp").c_str());
    partnerBtn_.Init(r_, ResDataPathGbk("gires4/经典红木/元件按钮/小按钮.tcp").c_str());
    // ★ 素材原始尺寸 117x23（长条按钮），直接缩放成 25x21 会把两端的圆角/边框挤扁 —— 看着就是"变形"。
    //   改成九宫格拉伸：左右各保留 8px 装饰边（圆角、木纹端头）原样，只有中间平木纹被压窄。
    //   边框参数 8 会被 UiDraw::NineSlice 自动夹到 min(texW/2, texH/2, w/2, h/2)，小尺寸也不会越界。
    partnerBtn_.SetStretch(true, 8);
    Log("[INFOBAR] 伙伴按钮素材原始尺寸 %dx%d（九宫格拉伸 border=8）\n",
        partnerBtn_.GetRect().w, partnerBtn_.GetRect().h);

    ApplySafeOffset();   // 先算偏移，再设按钮坐标（命中判定用同一套坐标）
    LayoutButtons();

    mapBtn_.OnClick = [this]() { if (OnOpenMiniMap) OnOpenMiniMap(); };
    thumbBtn_.OnClick = [this]() { if (OnOpenMapThumb) OnOpenMapThumb(); };
    worldBtn_.OnClick = [this]() { if (OnOpenWorldMap) OnOpenWorldMap(); };
    mallBtn_.OnClick = [this]() { if (OnOpenMall) OnOpenMall(); };
    assistBtn_.OnClick = [this]() { if (OnOpenAssist) OnOpenAssist(); };
    partnerBtn_.OnClick = [this]() { if (OnOpenPartner) OnOpenPartner(); };

    const bool ok = bg_.GetFrame(0) != nullptr;
    Log("[INFOBAR] 初始化 底图=%d 当前地图=%d 缩略图=%d 世界地图=%d 商城=%d 伙伴=%d（「助」已移除）\n",
        ok ? 1 : 0, mapBtn_.GetRect().w, thumbBtn_.GetRect().w, worldBtn_.GetRect().w,
        mallBtn_.GetRect().w, partnerBtn_.GetRect().w);
    return ok;
}

void InfoBar::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
}

// 移动端安全区偏移：iPhone 横屏左上角被刘海/圆角遮挡，整条信息栏往右挪一点。
//   纵向不动（offY_ 恒为 0）：PC 端这条信息栏就贴在 y=0，右上的人物头像面板也是 y=0，
//   这里要是再往下让安全区，两边就错开一截，真机上看着像"左上偏低"。
//   PC 与安卓 ui::SafeLeft() 恒为 0，横向坐标与原来完全一致。
void InfoBar::ApplySafeOffset()
{
    offX_ = ui::SafeLeft();
    offY_ = 0;
    LayoutButtons();     // 5 个入口按钮跟着一起挪（否则只有文字/图标动、按钮不动）
}

// 5 个入口按钮：坐标全部以 offX_/offY_ 为基准（和 DrawText/DrawStaticIcons 同一口径），
//   安全区一变（启动时、移动端「边距调节」拖滑块时）就要重新摆一遍。
void InfoBar::LayoutButtons()
{
    mapBtn_.SetBounds(108+offX_, 25+offY_, 11, 11);      // 当前地图（小地图）
    thumbBtn_.SetBounds(116+offX_, 1+offY_, 11, 11);     // 缩略图（圆形地图框弹窗）
    worldBtn_.SetBounds(112+offX_, 13+offY_, 11, 11);    // 世界地图（大地图）
    mallBtn_.SetBounds(140+offX_, 0+offY_, 32, 32);      // 游戏商城
    // 「助」（召唤账号其他角色）按钮已按需求删除：不再摆位，也不参与渲染/命中。
    partnerBtn_.SetBounds(1+offX_, 50+offY_, 25, 21);    // 邀请伙伴加入（伙伴）
}

void InfoBar::SetWorld(int mapId, const std::string& mapName, int tileX, int luaTileY)
{
    mapId_ = mapId;
    mapName_ = mapName;
    tileX_ = tileX;
    tileY_ = luaTileY;
}

void InfoBar::Update()
{
    mapBtn_.Update();
    thumbBtn_.Update();
    worldBtn_.Update();
    mallBtn_.Update();
    partnerBtn_.Update();
}

void InfoBar::Render()
{
    if (!r_) return;

    if (bg_.GetFrame(0))
        bg_.Render(r_, offX_, offY_);
    else
        UiDraw::Fill(r_, offX_, offY_, 139, 53, 18, 18, 18, 210);

    DrawText();
    DrawStaticIcons();

    mapBtn_.Render();
    worldBtn_.Render();
    mallBtn_.Render();
    partnerBtn_.Render();

    DrawSmallButtonLabel(partnerBtn_, "伙");
}

void InfoBar::DrawText()
{
    if (!r_) return;

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{255, 255, 255, 255};
    st.align = TextAlign::Center;
    st.shadow = true;

    const std::string name = mapName_.empty() ? "未知" : mapName_;
    SDL_Rect nameBox = { 38+offX_, 6+offY_, 66, 16 };
    TextRender::Get().DrawIn(name, nameBox, st);

    char coord[64];
    snprintf(coord, sizeof(coord), "%d,%d", tileX_, tileY_);
    SDL_Rect coordBox = { 38+offX_, 24+offY_, 66, 18 };
    TextRender::Get().DrawIn(coord, coordBox, st);
}

void InfoBar::DrawStaticIcons()
{
    if (!r_) return;
    thumbBtn_.Render();     // 缩略图按钮（取代原来的静态图标，可悬停/按下/点击）
    if (infoIcon_.GetFrame(0))
        infoIcon_.Render(r_, 122+offX_, 1+offY_);
}

void InfoBar::DrawSmallButtonLabel(const WasButton& btn, const std::string& text)
{
    if (!r_) return;
    const SDL_Rect& rc = btn.GetRect();
    TextStyle st;
    st.size = 13;
    st.color = SDL_Color{187, 165, 75, 255};
    st.align = TextAlign::Center;
    st.shadow = true;
    TextRender::Get().DrawIn(text, rc, st);
}

void InfoBar::RenderTip()
{
    if (!r_) return;

    int mx = 0, my = 0;
    inputs::Mouse(&mx, &my);
    if (mx <= 0 && my <= 0) return;

    std::string tip;
    if (mapBtn_.HitTest(mx, my))       tip = "当前地图";
    else if (worldBtn_.HitTest(mx, my)) tip = "世界地图";
    else if (mallBtn_.HitTest(mx, my))  tip = "游戏商城";
    else if (partnerBtn_.HitTest(mx, my)) tip = "邀请伙伴加入";
    else if (thumbBtn_.HitTest(mx, my)) tip = "缩略图";
    else if (mx >= 122+offX_ && mx < 136+offX_ && my >= 1+offY_ && my < 36+offY_) tip = "信息";

    if (tip.empty()) return;

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{255, 245, 210, 255};
    st.shadow = true;
    int tw = 0, th = 0;
    TextRender::Get().Measure(tip, st.size, false, &tw, &th);

    // 横向优先放到鼠标左侧；纵向优先放下方，底部放不下翻到上方
    const int boxW = tw + 10;
    const int boxH = th + 10;
    int x = UiDraw::TipX(mx, boxW, screenW_);
    int y = UiDraw::TipY(my, boxH, screenH_, true, 8, 18);

    UiDraw::Fill(r_, x, y, boxW, boxH, 0, 0, 0, 200);
    UiDraw::Frame(r_, x, y, boxW, boxH, 200, 180, 120, 255);
    TextRender::Get().Draw(tip, x + 5, y + 5, st);
}

bool InfoBar::HandleEvent(const SDL_Event& e)
{
    bool consumed = false;
    consumed |= mapBtn_.HandleEvent(e);
    consumed |= thumbBtn_.HandleEvent(e);
    consumed |= worldBtn_.HandleEvent(e);
    consumed |= mallBtn_.HandleEvent(e);
    consumed |= partnerBtn_.HandleEvent(e);
    return consumed;
}

bool InfoBar::HoverAny(int mx, int my) const
{
    return mapBtn_.HitTest(mx, my) || thumbBtn_.HitTest(mx, my) || worldBtn_.HitTest(mx, my) ||
           mallBtn_.HitTest(mx, my) || partnerBtn_.HitTest(mx, my);
}
