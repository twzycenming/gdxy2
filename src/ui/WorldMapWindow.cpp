#include "WorldMapWindow.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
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

// lua 界面_世界地图.lua:84-128 原始坐标 / 偏移规则
struct WorldMapCityRow
{
    const char* name;
    int id;
    int x;
    int y;
    bool big;       // lua 里名称较长、按钮向左/向上偏移
    bool mid;       // 中间偏移 +15
};

const WorldMapCityRow kCities[] = {
    { "方寸后山", 1136, 29, 159, false, false },
    { "广寒宫", 1114, 41, 49, false, false },
    { "瑶池", 1201, 51, 89, false, false },
    { "天宫", 1111, 81, 112, false, false },
    { "方寸山", 1135, 57, 184, false, false },
    { "长寿村", 1070, 63, 214, false, false },
    { "长寿村外", 1091, 41, 264, false, false },
    { "普陀山", 1140, 33, 383, false, false },
    { "蟠桃园", 1198, 104, 41, false, false },
    { "御马监", 1199, 126, 91, false, false },
    { "狮驼岭", 1131, 171, 394, false, true },
    { "大唐边境", 1173, 181, 364, false, true },
    { "四圣庄", 101295, 201, 331, false, true },
    { "万寿山", 101299, 213, 299, false, true },
    { "蟠桃园后", 1217, 110, 61, false, false },
    { "白骨山", 101300, 230, 271, false, true },
    { "北俱芦洲", 1174, 296, 98, false, false },
    { "凤巢", 1186, 272, 77, false, false },
    { "灵兽村", 101349, 301, 55, false, false },
    { "修罗古城", 101381, 331, 36, false, false },
    { "龙窟", 1177, 371, 67, false, false },
    { "五庄观", 1146, 293, 301, true, false },
    { "斧头帮", 1203, 272, 336, true, false },
    { "五指山", 1194, 270, 362, true, false },
    { "洛阳城", 1236, 346, 407, true, false },
    { "大唐境内", 1110, 340, 368, true, false },
    { "长安城", 1001, 376, 301, true, false },
    { "大雁塔", 1004, 355, 276, true, false },
    { "化生寺", 1002, 400, 251, true, false },
    { "皇宫", 1003, 440, 279, true, false },
    { "长安东", 1193, 470, 346, true, false },
    { "轮回司", 1125, 439, 432, false, false },
    { "地府", 1122, 485, 458, false, false },
    { "地狱迷宫", 1129, 505, 423, false, false },
    { "兰若寺", 101395, 553, 456, false, false },
    { "地下鬼岛", 1466, 541, 384, false, false },
    { "珊瑚海岛", 1213, 534, 349, false, false },
    { "东海渔村", 1208, 525, 319, false, false },
    { "海底迷宫", 1118, 518, 267, false, false },
    { "龙宫", 1116, 516, 237, false, false },
    { "傲来国", 1092, 496, 149, false, false },
    { "女儿村", 1142, 545, 116, false, false },
};
const int kCityCount = (int)(sizeof(kCities) / sizeof(kCities[0]));
} // namespace

WorldMapWindow::WorldMapWindow() = default;
WorldMapWindow::~WorldMapWindow() = default;

bool WorldMapWindow::Init(SDL_Renderer* renderer)
{
    this->renderer = renderer;

    std::vector<uint8_t> bytes;
    if (ReadLoose("gires3/worldmap/世界地图.tcp", bytes))
        bg_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    bytes.clear();
    if (ReadLoose("gires3/worldmap/当前位置.tcp", bytes))
    {
        currentPos_.LoadFromMemory(renderer, bytes.data(), bytes.size());
        currentPos_.SetAnchor(Was::Anchor::FrameCenter);
        currentPos_.SetLoop(true);
        currentPos_.Play();
    }

    closeBtn_.Init(renderer, ResDataPathGbk("gires3/button/close.tcp").c_str());
    closeBtn_.OnClick = [this]() { Close(); };

    cityButtons_.resize(kCityCount);
    cityLoaded_.resize(kCityCount, false);
    cityW_.resize(kCityCount, 0);
    cityH_.resize(kCityCount, 0);
    for (int i = 0; i < kCityCount; ++i)
    {
        const std::string path = ResDataPathGbk(
            (std::string("gires3/worldmap/") + kCities[i].name + ".tcp").c_str());
        cityButtons_[i].reset(new WasButton());
        cityLoaded_[i] = cityButtons_[i]->Init(renderer, path.c_str());
        // lua 按钮:设置按钮精灵 用的是 tcp 原始帧尺寸，没有缩放
        if (cityLoaded_[i])
        {
            const SDL_Rect& nr = cityButtons_[i]->GetRect();
            cityW_[i] = nr.w;
            cityH_[i] = nr.h;
        }
        cityButtons_[i]->OnClick = [this, i]() {
            if (OnCity) OnCity(kCities[i].id, kCities[i].name);
        };
    }

    Log("[WORLDMAP] 初始化 底图=%d 当前位置=%d 城市=%d/%d\n",
        bg_.GetFrame(0) ? 1 : 0, currentPos_.GetFrame(0) ? 1 : 0,
        (int)std::count(cityLoaded_.begin(), cityLoaded_.end(), true), kCityCount);
    return bg_.GetFrame(0) != nullptr;
}

void WorldMapWindow::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
}

void WorldMapWindow::CenterOn(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
    Layout();
    UpdateCurrentPos();
}

void WorldMapWindow::Layout()
{
    windowX = (screenW_ - kW) / 2;
    windowY = (screenH_ - kH) / 2;
    windowX = std::max(0, windowX);
    windowY = std::max(0, windowY);

    LayoutWidgets();
}

// 只按当前 windowX/windowY 摆子控件（拖动时用，不重新居中）
void WorldMapWindow::LayoutWidgets()
{
    // lua: 世界地图:创建按钮('关闭按钮', -50, 20)，close.tcp 原始 24x24
    int cw = closeBtn_.GetRect().w, ch = closeBtn_.GetRect().h;
    if (cw <= 0) cw = 24;
    if (ch <= 0) ch = 24;
    closeBtn_.SetBounds(windowX + kW - 50, windowY + 20, cw, ch);

    for (int i = 0; i < kCityCount; ++i)
    {
        const WorldMapCityRow& c = kCities[i];
        int bx = windowX + c.x - 2;
        int by = windowY + c.y;
        if (c.big)
        {
            bx = windowX + c.x - 30;
            by = windowY + c.y - 38;
        }
        else if (c.mid)
        {
            bx = windowX + c.x - 30;
            by = windowY + c.y - 23;
        }
        // lua 按 tcp 原始尺寸创建按钮；这里只摆位置，不再强行拉成 96x37
        const int bw = cityLoaded_[i] && cityW_[i] > 0 ? cityW_[i] : 96;
        const int bh = cityLoaded_[i] && cityH_[i] > 0 ? cityH_[i] : 37;
        cityButtons_[i]->SetBounds(bx, by, bw, bh);
    }
}

void WorldMapWindow::OnMove()
{
    LayoutWidgets();
    UpdateCurrentPos();      // 当前所在城的箭头也跟着窗口走
}

void WorldMapWindow::UpdateCurrentPos()
{
    int found = -1;
    for (int i = 0; i < kCityCount; ++i)
        if (kCities[i].id == currentMapId_) { found = i; break; }
    if (found < 0 && !currentMapName_.empty())
        for (int i = 0; i < kCityCount; ++i)
            if (currentMapName_ == kCities[i].name) { found = i; break; }

    if (found < 0)
        return;
    const SDL_Rect& rc = cityButtons_[found]->GetRect();
    currentPosX_ = rc.x + rc.w / 2;
    currentPosY_ = rc.y + rc.h / 2;
}

void WorldMapWindow::Toggle(int screenW, int screenH, int currentMapId, const std::string& currentMapName)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen()) { Close(); return; }

    currentMapId_ = currentMapId;
    currentMapName_ = currentMapName;
    Layout();
    UpdateCurrentPos();
    Open();
}

void WorldMapWindow::Update()
{
    if (!IsOpen()) return;
    closeBtn_.Update();
    for (auto& b : cityButtons_) if (b) b->Update();
    currentPos_.Update();
}

void WorldMapWindow::Render()
{
    if (!IsOpen() || !renderer) return;

    if (bg_.GetFrame(0))
        bg_.Render(renderer, windowX, windowY);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kW, kH, 40, 34, 24, 245);
        UiDraw::Frame(renderer, windowX, windowY, kW, kH, 180, 150, 90, 255);
    }

    TextStyle st;
    st.size = 15;
    st.color = SDL_Color{255, 240, 200, 255};
    st.align = TextAlign::Center;
    st.shadow = true;

    for (int i = 0; i < kCityCount; ++i)
    {
        if (cityLoaded_[i] && cityButtons_[i])
            cityButtons_[i]->Render();
        else
        {
            const SDL_Rect& rc = cityButtons_[i]->GetRect();
            TextRender::Get().DrawIn(kCities[i].name, rc, st);
        }
    }

    if (currentPos_.GetFrame(0))
        currentPos_.Render(renderer, currentPosX_, currentPosY_);

    closeBtn_.Render();
}

bool WorldMapWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;
    if (!IsActive()) return consumed;

    consumed |= closeBtn_.HandleEvent(e);

    const int mx = (e.type == SDL_MOUSEMOTION) ? e.motion.x :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.x : -1;
    const int my = (e.type == SDL_MOUSEMOTION) ? e.motion.y :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.y : -1;

    // 城市贴图是 96x37 的大图，透明边缘互相覆盖；lua 用「检查点」只命中不透明像素。
    // 这里改成点击时选中心距离最近的城名，避免透明区域把点击抢到别的城市。
    if (e.type == SDL_MOUSEMOTION)
    {
        for (auto& b : cityButtons_) if (b) consumed |= b->HandleEvent(e);
        return consumed;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (mx >= windowX && mx < windowX + kW && my >= windowY && my < windowY + kH)
            consumed = true;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        int best = -1;
        int bestDist = 999999;
        for (int i = 0; i < kCityCount; ++i)
        {
            if (!cityButtons_[i]) continue;
            const SDL_Rect& rc = cityButtons_[i]->GetRect();
            const int cx = rc.x + rc.w / 2;
            const int cy = rc.y + rc.h / 2;
            const int dx = mx - cx, dy = my - cy;
            const int d = dx * dx + dy * dy;
            if (d < bestDist) { bestDist = d; best = i; }
        }
        // 只接受落在城市按钮附近（约半个按钮宽高）
        if (best >= 0 && bestDist <= 55 * 55)
        {
            Log("[WORLDMAP] 点击城市 %s id=%d\n", kCities[best].name, kCities[best].id);
            if (OnCity) OnCity(kCities[best].id, kCities[best].name);
            consumed = true;
        }
    }
    return consumed;
}

bool WorldMapWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW &&
           my >= windowY && my < windowY + kH;
}

bool WorldMapWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；地图上的地点点击自己认领按下
    return IsInWindow(mx, my);
}
