#include "ui/GmWindow.h"
#include "InputScale.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/NoticeWindow.h"
#include "core/DatabaseInit.hpp"
#include "core/GmAdmin.hpp"
#include "core/ItemStore.hpp"
#include "core/IniConfig.h"   // 记住上次选中的地图号（gdxy2.ini [GM] MapLastNew/MapLastOld）
#include "core/MapUtil.hpp"   // MapPathById：跳图前先确认本地真有这张 .map
#include "res/WdfManager.hpp" // 任意 WDF 全部哈希导出为 .tcp
#include "utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
// 下拉列表：固定一屏 5 行，不翻页，滚轮逐行滚动
const int kComboRows  = 5;
const int kComboRowH  = 22;

bool InRect(const SDL_Rect& r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}
}

GmWindow::GmWindow() = default;

GmWindow::~GmWindow()
{
    stealthNpcCheck_.reset();
    jumpBorderCheck_.reset();
    animBorderCheck_.reset();
    mapFxCheck_.reset();
    maskBorderCheck_.reset();
    obstacleCheck_.reset();
    mapGotoBtn_.reset();
    reincBtn_.reset();
    qs3Btn_.reset();
    summonReincBtn_.reset();
    divineBtn_.reset();
    addLevelBtn_.reset();
    expBtn_.reset();
    savePointsBtn_.reset();
    addBtn_.reset();
    resetBtn_.reset();
    xianyuBtn_.reset();
    level180Btn_.reset();
    healBtn_.reset();
    gearBtn_.reset();
    closeBtn_.reset();
    exportBtn_.reset();
    wdfBox_.reset();
    qtyBox_.reset();
    itemBox_.reset();
}

bool GmWindow::Init(SDL_Renderer* r, RoleInfo* role, int screenW, int screenH)
{
    r_ = r;
    role_ = role;
    screenW_ = screenW;
    screenH_ = screenH;

    if (!closeBtn_)
    {
        const char* btn = "gires4/经典红木/元件按钮/按钮.tcp";

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        gearBtn_.reset(new MultiSelectButton());
        gearBtn_->Init(r, MultiSelectButton::Style::Button, btn, "GM神装(6件)", "", 160, 26);
        gearBtn_->OnClick = [this]() { DoGear(); };

        healBtn_.reset(new MultiSelectButton());
        healBtn_->Init(r, MultiSelectButton::Style::Button, btn, "补满气血魔法", "", 150, 26);
        healBtn_->OnClick = [this]() { DoHeal(); };

        level180Btn_.reset(new MultiSelectButton());
        level180Btn_->Init(r, MultiSelectButton::Style::Button, btn, "升到180级", "", 150, 26);
        level180Btn_->OnClick = [this]() { DoLevel(); };

        xianyuBtn_.reset(new MultiSelectButton());
        xianyuBtn_->Init(r, MultiSelectButton::Style::Button, btn, "仙玉+10万", "", 170, 26);
        xianyuBtn_->OnClick = [this]() { DoXianYu(); };

        resetBtn_.reset(new MultiSelectButton());
        resetBtn_->Init(r, MultiSelectButton::Style::Button, btn, "活动次数清零", "", 150, 26);
        resetBtn_->OnClick = [this]() { DoReset(); };

        addBtn_.reset(new MultiSelectButton());
        addBtn_->Init(r, MultiSelectButton::Style::Button, btn, "添加物品", "", 150, 26);
        addBtn_->OnClick = [this]() { DoAddItem(); };

        savePointsBtn_.reset(new MultiSelectButton());
        savePointsBtn_->Init(r, MultiSelectButton::Style::Button, btn, "保存加点", "", 118, 26);
        savePointsBtn_->OnClick = [this]() { DoSavePoints(); };

        expBtn_.reset(new MultiSelectButton());
        expBtn_->Init(r, MultiSelectButton::Style::Button, btn, "+10万经验", "", 118, 26);
        expBtn_->OnClick = [this]() { DoAddExp(); };

        addLevelBtn_.reset(new MultiSelectButton());
        addLevelBtn_->Init(r, MultiSelectButton::Style::Button, btn, "+等级", "", 118, 26);
        addLevelBtn_->OnPress = [this]() {
            addLevelHoldTick_ = 0;
            DoAddLevel(true);
        };
        addLevelBtn_->OnHold = [this]() {
            addLevelHoldTick_ += 50;
            if (addLevelHoldTick_ < 150) return;
            addLevelHoldTick_ = 0;
            DoAddLevel(false);
        };
        addLevelBtn_->OnClick = nullptr;   // 按下/按住已经处理，避免松开再升一级

        reincBtn_.reset(new MultiSelectButton());
        reincBtn_->Init(r, MultiSelectButton::Style::Button, btn, "+转生", "", 118, 26);
        reincBtn_->OnClick = [this]() { DoReincarn(); };

        // 转生任务3 造状态：2转142 + 称谓 + 五法满熟练 + 卸装备 + 生死符/月光宝盒
        qs3Btn_.reset(new MultiSelectButton());
        qs3Btn_->Init(r, MultiSelectButton::Style::Button, btn, "转生3就绪", "", 150, 26);
        qs3Btn_->OnClick = [this]() { DoPrepareReincarn3(); };

        summonReincBtn_.reset(new MultiSelectButton());
        summonReincBtn_->Init(r, MultiSelectButton::Style::Button, btn, "召唤兽转生就绪", "", 150, 26);
        summonReincBtn_->OnClick = [this]() { DoPrepareSummonReincarn(); };

        divineBtn_.reset(new MultiSelectButton());
        divineBtn_->Init(r, MultiSelectButton::Style::Button, btn, "神兽飞升就绪", "", 150, 26);
        divineBtn_->OnClick = [this]() { DoPrepareDivineBeast(); };

        // 地图跳转：可输入的地图号 + 下拉列表 + 跳转按钮
        mapGotoBtn_.reset(new MultiSelectButton());
        mapGotoBtn_->Init(r, MultiSelectButton::Style::Button, btn, "跳转", "", 90, 26);
        mapGotoBtn_->OnClick = [this]() { DoGotoSelectedMap(); };

        {
            TTF_Font* f = TextRender::Get().Font(14, false);
            mapIdBox_.reset(new TextBox(f, SDL_Color{ 255, 245, 210, 255 }, 148, 18));
            mapIdBox_->SetDigitsOnly(true);
            mapIdBox_->SetMaxLength(7);
            mapIdBox_->SetFocused(false);
            mapIdBox_->SetHintText("地图号");
        }

        TTF_Font* f = TextRender::Get().Font(14, false);
        itemBox_.reset(new TextBox(f, SDL_Color{ 255, 245, 210, 255 }, 166, 18));
        itemBox_->SetMaxLength(24);
        itemBox_->SetFocused(false);
        itemBox_->SetHintText("物品名，如 悔梦石");

        qtyBox_.reset(new TextBox(f, SDL_Color{ 255, 245, 210, 255 }, 50, 18));
        qtyBox_->SetDigitsOnly(true);
        qtyBox_->SetMaxLength(6);
        qtyBox_->SetText("1");
        qtyBox_->SetFocused(false);

        // WDF 全部哈希导出：输入完整 WDF 路径，点击「导出TCP」写到同目录 <名>_tcp/
        wdfBox_.reset(new TextBox(f, SDL_Color{ 255, 245, 210, 255 }, 346, 18));
        wdfBox_->SetMaxLength(260);
        wdfBox_->SetFocused(false);
        wdfBox_->SetHintText("WDF 完整路径，如 D:\\游戏\\大话西游完整端\\Data\\smap.wdf");

        exportBtn_.reset(new MultiSelectButton());
        exportBtn_->Init(r, MultiSelectButton::Style::Button, btn, "导出TCP", "", 110, 26);
        exportBtn_->OnClick = [this]() { DoExportWdfTcp(); };

        // ── 调试显示复选框（障碍 / 遮罩 / 地图特效调试 / 动画边框）──
        //   素材同系统设置窗多选框 ui/duoxuank.tcp（19x19 白框 + √，命中盒 30x28）。
        //   勾选状态直接由 main 渲染循环读取，所以关掉面板后地图上的调试效果仍保持。
        {
            auto makeCheck = [&](std::unique_ptr<MultiSelectButton>& slot, const char* envName) -> MultiSelectButton*
            {
                slot.reset(new MultiSelectButton());
                if (!slot->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp"))
                {
                    slot.reset();
                    return nullptr;
                }
                // 兼容旧的环境变量自检入口：启动即勾上
                if (envName)
                {
                    if (const char* v = getenv(envName))
                        slot->SetSelected(*v && *v != '0', false);
                }
                return slot.get();
            };

            if (MultiSelectButton* c = makeCheck(obstacleCheck_, "GDXY2_CELLS"))
                c->OnToggle = [](bool on) { Log("[GM] 障碍显示 = %s\n", on ? "ON" : "OFF"); };
            if (MultiSelectButton* c = makeCheck(maskBorderCheck_, nullptr))
            {
                // 兼容旧环境变量：GDXY2_MASKBORDER / GDXY2_NPCBOX 都会打开原遮罩边框调试接口 g_showMaskDebug
                auto envOn = [](const char* n) { const char* v = getenv(n); return v && *v && *v != '0'; };
                c->SetSelected(envOn("GDXY2_MASKBORDER") || envOn("GDXY2_NPCBOX"), false);
                c->OnToggle = [](bool on) { Log("[GM] 遮罩边框 = %s\n", on ? "ON" : "OFF"); };
            }
            if (MultiSelectButton* c = makeCheck(mapFxCheck_, "GDXY2_SCENEANI_INDEX"))
                c->OnToggle = [](bool on) { Log("[GM] 地图特效调试 = %s\n", on ? "ON" : "OFF"); };
            if (MultiSelectButton* c = makeCheck(animBorderCheck_, nullptr))
                c->OnToggle = [](bool on) { Log("[GM] 动画边框 = %s\n", on ? "ON" : "OFF"); };
            if (MultiSelectButton* c = makeCheck(jumpBorderCheck_, "GDXY2_JUMPBORDER"))
                c->OnToggle = [](bool on) { Log("[GM] 传送点边框 = %s\n", on ? "ON" : "OFF"); };
            if (MultiSelectButton* c = makeCheck(stealthNpcCheck_, "GDXY2_SHOWSTEALTH"))
                c->OnToggle = [](bool on) { Log("[GM] 神秘仙人强制显示 = %s\n", on ? "ON" : "OFF"); };
        }
    }

    windowX = (screenW > 0) ? (screenW - kPanelW) / 2 : 0;
    windowY = (screenH > 0) ? (screenH - kPanelH) / 2 : 0;
    inited_ = true;
    Layout();
    return true;
}

bool GmWindow::ShowObstacles() const  { return obstacleCheck_ && obstacleCheck_->Selected(); }
bool GmWindow::ShowMaskBorder() const { return maskBorderCheck_ && maskBorderCheck_->Selected(); }
bool GmWindow::MapFxDebug() const     { return mapFxCheck_ && mapFxCheck_->Selected(); }
bool GmWindow::ShowAnimBorder() const { return animBorderCheck_ && animBorderCheck_->Selected(); }
bool GmWindow::ShowJumpBorder() const { return jumpBorderCheck_ && jumpBorderCheck_->Selected(); }
bool GmWindow::ShowStealthNpc() const { return stealthNpcCheck_ && stealthNpcCheck_->Selected(); }

void GmWindow::Layout()
{
    if (closeBtn_) closeBtn_->SetBounds(windowX + kPanelW - 28, windowY + 4, 23, 23);

    if (gearBtn_)  gearBtn_->SetBounds(windowX + 20,  windowY + 140, 160, 26);
    if (healBtn_)  healBtn_->SetBounds(windowX + 190, windowY + 140, 150, 26);
    if (level180Btn_) level180Btn_->SetBounds(windowX + 350, windowY + 140, 150, 26);

    if (xianyuBtn_) xianyuBtn_->SetBounds(windowX + 20,  windowY + 176, 170, 26);
    if (resetBtn_)  resetBtn_->SetBounds(windowX + 200, windowY + 176, 140, 26);
    if (addBtn_)    addBtn_->SetBounds(windowX + 350, windowY + 210, 150, 26);

    if (itemBox_) itemBox_->SetPosition(windowX + 110, windowY + 214);
    if (qtyBox_)  qtyBox_->SetPosition(windowX + 286, windowY + 214);
    if (wdfBox_)  wdfBox_->SetPosition(windowX + 24, windowY + 498);
    if (exportBtn_) exportBtn_->SetBounds(windowX + 390, windowY + 494, 110, 26);

    // 原人物属性窗底部 4 个按钮：底部一排
    if (savePointsBtn_) savePointsBtn_->SetBounds(windowX + 20,  windowY + 280, 118, 26);
    if (expBtn_)        expBtn_->SetBounds(windowX + 144,        windowY + 280, 118, 26);
    if (addLevelBtn_)   addLevelBtn_->SetBounds(windowX + 268,   windowY + 280, 118, 26);
    if (reincBtn_)      reincBtn_->SetBounds(windowX + 392,      windowY + 280, 118, 26);
    if (qs3Btn_)        qs3Btn_->SetBounds(windowX + 350,       windowY + 176, 150, 26);
    if (summonReincBtn_) summonReincBtn_->SetBounds(windowX + 20, windowY + 346, 170, 26);
    if (divineBtn_)      divineBtn_->SetBounds(windowX + 200,      windowY + 346, 150, 26);

    // 地图跳转：整行排开 —— 新下拉 / 旧下拉 / 输入框 / 共用「跳转」
    if (mapGotoBtn_)     mapGotoBtn_->SetBounds(windowX + 322, windowY + 408, 90, 26);
    LayoutMapCombo();

    // 调试显示复选框：全部排在同一行（6 项按文字实测宽度依次紧排，面板宽度放得下）
    {
        struct CheckItem { MultiSelectButton* btn; const char* label; };
        const CheckItem items[] = {
            { obstacleCheck_.get(),   "障碍" },
            { maskBorderCheck_.get(), "遮罩" },
            { mapFxCheck_.get(),      "地图特效调试" },
            { animBorderCheck_.get(), "动画边框" },
            { jumpBorderCheck_.get(), "传送点边框" },
            { stealthNpcCheck_.get(), "神秘仙人" },
        };
        int x = windowX + 16;
        for (const auto& it : items)
        {
            if (!it.btn) continue;
            it.btn->SetBounds(x, windowY + 446, 30, 28);
            int tw = 0;
            if (TextRender::Get().Ready())
                tw = TextRender::Get().Width(it.label, 13, false);
            else
                tw = (int)std::strlen(it.label) * 4;
            x += 22 + tw + 5;   // 标签从 rc.x+22 开始画，接下一个复选框前留 5px 间隙
        }
    }
}

// 单行布局：新下拉(95) 旧下拉(95) 输入框(90) 跳转(90)，都在 y+408 这一行
// 下拉展开时固定 5 行 x 22px（不翻页，滚轮逐行滚），底部放不下就往上弹
void GmWindow::LayoutMapCombo()
{
    combos_[0].caption = "新";
    combos_[1].caption = "旧";
    combos_[0].box = SDL_Rect{ windowX + 20,  windowY + 408, 95, 26 };
    combos_[1].box = SDL_Rect{ windowX + 122, windowY + 408, 95, 26 };
    if (mapIdBox_)
    {
        mapIdBox_->SetPosition(windowX + 228, windowY + 412);
        mapIdBox_->SetWidth(86);
    }

    for (int i = 0; i < 2; ++i)
    {
        MapCombo& c = combos_[i];
        c.arrow = SDL_Rect{ c.box.x + c.box.w - 20, c.box.y, 20, c.box.h };
        const int listH = kComboRows * kComboRowH;
        int top = c.box.y + c.box.h + 2;
        // 底部要留出热键栏/聊天条的高度，否则最后一行会被 HUD 压住 → 放不下就往上弹
        if (top + listH > screenH_ - 44) top = c.box.y - 4 - listH;
        if (top < 4) top = 4;
        c.list = SDL_Rect{ c.box.x, top, c.box.w, listH };
    }
}

void GmWindow::SyncComboScroll(MapCombo& c)
{
    const int n = (int)c.items.size();
    c.scroll = std::max(0, std::min(c.scroll, std::max(0, n - kComboRows)));
    if (c.sel < 0) return;                       // 未选中：只夹一下滚动位置
    if (c.sel < c.scroll) c.scroll = c.sel;
    if (c.sel >= c.scroll + kComboRows) c.scroll = std::max(0, c.sel - kComboRows + 1);
}

// 按地图号定位选中项；列表里没有这个号就保持「未选中」（不硬塞默认值）
bool GmWindow::PickComboItem(MapCombo& c, int id)
{
    if (id <= 0) return false;
    for (size_t i = 0; i < c.items.size(); ++i)
        if (c.items[i].first == id) { c.sel = (int)i; SyncComboScroll(c); return true; }
    return false;
}

// 上次选中的地图号记到 gdxy2.ini 的 [GM] 段：MapLastNew / MapLastOld
void GmWindow::SaveComboSel(int i)
{
    const MapCombo& c = combos_[i];
    if (c.sel < 0 || c.sel >= (int)c.items.size()) return;
    const char* key = (i == 0) ? "MapLastNew" : "MapLastOld";
    const int id = c.items[c.sel].first;
    int old = 0;
    if (IniConfig::ReadInt("gdxy2.ini", "GM", key, &old) && old == id) return;  // 没变就不写盘
    IniConfig::SetInt("gdxy2.ini", "GM", key, id);
    Log("[GM] 记下上次选择：%s = %d\n", key, id);
}

void GmWindow::SetMapList(const std::vector<std::pair<int, int>>& list)
{
    MapCombo& c = combos_[0];
    c.items = list;
    c.sel = -1;                                  // 不设默认值
    int last = 0;
    if (IniConfig::ReadInt("gdxy2.ini", "GM", "MapLastNew", &last) && PickComboItem(c, last))
    {
        if (mapIdBox_) mapIdBox_->SetText(std::to_string(last));
        Log("[GM] 地图下拉（新）恢复上次选择 %d（第 %d 张）\n", last, c.sel + 1);
    }
}

void GmWindow::SetOldMapList(const std::vector<std::pair<int, int>>& list)
{
    MapCombo& c = combos_[1];
    c.items = list;
    c.sel = -1;                                  // 不设默认值
    int last = 0;
    if (IniConfig::ReadInt("gdxy2.ini", "GM", "MapLastOld", &last) && PickComboItem(c, last))
    {
        // 输入框是共用的：只有当「新」没有恢复出号时才用它填
        if (mapIdBox_ && mapIdBox_->GetText().empty()) mapIdBox_->SetText(std::to_string(last));
        Log("[GM] 地图下拉（旧）恢复上次选择 %d（第 %d 张）\n", last, c.sel + 1);
    }
}

// 单个下拉框：框体 + 框内「新/旧」字样 + 号码 + ▼；展开时画 5 行列表（无提示文字）
void GmWindow::DrawOneCombo(MapCombo& c)
{
    UiDraw::Fill(r_, c.box.x, c.box.y, c.box.w, c.box.h, 16, 14, 10, 240);
    UiDraw::Frame(r_, c.box.x, c.box.y, c.box.w, c.box.h,
                  c.open ? 235 : 150, c.open ? 200 : 120, c.open ? 120 : 70);
    if (c.open)
        UiDraw::Frame(r_, c.box.x - 1, c.box.y - 1, c.box.w + 2, c.box.h + 2, 255, 226, 140);

    TextStyle cap;
    cap.size = 12;
    cap.color = SDL_Color{ 158, 146, 118, 255 };
    TextRender::Get().Draw(c.caption, c.box.x + 6, c.box.y + 6, cap);

    TextStyle val;
    val.size = 14;
    val.color = SDL_Color{ 240, 232, 200, 255 };
    char buf[64];
    if (c.items.empty() || c.sel < 0 || c.sel >= (int)c.items.size())
        std::snprintf(buf, sizeof(buf), "--");
    else
        std::snprintf(buf, sizeof(buf), "%d", c.items[c.sel].first);
    TextRender::Get().Draw(buf, c.box.x + 22, c.box.y + 4, val);
    TextRender::Get().Draw(c.open ? "^" : "v", c.arrow.x + 5, c.arrow.y + 4, val);

    const int n = (int)c.items.size();
    if (!c.open || n == 0) return;

    UiDraw::Fill(r_, c.list.x, c.list.y, c.list.w, c.list.h, 12, 11, 8, 246);
    UiDraw::Frame(r_, c.list.x, c.list.y, c.list.w, c.list.h, 196, 162, 92);

    for (int i = 0; i < kComboRows; ++i)
    {
        const int idx = c.scroll + i;
        if (idx >= n) break;
        const int y = c.list.y + i * kComboRowH;
        if (idx == c.sel)
            UiDraw::Fill(r_, c.list.x + 1, y, c.list.w - 2, kComboRowH - 1, 92, 68, 26, 235);
        else if (idx == c.hover)
            UiDraw::Fill(r_, c.list.x + 1, y, c.list.w - 2, kComboRowH - 1, 52, 44, 28, 220);

        char rowTxt[64];
        std::snprintf(rowTxt, sizeof(rowTxt), "%d  %d条", c.items[idx].first, c.items[idx].second);
        TextStyle it;
        it.size = 12;
        it.color = (idx == c.sel) ? SDL_Color{ 255, 226, 140, 255 }
                                  : SDL_Color{ 226, 216, 188, 255 };
        TextRender::Get().Draw(rowTxt, c.list.x + 6, y + 5, it);
    }
}

void GmWindow::DrawMapCombo()
{
    if (!r_) return;
    DrawOneCombo(combos_[0]);
    DrawOneCombo(combos_[1]);
}

void GmWindow::DoGotoSelectedMap()
{
    if (!OnGotoMap) { Log("[GM] 切图回调未接（main 没设 OnGotoMap）\n"); return; }
    int id = 0;
    if (mapIdBox_)
    {
        const std::string s = mapIdBox_->GetText();
        if (!s.empty()) id = std::atoi(s.c_str());
    }
    // 输入框空/不合法时，用最近操作的那个下拉框的选中项（下拉没选过就是空，不猜默认值）
    if (id <= 0)
    {
        for (int k = 0; k < 2 && id <= 0; ++k)
        {
            const MapCombo& c = combos_[(comboFocus_ + k) % 2];
            if (c.sel >= 0 && c.sel < (int)c.items.size()) id = c.items[c.sel].first;
        }
    }
    if (id <= 0) { Log("[GM] 跳图：没选也没输入地图号，忽略\n"); return; }

    // 本地没有 .map 的图（例如 aninfo 里有 1165.dat 但缺 1165.map）跳过去只会黑屏，先挡掉
    if (MapPathById(id).empty())
    {
        Log("[GM] 跳过切图 %d：MapPathById 为空（assets/data 下缺 .map）\n", id);
        return;
    }

    // 条数：两个列表里都找，找到哪个算哪个（新=装饰表，旧=aninfo 特效表）
    int cnt = -1;
    for (int i = 0; i < 2; ++i)
        for (const auto& kv : combos_[i].items)
            if (kv.first == id) { cnt = kv.second; break; }

    // gx/gy 传 -1：告诉 main「落点由引擎按该图第一条装饰算」，这样一定落在有特效的地方
    OnGotoMap(id, -1, -1);

    // 记成「上次选中」——下次开面板两个下拉都回到这个号
    for (int i = 0; i < 2; ++i)
        if (PickComboItem(combos_[i], id)) SaveComboSel(i);

    // 跳图全程不弹任何文字提示：装饰条数只写日志，左下聊天栏保持干净
    Log("[GM] 请求切图 -> %d（%d 条装饰；落点=该图第一条装饰）\n", id, cnt);
    Close();
}

void GmWindow::DoExportWdfTcp()
{
    if (!wdfBox_) return;
    std::string path = wdfBox_->GetText();
    // 去掉首尾空白和粘贴时常带的引号
    auto isTrim = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '"' || c == '\''; };
    size_t a = 0, b = path.size();
    while (a < b && isTrim((unsigned char)path[a])) ++a;
    while (b > a && isTrim((unsigned char)path[b - 1])) --b;
    path = path.substr(a, b - a);
    if (path.empty())
    {
        Notify("请先输入 WDF 文件的完整路径");
        return;
    }

    // 输出目录：WDF 同目录下 <文件名>_tcp/
    size_t slash = path.find_last_of("/\\");
    std::string dir = (slash == std::string::npos) ? std::string(".") : path.substr(0, slash);
    if (dir.empty()) dir = "/";
    std::string file = (slash == std::string::npos) ? path : path.substr(slash + 1);
    std::string stem = file;
    if (stem.size() >= 4)
    {
        std::string ext = stem.substr(stem.size() - 4);
        for (char& c : ext) c = (char)std::tolower((unsigned char)c);
        if (ext == ".wdf") stem.resize(stem.size() - 4);
    }
    if (stem.empty()) stem = "wdf";
    const std::string outDir = dir + "/" + stem + "_tcp";

    std::string err;
    int named = 0;
    const int n = WdfManager::Instance().ExportAllHashesToTcp(path, outDir, &err, &named);
    if (n < 0)
    {
        Notify("导出失败：" + (err.empty() ? std::string("未知错误") : err));
        return;
    }
    std::string msg = "已导出 " + std::to_string(n) + " 个 TCP（真实文件名 " + std::to_string(named) + "）到 " + outDir;
    if (!err.empty()) msg += "（" + err + "）";
    Notify(msg);
}

void GmWindow::DebugOpenCombo()
{
    combos_[0].open = true;
    combos_[1].open = false;
    comboFocus_ = 0;
    MapCombo& c = combos_[0];
    if (!c.items.empty() && mapIdBox_)
    {
        const int want = std::atoi(mapIdBox_->GetText().c_str());
        PickComboItem(c, want);          // 输入框里的号在表里就定位过去，不在就保持原选中
    }
    Log("[GM] 地图下拉（新）自检展开 open=%d 张数=%u sel=%d scroll=%d\n",
        c.open ? 1 : 0, (unsigned)c.items.size(), c.sel, c.scroll);
    (void)mapIdBox_;
}

void GmWindow::DebugOpenOldCombo()
{
    combos_[0].open = false;
    combos_[1].open = true;
    comboFocus_ = 1;
    MapCombo& c = combos_[1];
    Log("[GM] 地图下拉（旧 aninfo）自检展开 open=%d 张数=%u sel=%d scroll=%d\n",
        c.open ? 1 : 0, (unsigned)c.items.size(), c.sel, c.scroll);
}

void GmWindow::DebugGoto(int mapId)
{
    if (mapIdBox_) mapIdBox_->SetText(std::to_string(mapId));
    DoGotoSelectedMap();
}

void GmWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void GmWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
    Refresh();
    Open();
}

void GmWindow::Refresh()
{
    statusLines_.clear();
    if (!role_ || !role_->HasData())
    {
        message_ = "没有可管理的角色（先进入游戏）";
        NoticeWindow::Get().Add(message_);
        return;
    }

    GmAdmin::Status s;
    if (!GmAdmin::BuildStatus(*role_, &s))
    {
        message_ = "读取角色状态失败";
        NoticeWindow::Get().Add(message_);
        return;
    }

    char buf[220];
    std::snprintf(buf, sizeof(buf), "角色：%s    Lv %lld    转生 %lld",
                  s.name.c_str(), s.level, s.reincarn);
    statusLines_.push_back(buf);

    std::snprintf(buf, sizeof(buf), "气血：%lld / %lld      魔法：%lld / %lld",
                  s.hp, s.maxHp, s.mp, s.maxMp);
    statusLines_.push_back(buf);

    std::snprintf(buf, sizeof(buf), "攻击：%lld      速度：%lld",
                  s.atk, s.speed);
    statusLines_.push_back(buf);

    std::snprintf(buf, sizeof(buf), "银子：%lld      仙玉：%lld",
                  s.silver, s.xianyu);
    statusLines_.push_back(buf);

    std::snprintf(buf, sizeof(buf), "背包物品：%d 件      已穿装备：%d / 12",
                  s.bagCount, s.equipCount);
    statusLines_.push_back(buf);
}

void GmWindow::Notify(const std::string& msg)
{
    message_ = msg;
    Log("[GMUI] %s\n", msg.c_str());
    // 面板里不再画底部那行绿字，统一走屏幕中央公共提示弹窗（和游戏里其它窗一个口径）
    if (!msg.empty()) NoticeWindow::Get().Add(msg);
    if (OnNotify) OnNotify(msg);
}

void GmWindow::DoGear()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string err;
    const int n = GmAdmin::GrantGmSet(*role_, &err);
    if (n > 0)
    {
        char buf[120];
        std::snprintf(buf, sizeof(buf), "GM 神装已穿上 %d / 6 件", n);
        Notify(buf);
    }
    else
    {
        Notify("GM 神装失败：" + (err.empty() ? "未知错误" : err));
    }
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoHeal()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string err;
    if (GmAdmin::FillVitals(*role_, &err))
        Notify("气血/魔法已补满");
    else
        Notify("补满失败：" + err);
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoLevel()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string err;
    const int up = GmAdmin::LevelTo(*role_, 180, &err);
    char buf[120];
    if (up > 0)
        std::snprintf(buf, sizeof(buf), "已升 %d 级，当前 Lv%lld", up,
                      role_->DataNumDefault("等级", role_->DBNum("等级")));
    else
        std::snprintf(buf, sizeof(buf), "没有升级：%s", err.empty() ? "已到上限" : err.c_str());
    Notify(buf);
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoXianYu()
{
    if (!role_) { Notify("没有角色"); return; }
    const long long uid = role_->DBNum("uid");
    const long long next = ItemStore::GetXianYu(uid) + 100000;
    std::string err;
    if (GmAdmin::SetXianYu(*role_, next, &err))
    {
        char buf[120];
        std::snprintf(buf, sizeof(buf), "仙玉已设为 %lld", next);
        Notify(buf);
    }
    else
    {
        Notify("仙玉设置失败：" + err);
    }
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoReset()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string err;
    const int n = GmAdmin::ResetActivities(*role_, &err);
    char buf[120];
    std::snprintf(buf, sizeof(buf), "活动次数已清零（%d 项）", n);
    Notify(buf);
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::SetGrowthCallbacks(std::function<bool()> onSave,
                                  std::function<bool()> onAddExp,
                                  std::function<bool()> onAddLevel,
                                  std::function<bool()> onReincarn)
{
    OnSavePoints = std::move(onSave);
    OnAddExp     = std::move(onAddExp);
    OnAddLevel   = std::move(onAddLevel);
    OnReincarn   = std::move(onReincarn);
}

void GmWindow::DoSavePoints()
{
    if (!role_) { Notify("没有角色"); return; }
    const bool ok = OnSavePoints ? OnSavePoints() : false;
    Notify(ok ? "加点已保存（更改属性）" : "保存加点失败：没有可分配点数或落库失败");
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoAddExp()
{
    if (!role_) { Notify("没有角色"); return; }
    const bool ok = OnAddExp ? OnAddExp() : false;
    Notify(ok ? "经验 +100000" : "加经验失败");
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoAddLevel(bool notify)
{
    if (!role_) { if (notify) Notify("没有角色"); return; }
    const bool ok = OnAddLevel ? OnAddLevel() : false;
    if (notify)
        Notify(ok ? "等级 +1" : "升级失败");
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoReincarn()
{
    if (!role_) { Notify("没有角色"); return; }
    const bool ok = OnReincarn ? OnReincarn() : false;
    Notify(ok ? "转生成功" : "转生失败（条件不足）");
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoPrepareReincarn3()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string err;
    if (!GmAdmin::PrepareReincarn3(*role_, &err))
    {
        Notify("造状态失败：" + (err.empty() ? std::string("落库失败") : err));
        Refresh();
        return;
    }
    Notify("已造状态：2转142 / 九天圣佛+火眼金睛 / 九龙冰封满熟练 / 生死符+月光宝盒");
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoPrepareSummonReincarn()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string msg, err;
    if (!GmAdmin::PrepareSummonReincarn(*role_, &msg, &err))
    {
        Notify("造状态失败：" + (err.empty() ? std::string("未知错误") : err));
        Refresh();
        return;
    }
    Notify(msg.empty() ? "召唤兽转生就绪" : msg);
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoPrepareDivineBeast()
{
    if (!role_) { Notify("没有角色"); return; }
    std::string msg, err;
    if (!GmAdmin::PrepareDivineBeast(*role_, &msg, &err))
    {
        Notify("造状态失败：" + (err.empty() ? std::string("未知错误") : err));
        Refresh();
        return;
    }
    Notify(msg.empty() ? "神兽飞升就绪" : msg);
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DoAddItem()
{
    if (!role_) { Notify("没有角色"); return; }
    const std::string name = itemBox_ ? itemBox_->GetText() : std::string();
    int count = qtyBox_ ? std::atoi(qtyBox_->GetText().c_str()) : 1;
    if (count <= 0) count = 1;
    if (count > 999) count = 999;
    if (name.empty())
    {
        Notify("请先输入物品名");
        return;
    }

    std::string err;
    if (GmAdmin::AddItem(*role_, name, count, &err))
    {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "已添加 %s ×%d", name.c_str(), count);
        Notify(buf);
    }
    else
    {
        Notify("添加失败：" + err);
    }
    Refresh();
    if (OnChanged) OnChanged();
}

void GmWindow::DrawStatus()
{
    const int x = windowX + 18;
    const int y0 = windowY + 42;

    TextStyle title;
    title.size = 16;
    title.bold = true;
    title.color = SDL_Color{ 255, 220, 110, 255 };
    TextRender::Get().Draw("GM 测试管理", windowX + 20, windowY + 12, title);

    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.color = SDL_Color{ 238, 228, 196, 255 };
    for (size_t i = 0; i < statusLines_.size(); ++i)
        TextRender::Get().Draw(statusLines_[i], x, y0 + (int)i * 18, st);

    TextStyle hint;
    hint.size = 12;
    hint.color = SDL_Color{ 170, 160, 132, 255 };
    TextRender::Get().Draw("人物成长（原属性窗底部按钮）：", x, windowY + 252, hint);
    TextRender::Get().Draw("GM 装备不检查等级/属性，仅按性别选择帽子/衣服/披风。", x, windowY + 314, hint);
    TextRender::Get().Draw("物品名称：", windowX + 20, windowY + 216, st);
    TextRender::Get().Draw("×", windowX + 260, windowY + 216, st);
}

void GmWindow::Update()
{
    if (!IsOpen()) return;
    // 「+等级」按钮的按住连点由 MultiSelectButton::Update 推进
    if (addLevelBtn_) addLevelBtn_->Update();
}

void GmWindow::Render()
{
    if (!IsOpen() || !r_) return;
    UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 24, 20, 15, 238);
    UiDraw::Frame(r_, windowX, windowY, kPanelW, kPanelH, 196, 162, 92);
    UiDraw::Frame(r_, windowX + 3, windowY + 3, kPanelW - 6, kPanelH - 6, 92, 74, 42);

    // 状态区
    UiDraw::Fill(r_, windowX + 12, windowY + 34, kPanelW - 24, 98, 38, 32, 24, 220);
    UiDraw::Frame(r_, windowX + 12, windowY + 34, kPanelW - 24, 98, 112, 90, 52);

    DrawStatus();

    // 输入框底色
    if (itemBox_)
    {
        const SDL_Rect& b = itemBox_->GetBounds();
        UiDraw::Fill(r_, b.x - 3, b.y - 2, b.w + 6, b.h + 4, 16, 14, 10, 235);
        UiDraw::Frame(r_, b.x - 3, b.y - 2, b.w + 6, b.h + 4, 150, 120, 70);
    }
    if (qtyBox_)
    {
        const SDL_Rect& b = qtyBox_->GetBounds();
        UiDraw::Fill(r_, b.x - 3, b.y - 2, b.w + 6, b.h + 4, 16, 14, 10, 235);
        UiDraw::Frame(r_, b.x - 3, b.y - 2, b.w + 6, b.h + 4, 150, 120, 70);
    }

    if (itemBox_) itemBox_->Draw(r_, itemBox_->GetBounds().x, itemBox_->GetBounds().y);
    if (qtyBox_)  qtyBox_->Draw(r_, qtyBox_->GetBounds().x, qtyBox_->GetBounds().y);

    // WDF 全部哈希导出区：标签 + 路径输入框 + 「导出TCP」
    {
        TextStyle lab;
        lab.size = 12;
        lab.color = SDL_Color{ 170, 160, 132, 255 };
        TextRender::Get().Draw("WDF 导出TCP（填 WDF 完整路径）：", windowX + 20, windowY + 478, lab);
    }
    if (wdfBox_)
    {
        const int fx = windowX + 20, fy = windowY + 494, fw = 356, fh = 26;
        const bool focus = wdfBox_->IsFocused();
        UiDraw::Fill(r_, fx, fy, fw, fh, 16, 14, 10, 240);
        UiDraw::Frame(r_, fx, fy, fw, fh, focus ? 235 : 150, focus ? 200 : 120, focus ? 120 : 70);
        if (focus) UiDraw::Frame(r_, fx - 1, fy - 1, fw + 2, fh + 2, 255, 226, 140);
        wdfBox_->Draw(r_, wdfBox_->GetBounds().x, wdfBox_->GetBounds().y);
    }
    if (exportBtn_) exportBtn_->Render();

    if (closeBtn_) closeBtn_->Render();
    if (gearBtn_)  gearBtn_->Render();
    if (healBtn_)  healBtn_->Render();
    if (level180Btn_) level180Btn_->Render();
    if (xianyuBtn_) xianyuBtn_->Render();
    if (resetBtn_)  resetBtn_->Render();
    if (addBtn_)    addBtn_->Render();
    if (savePointsBtn_) savePointsBtn_->Render();
    if (expBtn_)        expBtn_->Render();
    if (addLevelBtn_)   addLevelBtn_->Render();
    if (reincBtn_)      reincBtn_->Render();
    if (qs3Btn_)        qs3Btn_->Render();
    if (summonReincBtn_) summonReincBtn_->Render();
    if (divineBtn_)      divineBtn_->Render();
    if (mapGotoBtn_)     mapGotoBtn_->Render();

    // 调试显示：6 个复选框 + 右侧自绘标签（单行排布，见 Layout）
    {
        struct DebugCheckItem { MultiSelectButton* btn; const char* label; };
        const DebugCheckItem items[] = {
            { obstacleCheck_.get(),   "障碍" },
            { maskBorderCheck_.get(), "遮罩" },
            { mapFxCheck_.get(),      "地图特效调试" },
            { animBorderCheck_.get(), "动画边框" },
            { jumpBorderCheck_.get(), "传送点边框" },
            { stealthNpcCheck_.get(), "神秘仙人" },
        };
        TextStyle lab;
        lab.size = 13;
        lab.bold = false;
        lab.color = SDL_Color{ 240, 230, 190, 255 };
        lab.shadow = true;
        for (const auto& it : items)
        {
            if (!it.btn) continue;
            it.btn->Render();
            const SDL_Rect& rc = it.btn->GetRect();
            TextRender::Get().Draw(it.label, rc.x + 22, rc.y + 6, lab);
        }
    }

    // 地图跳转区：一行 = 新下拉 / 旧下拉 / 输入框 / 「跳转」（无任何提示文字）
    // 下拉列表要盖住其它控件，所以整块放最后画
    if (mapIdBox_)
    {
        // 输入框套一个和下拉框同高的外框（22 宽 96、y+408），看着是一行里的第四个控件
        const int fx = windowX + 222, fy = windowY + 408, fw = 96, fh = 26;
        const bool focus = mapIdBox_->IsFocused();
        UiDraw::Fill(r_, fx, fy, fw, fh, 16, 14, 10, 240);
        UiDraw::Frame(r_, fx, fy, fw, fh, focus ? 235 : 150, focus ? 200 : 120, focus ? 120 : 70);
        if (focus) UiDraw::Frame(r_, fx - 1, fy - 1, fw + 2, fh + 2, 255, 226, 140);
        mapIdBox_->Draw(r_, mapIdBox_->GetBounds().x, mapIdBox_->GetBounds().y);
    }
    DrawMapCombo();
}

bool GmWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = -1, my = -1;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x;
        my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x;
        my = e.motion.y;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        const bool inItem = itemBox_ && InRect(itemBox_->GetBounds(), mx, my);
        const bool inQty = qtyBox_ && InRect(qtyBox_->GetBounds(), mx, my);
        const bool inWdf = wdfBox_ && InRect(wdfBox_->GetBounds(), mx, my);
        if (itemBox_) itemBox_->SetFocused(inItem);
        if (qtyBox_) qtyBox_->SetFocused(inQty);
        if (wdfBox_) wdfBox_->SetFocused(inWdf);
        if (inWdf && wdfBox_)
        {
            if (mapIdBox_) mapIdBox_->SetFocused(false);
            combos_[0].open = combos_[1].open = false;
        }
        if (inItem && itemBox_) return itemBox_->HandleEvent(e) || true;
        if (inQty && qtyBox_) return qtyBox_->HandleEvent(e) || true;
        if (inWdf && wdfBox_) return wdfBox_->HandleEvent(e) || true;
    }

    if ((e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT) && itemBox_ && itemBox_->IsFocused())
        return itemBox_->HandleEvent(e);
    if ((e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT) && qtyBox_ && qtyBox_->IsFocused())
        return qtyBox_->HandleEvent(e);
    if (wdfBox_ && wdfBox_->IsFocused() &&
        (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT))
    {
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN)
        {
            DoExportWdfTcp();
            return true;
        }
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
        {
            wdfBox_->SetFocused(false);
            return true;
        }
        return wdfBox_->HandleEvent(e);
    }

    // ── 地图跳转：输入框 + 两个下拉框（新/旧）；滚轮翻页；共用一个「跳转」───
    if (e.type == SDL_MOUSEWHEEL)
    {
        // 列表开着时，滚轮在面板范围内就能滚（不用精确压在列表上）
        // 一格滚轮 = 滚 1 行，连续滚过整张表，没有翻页
        int gx = 0, gy = 0;
        inputs::Mouse(&gx, &gy);
        const bool inPanel = IsInWindow(gx, gy);
        for (int i = 0; i < 2; ++i)
        {
            MapCombo& c = combos_[i];
            if (!c.open || c.items.empty()) continue;
            if (InRect(c.list, gx, gy) || inPanel)
            {
                const int n = (int)c.items.size();
                c.scroll -= e.wheel.y;
                c.scroll = std::max(0, std::min(c.scroll, std::max(0, n - kComboRows)));
                Log("[GM] 地图下拉（%s）滚动 scroll=%d/%d\n", i == 0 ? "新" : "旧", c.scroll, n);
                return true;
            }
        }
    }
    if (e.type == SDL_MOUSEMOTION)
    {
        for (int i = 0; i < 2; ++i)
        {
            MapCombo& c = combos_[i];
            c.hover = -1;
            if (!c.open || !InRect(c.list, mx, my)) continue;
            const int row = (my - c.list.y) / kComboRowH;
            const int idx = c.scroll + row;
            if (row >= 0 && row < kComboRows && idx < (int)c.items.size()) c.hover = idx;
        }
    }
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const bool inInput = mapIdBox_ && InRect(mapIdBox_->GetBounds(), mx, my);

        // 1) 命中已展开的列表：选行 → 回填输入框
        for (int i = 0; i < 2; ++i)
        {
            MapCombo& c = combos_[i];
            if (!c.open || !InRect(c.list, mx, my)) continue;
            const int row = (my - c.list.y) / kComboRowH;
            const int idx = c.scroll + row;
            if (row >= 0 && row < kComboRows && idx < (int)c.items.size())
            {
                c.sel = idx;
                comboFocus_ = i;
                if (mapIdBox_) mapIdBox_->SetText(std::to_string(c.items[idx].first));
                SaveComboSel(i);                 // 记住这次的选中，下次开面板还是它
                Log("[GM] 选中%s地图 %d（%d 条）\n", i == 0 ? "新" : "旧",
                    c.items[idx].first, c.items[idx].second);
            }
            c.open = false;
            return true;
        }
        // 2) 点下拉框本体：展开它、收起另一个（顺手把框里的号填进输入框）
        for (int i = 0; i < 2; ++i)
        {
            MapCombo& c = combos_[i];
            if (!InRect(c.box, mx, my)) continue;
            const bool wasOpen = c.open;
            combos_[0].open = combos_[1].open = false;
            c.open = !wasOpen;
            comboFocus_ = i;
            if (mapIdBox_)
            {
                mapIdBox_->SetFocused(false);      // 点下拉 = 选图号，不是输入
                if (c.sel >= 0 && c.sel < (int)c.items.size())
                    mapIdBox_->SetText(std::to_string(c.items[c.sel].first));
            }
            SyncComboScroll(c);
            Log("[GM] 地图下拉（%s）%s（%u 张）\n", i == 0 ? "新" : "旧",
                c.open ? "展开" : "收起", (unsigned)c.items.size());
            return true;
        }
        // 3) 点输入框本体：收起所有列表，正常输入
        if (inInput && mapIdBox_)
        {
            combos_[0].open = combos_[1].open = false;
            if (wdfBox_) wdfBox_->SetFocused(false);
            mapIdBox_->SetFocused(true);
            return mapIdBox_->HandleEvent(e) || true;
        }
        if (mapIdBox_) mapIdBox_->SetFocused(false);
    }
    // 输入框聚焦时接管键盘：回车直接跳转，Esc 取消焦点
    if (mapIdBox_ && mapIdBox_->IsFocused() &&
        (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT))
    {
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN)
        {
            DoGotoSelectedMap();
            return true;
        }
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
        {
            mapIdBox_->SetFocused(false);
            combos_[0].open = combos_[1].open = false;
            return true;
        }
        return mapIdBox_->HandleEvent(e);
    }

    if (closeBtn_)  consumed |= closeBtn_->HandleEventAt(e, mx, my);
    if (gearBtn_)   consumed |= gearBtn_->HandleEventAt(e, mx, my);
    if (healBtn_)   consumed |= healBtn_->HandleEventAt(e, mx, my);
    if (level180Btn_) consumed |= level180Btn_->HandleEventAt(e, mx, my);
    if (xianyuBtn_) consumed |= xianyuBtn_->HandleEventAt(e, mx, my);
    if (resetBtn_)  consumed |= resetBtn_->HandleEventAt(e, mx, my);
    if (addBtn_)    consumed |= addBtn_->HandleEventAt(e, mx, my);
    if (savePointsBtn_) consumed |= savePointsBtn_->HandleEventAt(e, mx, my);
    if (expBtn_)        consumed |= expBtn_->HandleEventAt(e, mx, my);
    if (addLevelBtn_)   consumed |= addLevelBtn_->HandleEventAt(e, mx, my);
    if (reincBtn_)      consumed |= reincBtn_->HandleEventAt(e, mx, my);
    if (qs3Btn_)        consumed |= qs3Btn_->HandleEventAt(e, mx, my);
    if (summonReincBtn_) consumed |= summonReincBtn_->HandleEventAt(e, mx, my);
    if (divineBtn_)      consumed |= divineBtn_->HandleEventAt(e, mx, my);
    if (mapGotoBtn_)     consumed |= mapGotoBtn_->HandleEventAt(e, mx, my);
    if (exportBtn_)      consumed |= exportBtn_->HandleEventAt(e, mx, my);
    if (obstacleCheck_)   consumed |= obstacleCheck_->HandleEventAt(e, mx, my);
    if (maskBorderCheck_) consumed |= maskBorderCheck_->HandleEventAt(e, mx, my);
    if (mapFxCheck_)      consumed |= mapFxCheck_->HandleEventAt(e, mx, my);
    if (animBorderCheck_) consumed |= animBorderCheck_->HandleEventAt(e, mx, my);
    if (jumpBorderCheck_) consumed |= jumpBorderCheck_->HandleEventAt(e, mx, my);
    if (stealthNpcCheck_) consumed |= stealthNpcCheck_->HandleEventAt(e, mx, my);

    // ★ 面板内的点击一律吃掉：不能让事件落到地图层（会触发「取消跟随 + 寻路」）
    //   基类 UIWindow::HandleEvent 只在标题栏拖动/右键关窗时返回 true，
    //   面板正文的空白处它返回 false，这里补最后一层兜底。
    if (!consumed &&
        (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP || e.type == SDL_MOUSEMOTION) &&
        mx >= 0 && my >= 0 && IsInWindow(mx, my))
    {
        if (e.type == SDL_MOUSEBUTTONDOWN) KeepPendingDrag();   // 空白处：按下就能拖窗
        consumed = true;
    }
    // 列表开着时点到面板外面：两个下拉都收起来，并把这一下放给地图（不拦）
    if (!consumed && e.type == SDL_MOUSEBUTTONDOWN && (combos_[0].open || combos_[1].open))
    {
        combos_[0].open = combos_[1].open = false;
    }

    return consumed;
}

bool GmWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool GmWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；按钮/下拉/输入框会认领按下
    return IsInWindow(mx, my);
}

void GmWindow::OnMove()
{
    Layout();
}
