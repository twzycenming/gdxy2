#include "GameUI.h"
#include "ChatBox.h"
#include "ChatChannel.h"
#include "MobileSafeArea.hpp"
#include "TextRender.h"
#include "UiDraw.h"
#include "utils.hpp"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{
// 与 ChatBox/BagWindow 同一套：解包目录（GBK 路径）读原始素材
bool ReadLooseResFile(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}
}

GameUI::GameUI()
    : renderer(nullptr),
      SCREEN_W(0),
      SCREEN_H(0),
      battleMode_(false)
{
}

bool GameUI::Init(SDL_Renderer* r,int screenW,int screenH)
{
    renderer = r;
    SCREEN_W = screenW;
    SCREEN_H = screenH;
    // 右下 11 个按钮：素材照 lua 客户端 界面\界面\按钮栏.lua（gires2/0x*.tcp，29x29，3 帧：
    //   1 常态 / 2 按下 / 3 经过，正好对上 WasButton 的三态帧序）。
    //   旧的 assets/*.was（25x25 + Buttonbj 底框）是早期占位素材，lua 的按钮栏没有底框，已不再绘制。
    {
        auto InitHero = [&](WasButton& b, const char* rel)
        {
            if (!b.Init(renderer, ResDataPathGbk(rel).c_str()))
                Log("[BAR] 按钮素材缺失: %s（该按钮不显示）\n", rel);
        };
        InitHero(hero1,  "gires2/0x2EBA75DE.tcp");   // lua 11 系统(Alt+S)
        InitHero(hero2,  "gires2/0x94362368.tcp");   // lua 10 帮派(Alt+B)
        InitHero(hero3,  "gires2/0x8C564E44.tcp");   // lua  9 好友(Alt+F)
        InitHero(hero4,  "gires2/0x3EEA6B43.tcp");   // lua  8 任务(Alt+Q)
        InitHero(hero5,  "gires2/0x50DA84FD.tcp");   // lua  7 宠物(Alt+P)
        InitHero(hero6,  "gires2/0xB7C4D153.tcp");   // lua  6 交易(Alt+X)
        InitHero(hero7,  "gires2/0x3DAF5F9F.tcp");   // lua  5 给予(Alt+G)
        InitHero(hero8,  "gires2/0xC02A6AD4.tcp");   // lua  4 攻击(Alt+A)
        InitHero(hero9,  "gires2/0x63E68C3A.tcp");   // lua  3 组队(Alt+T)
        InitHero(hero10, "gires2/0x6B5B54B1.tcp");   // lua  2 道具(Alt+E)
        InitHero(hero11, "gires2/0x121AFD6C.tcp");   // lua  1 宝宝(Alt+Y)
    }
    // 原「人物」小人 hero12（assets/31EDB7EA.was）已删除：lua 按钮栏只有 11 个按钮，
    //   该图标没有点击回调（人物属性走右上角人物头像），本轮把那格让给表情按钮。
    huabt.Init(renderer,ResFindPath("20029D76.was").c_str());
    heroes[0]  = &hero1;
    heroes[1]  = &hero2;
    heroes[2]  = &hero3;
    heroes[3]  = &hero4;
    heroes[4]  = &hero5;
    heroes[5]  = &hero6;
    heroes[6]  = &hero7;
    heroes[7]  = &hero8;
    heroes[8]  = &hero9;
    heroes[9]  = &hero10;
    heroes[10] = &hero11;
    // 坐标照 lua 按钮栏：控件 (-11*30,-30,11*30,30) 贴屏幕右下，
    // 第 i 个按钮在控件内 (13+(i-1)*29, 1) → 绝对 x = SCREEN_W-317+(i-1)*29, y = SCREEN_H-29。
    // 本工程 hero1 在最右、hero11 在最左（heroK 对应 lua 的 i=12-K），
    // 所以 heroK 的 x = SCREEN_W-(29*K-2)，K=1..11 → 27..317（步长 29）。
    // 再往左的原「人物」小人那格（x=348）已取消，改放表情按钮（见 LayoutEmoteButton）。
    int temp[11] =
    {
        27,56,85,114,
        143,172,201,230,
        259,288,317
    };
    memcpy(offsetX,temp,sizeof(temp));
    // 移动端安全区：iPhone 横屏时左右被刘海/圆角吃掉，右侧按钮整体左移、底部整体上移，
    //   PC/安卓 SafeRight()/SafeBottom() 恒为 0，坐标与原来完全一致。
    const int safeR = ui::SafeRight();
    const int safeB = ui::SafeBottom();
    const int offsetY = 29;
    for(int i=0;i<HERO_COUNT;i++)
    {
        heroes[i]->SetPosition(SCREEN_W-offsetX[i]-safeR,SCREEN_H-offsetY-safeB);
    }
    huabt.SetPosition(50+ui::SafeLeft(),SCREEN_H-28-safeB);
    // Ui1.Load(renderer,ResFindPath("4CBA51E2.was").c_str());
    // 旧的底部输入条底图 Ui2（assets/4903E832.was，800x42）已废弃：
    //   lua 底部条只有 25 高、且是 gires4 经典红木三分拉伸，Ui2 的 42 高黑条会把
    //   "图标行下面"也一起涂黑（lua 按钮栏没有底图），所以这里不再加载它。
    //   资源本身留在 assets 里不动，方便随时回退。
    // 底部输入条底图：lua 聊天栏.lua:300 用的就是这张（323x25，横向三分拉伸铺满屏宽）
    {
        std::vector<uint8_t> bytes;
        if (ReadLooseResFile("gires4/经典红木/其他/快速工具栏/底图.tcp", bytes) &&
            bottomBarBg_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
            bottomBarReady_ = true;
        else
            Log("[BAR] 底部输入条底图缺失: gires4/经典红木/其他/快速工具栏/底图.tcp（用纯色兜底）\n");
    }
    // 旧按钮底框 Buttonbj（assets/308253B8.was，31x31）已废弃：
    //   lua 按钮栏的 11 个按钮各自是 29x29 的完整图标（三态帧），没有底框。
    //   素材留在 assets 里，回退时把下面一行取消注释、并在 Render 里补回两次循环即可。
    // Buttonbj.Load(renderer,ResFindPath("308253B8.was").c_str());
    // 左下角频道按钮（lua 聊天栏.lua 频道按钮 / 频道控件）
    LoadChannelSprites();
    // 表情按钮（lua 按钮栏.lua:151，紧挨最左「人物」小人）
    LoadEmoteButton();
    statusBar.Init(renderer,SCREEN_W-ui::SafeRight(),SCREEN_H);
    infoBar.Init(renderer, SCREEN_W, SCREEN_H);
    return true;
}

bool GameUI::HandleEvent(const SDL_Event& e)
{
    bool consumed = false;
    if (!battleMode_)
        consumed |= infoBar.HandleEvent(e);

    // 表情按钮（最左「人物」小人左上角）：先于按钮行处理，命中就吃掉
    consumed |= HandleEmoteEvent(e);

    for(int i=0;i<HERO_COUNT;i++)
    {
        consumed |= heroes[i]->HandleEvent(e);
    }
    consumed |= huabt.HandleEvent(e);
    // 右上状态栏：人物头像/召唤头像（lua 左键弹起打开人物/召唤）
    consumed |= statusBar.HandleEvent(e, battleMode_);
    return consumed;
}

void GameUI::Update()
{
    huabt.Update();
    statusBar.Update();
    UpdateEmoteButton();
    if (!battleMode_) infoBar.Update();
}

void GameUI::Render(bool battleMode)
{
    battleMode_ = battleMode;
    statusBar.SetScreenSize(SCREEN_W - ui::SafeRight(), SCREEN_H);
    statusBar.Render(battleMode);
    if(battleMode)
        RenderBattle();
    else
        RenderNormal();
}

void GameUI::RenderBottomBar()
{
    // 移动端安全区：整条底图上移、左右内缩（PC/安卓为 0，与原来完全一致）
    const int bx = ui::SafeLeft();
    const int bw = SCREEN_W - bx - ui::SafeRight();
    const int by = ui::SafeBottom();

    if (!bottomBarReady_)
    {
        // 素材缺失兜底：25 高的深色条 + 1px 金边（形状和 lua 底图一致，不至于开着天窗）
        const int h = 25;
        UiDraw::Fill(renderer, bx, SCREEN_H - h - by, bw, h, 22, 20, 18, 255);
        UiDraw::Frame(renderer, bx, SCREEN_H - h - by, bw, h, 150, 118, 60, 255);
        return;
    }
    const WasFrame* f = bottomBarBg_.GetFrame(0);
    if (!f || !f->tex) return;

    const int w = bw;
    const int h = f->height;                 // lua 里就是 spr.高度（25）
    const int y = SCREEN_H - h - by;         // lua 置坐标(0, -spr.高度)，移动端再让开底部安全区
    const int p1 = 50, p2 = 50;              // 资源.lua:164 底图.tcp 的 p1/p2
    const int tw = f->width;

    if (tw <= p1 + p2 || w <= p1 + p2)
    {
        SDL_Rect src{ 0, 0, tw, f->height };
        SDL_Rect dst{ bx, y, w, h };
        UiDraw::Blit(renderer, f->tex, &src, &dst);
        return;
    }

    // 左 50 原样
    {
        SDL_Rect src{ 0, 0, p1, f->height };
        SDL_Rect dst{ bx, y, p1, h };
        UiDraw::Blit(renderer, f->tex, &src, &dst);
    }
    // 右 50 原样（贴可用区域右边）
    {
        SDL_Rect src{ tw - p2, 0, p2, f->height };
        SDL_Rect dst{ bx + w - p2, y, p2, h };
        UiDraw::Blit(renderer, f->tex, &src, &dst);
    }
    // 中段平铺：lua 复制区域(p1,0,tw-p1-p2,h):平铺(w-p1-p2,h)
    {
        const int midW = tw - p1 - p2;
        int x = bx + p1;
        while (x < bx + w - p2)
        {
            int seg = (bx + w - p2) - x;
            if (seg > midW) seg = midW;
            SDL_Rect src{ p1, 0, seg, f->height };
            SDL_Rect dst{ x, y, seg, h };
            UiDraw::Blit(renderer, f->tex, &src, &dst);
            x += seg;
        }
    }
}

void GameUI::RenderNormal()
{
    infoBar.Render();
    RenderBottomBar();
    RenderEmoteButton();
    // lua 按钮栏没有"每按钮一块底图"，直接画按钮精灵本身
    for(int i=0;i<HERO_COUNT;i++)
    {
        heroes[i]->Render();
    }
    huabt.Render();
}

//战斗UI
void GameUI::RenderBattle()
{
    RenderBottomBar();
    RenderEmoteButton();
    for(int i=0;i<HERO_COUNT;i++)
    {
        heroes[i]->Render();
    }
    huabt.Render();
}

bool GameUI::HoverAnyButton(int mx, int my) const
{
    if (HoverChannelButton(mx, my)) return true;
    const WasButton* arr[] = {
        &hero1, &hero2, &hero3, &hero4, &hero5, &hero6,
        &hero7, &hero8, &hero9, &hero10, &hero11, &huabt
    };
    for (const WasButton* b : arr)
        if (b->IsEnabled() && b->HitTest(mx, my)) return true;
    if (emoteBtnReady_ &&
        mx >= emoteBtnRect_.x && mx < emoteBtnRect_.x + emoteBtnRect_.w &&
        my >= emoteBtnRect_.y && my < emoteBtnRect_.y + emoteBtnRect_.h) return true;
    if (statusBar.HoverAny(mx, my, battleMode_)) return true;
    if (infoBar.HoverAny(mx, my)) return true;
    return false;
}

void GameUI::Resize(int w,int h)
{
    SCREEN_W = w;
    SCREEN_H = h;
    // 移动端安全区（PC/安卓为 0，坐标不变）：右侧按钮左移、底部上移、左侧控件右移
    const int safeR = ui::SafeRight();
    const int safeB = ui::SafeBottom();
    // 右上角状态栏：把可用宽度减掉右侧内缩，右对齐的坐标整体左移，避开圆角/刘海
    statusBar.SetScreenSize(w - safeR, h);
    infoBar.SetScreenSize(w, h);
    const int offsetY = 29;
    for(int i=0;i<HERO_COUNT;i++)
    {
        heroes[i]->SetPosition(SCREEN_W-offsetX[i]-safeR,SCREEN_H-offsetY-safeB);
    }
    huabt.SetPosition(50+ui::SafeLeft(),SCREEN_H-28-safeB);
    LayoutEmoteButton();
    LayoutChannelButton();
}

// ============================================================================
//  左下角频道按钮 + 弹出列表（对齐 lua 界面\界面\聊天栏.lua）
//    频道按钮  399-421：输入区域 (0,0)，6 张精灵 gires2/0x*.tcp，41x25
//    频道控件  375-397：弹出控件 = border.tcp 九宫拉伸 40x115，
//                       列表 6 行（当前/队伍/帮派/世界/ＧＭ/私聊），
//                       文字白色，焦点色 (73,133,133)
//                       置坐标(x+3, y - 控件高 - 5)
// ============================================================================

void GameUI::LoadChannelSprites()
{
    if (!renderer) return;

    std::vector<uint8_t> bytes;
    int ok = 0;
    for (int i = 0; i < CHANNEL_COUNT; ++i)
    {
        if (ReadLooseResFile(ChatChannel::SpriteTcp(i), bytes) &&
            channelSpr_[i].LoadFromMemory(renderer, bytes.data(), bytes.size()))
        {
            ++ok;
        }
        else
        {
            Log("[CHANNEL] 频道按钮素材缺失: %s\n", ChatChannel::SpriteTcp(i));
        }
    }
    if (ok < CHANNEL_COUNT)
    {
        channelReady_ = false;
        Log("[CHANNEL] 频道按钮素材不全（%d/%d），按钮不显示\n", ok, CHANNEL_COUNT);
        return;
    }

    // 弹出列表底（lua 频道控件 取拉伸精灵_宽高('gires/main/border.tcp', 40, 115)）
    if (ReadLooseResFile("gires/main/border.tcp", bytes))
        channelMenuBg_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    else
        Log("[CHANNEL] 列表底图缺失: gires/main/border.tcp（用纯色兜底）\n");

    channelReady_ = true;
    channelSpriteIdx_ = -1;

    channelbt.OnClick = [this]()
    {
        channelMenuOpen_ = !channelMenuOpen_;
        channelMenuHover_ = -1;
        if (channelMenuOpen_) LayoutChannelMenu();
        Log("[CHANNEL] 频道菜单%s\n", channelMenuOpen_ ? "打开" : "收起");
    };

    ChatChannel::LogModuleStatus();
    SyncChannelButton();

    // 自检：GDXY2_CHANNELMENU=0 启动就展开频道列表（截图核对用）
    //       GDXY2_CHANNELMENU=1..6 展开后直接选第 N 项（核对按钮换图/频道切换）
    if (const char* v = getenv("GDXY2_CHANNELMENU"))
    {
        channelMenuOpen_ = true;
        LayoutChannelMenu();
        int pick = atoi(v);
        if (pick >= 1 && pick <= CHANNEL_COUNT)
            PickChannel(pick - 1);
        Log("[CHANNEL] 自检频道菜单：open=%d 选中=%d\n", channelMenuOpen_ ? 1 : 0, pick);
    }

    // 自检：GDXY2_CHANNELCLICK=1..6 用合成鼠标事件走完整点击链路
    //   （点按钮 → 弹列表 → 点第 N 行），验证不是只有自检直调能用
    if (const char* v = getenv("GDXY2_CHANNELCLICK"))
    {
        const SDL_Rect& b = channelbt.GetRect();
        SDL_Event ev;
        SDL_zero(ev);
        ev.type = SDL_MOUSEBUTTONDOWN;
        ev.button.button = SDL_BUTTON_LEFT;
        ev.button.x = (Sint32)(b.x + b.w / 2);
        ev.button.y = (Sint32)(b.y + b.h / 2);
        HandleChannelEvent(ev);
        ev.type = SDL_MOUSEBUTTONUP;
        HandleChannelEvent(ev);

        int row = atoi(v) - 1;
        if (row >= 0 && row < CHANNEL_COUNT && channelMenuOpen_)
        {
            ev.type = SDL_MOUSEBUTTONDOWN;
            ev.button.x = (Sint32)(channelMenu_.x + channelMenu_.w / 2);
            ev.button.y = (Sint32)(channelMenu_.y + 5 + row * 18 + 9);
            HandleChannelEvent(ev);
            ev.type = SDL_MOUSEBUTTONUP;
            HandleChannelEvent(ev);
        }
        Log("[CHANNEL] 自检点击链路：menuOpen=%d channel=%d\n",
            channelMenuOpen_ ? 1 : 0, ChatBox::Get().Channel());
    }
}

void GameUI::SyncChannelButton()
{
    if (!channelReady_) return;

    int cur = ChatBox::Get().Channel();
    if (cur < 0 || cur >= CHANNEL_COUNT) cur = 0;

    if (cur != channelSpriteIdx_)
    {
        // 换精灵就是"改名字"：lua 频道按钮:初始化(v) 里 置正常精灵(getspr(list[v]))
        channelbt.InitFromSprite(renderer, &channelSpr_[cur]);
        channelSpriteIdx_ = cur;
    }
    LayoutChannelButton();
}

void GameUI::LayoutChannelButton()
{
    if (!channelReady_ || channelSpriteIdx_ < 0) return;

    int w = channelSpr_[channelSpriteIdx_].GetWidth();
    int h = channelSpr_[channelSpriteIdx_].GetHeight();
    if (w <= 0) w = 41;
    if (h <= 0) h = 25;

    // lua 输入区域 = 屏幕底部 25 高（快速工具栏/底图.tcp 323x25），频道按钮 在 (0,0)
    //   移动端：最左侧是刘海/圆角死区，整体右移 SafeLeft()、上移 SafeBottom()（PC/安卓为 0）
    channelbt.SetBounds(ui::SafeLeft(), SCREEN_H - h - ui::SafeBottom(), w, h);
    if (channelMenuOpen_) LayoutChannelMenu();
}

void GameUI::LayoutChannelMenu()
{
    // lua 频道控件：40x115，置坐标(x + 3, y - 频道控件.高度 - 5)
    channelMenu_.w = 40;
    channelMenu_.h = 115;
    const SDL_Rect& b = channelbt.GetRect();
    channelMenu_.x = b.x + 3;
    channelMenu_.y = b.y - channelMenu_.h - 5;
    if (channelMenu_.x < 0) channelMenu_.x = 0;
    if (channelMenu_.y < 2) channelMenu_.y = 2;
}

int GameUI::ChannelRowAt(int mx, int my) const
{
    if (!channelMenuOpen_) return -1;
    for (int i = 0; i < CHANNEL_COUNT; ++i)
    {
        // lua 列表 (5,5,40,170) 行间距 3：6 行塞进 115 高 → 行高 18，首行 y=5
        SDL_Rect row = { channelMenu_.x + 2, channelMenu_.y + 5 + i * 18,
                         channelMenu_.w - 4, 18 };
        if (mx >= row.x && mx < row.x + row.w && my >= row.y && my < row.y + row.h)
            return i;
    }
    return -1;
}

void GameUI::DrawChannelMenu()
{
    if (!channelReady_ || !channelMenuOpen_) return;
    const SDL_Rect& m = channelMenu_;

    // border.tcp 本身只有一圈边框、中间是透明的，直接九宫拉伸会让底下的聊天文字透上来，
    // 读不清列表项 → 先垫一层和聊天面板同色系的黑底（同 ChatBox 的频道菜单 205）
    UiDraw::Fill(renderer, m.x, m.y, m.w, m.h, 0, 0, 0, 205);

    const WasFrame* bg = channelMenuBg_.GetFrame(0);
    if (bg && bg->tex)
        UiDraw::NineSlice(renderer, bg->tex, bg->width, bg->height,
                          m.x, m.y, m.w, m.h, 8);

    TextStyle st;
    st.size = 12;
    st.bold = false;
    st.align = TextAlign::Center;
    st.shadow = true;
    for (int i = 0; i < CHANNEL_COUNT; ++i)
    {
        SDL_Rect row = { m.x + 2, m.y + 5 + i * 18, m.w - 4, 18 };
        if (i == channelMenuHover_)
            UiDraw::Fill(renderer, row.x, row.y, row.w, row.h, 73, 133, 133, 255);
        st.color = (i == ChatBox::Get().Channel())
                 ? SDL_Color{ 255, 235, 170, 255 }
                 : SDL_Color{ 255, 255, 255, 255 };
        TextRender::Get().DrawIn(ChatChannel::Name(i), row, st);
    }
}

void GameUI::PickChannel(int idx)
{
    if (idx < 0 || idx >= CHANNEL_COUNT) return;
    ChatBox::Get().SetChannel(idx);
    SyncChannelButton();
    channelMenuOpen_ = false;
    channelMenuHover_ = -1;
    Log("[CHANNEL] 选中频道 → %s（频道ID %d）\n", ChatChannel::Name(idx), idx + 1);
}

bool GameUI::HandleChannelEvent(const SDL_Event& e)
{
    if (!channelReady_) return false;

    if (e.type == SDL_MOUSEMOTION)
    {
        SyncChannelButton();
        channelbt.HandleEvent(e);
        channelMenuHover_ = ChannelRowAt(e.motion.x, e.motion.y);
        return false;
    }
    if (e.type != SDL_MOUSEBUTTONDOWN && e.type != SDL_MOUSEBUTTONUP) return false;
    if (e.button.button != SDL_BUTTON_LEFT) return false;

    const int mx = e.button.x, my = e.button.y;

    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        if (channelMenuOpen_)
        {
            if (ChannelRowAt(mx, my) >= 0) return true;      // 列表行：先吃掉，弹起时选
            if (!channelbt.HitTest(mx, my))
            {
                channelMenuOpen_ = false;                   // 点别处收起（lua 弹窗同理）
                channelMenuHover_ = -1;
            }
        }
        return channelbt.HandleEvent(e);
    }

    // 弹起：列表行 → 选频道（换按钮精灵 + 换发送频道）
    if (channelMenuOpen_)
    {
        int row = ChannelRowAt(mx, my);
        if (row >= 0) { PickChannel(row); return true; }
    }
    bool clicked = channelbt.HandleEvent(e);
    if (clicked && channelMenuOpen_) LayoutChannelMenu();
    return clicked;
}

void GameUI::RenderChannelButton()
{
    if (!channelReady_) return;
    SyncChannelButton();
    channelbt.Render();
    if (channelMenuOpen_) DrawChannelMenu();
}

bool GameUI::HoverChannelButton(int mx, int my) const
{
    if (!channelReady_) return false;
    if (channelbt.HitTest(mx, my)) return true;
    return ChannelRowAt(mx, my) >= 0;
}

// ============================================================================
//  表情按钮（lua 界面\界面\按钮栏.lua:151）
//    local 表情按钮 = 界面层:创建按钮('表情按钮', -361, -23, 50, 50)
//    tcp = __res:get('gires/emote/41.tca')
//    self:置正常精灵(tcp:取精灵(1):置中心(0, 0))
//    ani = tcp:取动画(1):置中心(0, -24):播放(true)  → 经过/按下精灵
//    self:左键弹起 → 窗口层:打开表情()
//    self:键盘弹起 Alt+0 → 同上
//  素材 41.tca：46x19、8 帧、key(12,24)。原「人物」小人（hero12）已删除，
//  这一格改由表情按钮占用：右边缘贴小人原右边缘（屏宽-323），垂直与按钮行居中，
//  实际占 (屏宽-369, 屏高-24, 46x19)；悬停/按下按 lua 的 0.125 秒/帧循环播放。
// ============================================================================

void GameUI::LoadEmoteButton()
{
    if (!renderer) return;
    std::vector<uint8_t> bytes;
    if (!ReadLooseResFile("gires/emote/41.tca", bytes) ||
        !emoteBtnSpr_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        emoteBtnReady_ = false;
        Log("[EMOTE] 表情按钮素材缺失: gires/emote/41.tca（按钮不显示，Alt+0 仍可开表情窗）\n");
        return;
    }
    const WasFrame* f = emoteBtnSpr_.GetFrame(0);
    if (!f || f->width <= 0 || f->height <= 0)
    {
        emoteBtnReady_ = false;
        Log("[EMOTE] 表情按钮素材帧为空: gires/emote/41.tca\n");
        return;
    }
    // 精灵第一帧 = lua 的 取精灵(1)；默认 FrameKey 锚点，绘制位置 = 位置 - 帧 key
    emoteBtnSpr_.SetFrame(0);
    emoteBtnReady_ = true;
    LayoutEmoteButton();
    Log("[EMOTE] 表情按钮就绪 帧=%d 尺寸=%dx%d key=%d,%d 位置=%d,%d\n",
        emoteBtnSpr_.GetTotalFrames(), emoteBtnRect_.w, emoteBtnRect_.h,
        emoteKeyX_, emoteKeyY_, emoteBtnRect_.x, emoteBtnRect_.y);
}

void GameUI::LayoutEmoteButton()
{
    if (!emoteBtnReady_) return;
    const WasFrame* f = emoteBtnSpr_.GetFrame(0);
    if (!f) return;
    emoteKeyX_ = f->keyX;
    emoteKeyY_ = f->keyY;
    // 已删除原「人物」小人（hero12，槽位 x = 屏宽-348..屏宽-323），这一格改由表情按钮占用：
    //   水平：右边缘贴小人原来的右边缘（屏宽-323），往右 6px 就是最左的「宝宝」按钮（屏宽-317）；
    //   垂直：和 29 高的按钮行居中对齐（按钮行 y=屏高-29..屏高，中心 屏高-14.5 → 19 高的图标 y=屏高-24）。
    //   绘制位置 = 矩形 + 帧 key（Was 默认 FrameKey 锚点会对到该点）。
    emoteBtnRect_.w = f->width;
    emoteBtnRect_.h = f->height;
    emoteBtnRect_.x = (SCREEN_W - 323 - ui::SafeRight()) - f->width;
    emoteBtnRect_.y = SCREEN_H - 24 - ui::SafeBottom();
}

void GameUI::UpdateEmoteButton()
{
    if (!emoteBtnReady_) return;
    if (!emoteBtnHover_ && !emoteBtnPressed_)
    {
        if (emoteBtnSpr_.GetCurrentFrame() != 0) emoteBtnSpr_.SetFrame(0);
        return;
    }
    const int total = emoteBtnSpr_.GetTotalFrames();
    if (total <= 0) return;
    // lua 资源\tcp.lua：帧率 0.125 秒/帧 → 8 帧/秒，循环播放
    const int idx = (int)((SDL_GetTicks() - emoteBtnT0_) / 125u) % total;
    emoteBtnSpr_.SetFrame(idx);
}

void GameUI::RenderEmoteButton()
{
    if (!emoteBtnReady_) return;
    // 绘制位置传 key 点：Was 默认 FrameKey 锚点会把帧 key 对到该点
    emoteBtnSpr_.Render(renderer, emoteBtnRect_.x + emoteKeyX_, emoteBtnRect_.y + emoteKeyY_);
}

bool GameUI::HandleEmoteEvent(const SDL_Event& e)
{
    if (!emoteBtnReady_) return false;

    auto inside = [&](int mx, int my) {
        return mx >= emoteBtnRect_.x && mx < emoteBtnRect_.x + emoteBtnRect_.w &&
               my >= emoteBtnRect_.y && my < emoteBtnRect_.y + emoteBtnRect_.h;
    };

    switch (e.type)
    {
    case SDL_MOUSEMOTION:
    {
        const bool in = inside(e.motion.x, e.motion.y);
        if (in && !emoteBtnHover_)
        {
            emoteBtnHover_ = true;
            emoteBtnT0_ = SDL_GetTicks();      // 进入悬停：动画从头播
        }
        else if (!in && emoteBtnHover_)
        {
            emoteBtnHover_ = false;
            if (!emoteBtnPressed_) emoteBtnSpr_.SetFrame(0);
        }
        return false;
    }
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        if (!inside(e.button.x, e.button.y)) return false;
        emoteBtnPressed_ = true;
        emoteBtnT0_ = SDL_GetTicks();
        return true;
    case SDL_MOUSEBUTTONUP:
    {
        if (e.button.button != SDL_BUTTON_LEFT) return false;
        const bool clicked = emoteBtnPressed_ && inside(e.button.x, e.button.y);
        emoteBtnPressed_ = false;
        if (clicked)
        {
            if (emoteOnClick) emoteOnClick();
            return true;
        }
        return false;
    }
    default:
        break;
    }
    return false;
}