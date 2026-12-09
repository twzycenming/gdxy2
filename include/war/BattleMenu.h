#pragma once
#include "utils.hpp"
#include "WasButton.h"
#include "BattleCursor.h"
// ============================================================================
//  BattleMenu.h  --  P4：战斗指令菜单（窗口 / 按钮 / 倒计时 / 目标选择）
//
//  对齐 Lua 客户端 界面\窗口\战斗\战斗_人物菜单.lua：
//    窗口 60x180，底图 'ui/rwfs.tcp'
//    8 个按钮 (3, 3 + (k-1)*22)，图标 'gires2/0x......tca'
//        法术 / 道具 / 防御 / 保护 / 召唤 / 召还 / 捕捉 / 逃跑
//    打开位置 ((屏宽 - 60 - 40), (屏高 - 180) / 2)
//    快捷键 Alt+W 法术、Alt+E 道具、Alt+D 防御、Alt+T 保护、Alt+B 捕捉、Alt+A 物理
//  倒计时对齐 辅助\战斗_倒时.lua：'misc/war/%d.tcp' 数字，每秒 -1
//
//  与原设计的差别（按用户要求）：菜单等待时间 60 秒 -> 5 秒，超时自动物理攻击。
//
//  素材来源：WDF 里没有这几张界面图（实测 'ui\rwfs.tcp' / 'gires2\0x...tca' 全部
//  missing），所以改为"先查 WDF，查不到就去解包目录 D:/GGELUA2/projects/dahua/xy2/data
//  读原始文件"，两边都是同一份美术资源。
// ============================================================================

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Was.h"
#include "BattleTypes.h"

class Image;

class BattleMenu
{
public:
    // 一个可选单位的屏幕框（点它 = 选中它）
    struct Slot
    {
        int pos = 0;
        bool enemy = false;
        bool selfUnit = false;      // 当前正在下指令的单位本身：保护不能点自己（服务端 self.位置）
        int x = 0, y = 0, w = 80, h = 120;
        std::string name;
    };

    // 指令种类（与 BattleField::Cmd::kind 一致）
    enum Kind
    {
        KNone    = 0,
        KPhys    = 1,    // 物理攻击
        KSkill   = 2,    // 法术（龙卷雨击）
        KDefend  = 4,    // 防御
        KFlee    = 5,    // 逃跑
        KProtect = 6,    // 保护（点己方一个人）
        KSummon  = 7,    // 召唤（skill = 备用召唤兽下标）
        KSummonBack = 8, // 召还
        KCatch   = 9,    // 捕捉（点野怪）
        KItem    = 10,   // 道具（skill = 道具 id）
    };

    BattleMenu();
    ~BattleMenu();

    void SetRenderer(SDL_Renderer* r) { renderer_ = r; }
    void SetFont(TTF_Font* f) { font_ = f; }
    void SyncTargets(const std::vector<Slot>& slots) {
        slots_ = slots;
        // 诊断：把目标框坐标打出来（实机核对点击热区用，每 180 次同步打一次）
        static int dumpTick = 0;
        if ((dumpTick++ % 180) == 0)
            for (const Slot& sl : slots_)
                Log("[MENU] slot pos=%d enemy=%d rect=%d,%d,%d,%d\n",
                    sl.pos, (int)sl.enemy, sl.x, sl.y, sl.w, sl.h);
    }

    void Reset();                              // 关菜单、清指令
    // P5：把英雄会的技能 id 和各自熟练度灌进来（列表按页显示，熟练度用于显示 MP 消耗）
    void SetSkills(const std::vector<int>& ids, double prof,
                   const std::vector<double>& skillProfs = {});
    void Update(float dt, bool menuOpen, float left);   // 倒计时（本地平滑显示）
    void Draw(SDL_Renderer* r, bool menuOpen, float left, const std::vector<Unit>* units);
    // 法术窗单独一层：主循环在聊天框（RenderHUD）之后调，窗口压在信息面板之上
    void DrawSpellLayer(SDL_Renderer* r, const std::vector<Unit>* units);

    // 返回 true = 事件已被菜单吃掉（主循环不要再处理）
    bool HandleEvent(const SDL_Event& e);

    // 统一鼠标指针（lua 界面/鼠标层.lua）：主循环每帧取一次，
    //   进游戏后 Enable(true) 常驻自绘，按钮/超链接悬停切 手指形状
    BattleCursor& Cursor() { return cursor_; }

    bool HasCommand() const { return cmdReady_; }
    int  CommandKind() const { return cmdKind_; }
    int  CommandTarget() const { return cmdTarget_; }
    int  CommandSkill() const { return cmdSkill_; }
    // 这条指令是不是"召唤兽菜单"出的（出指令时记录，之后 SummonMode 切回人物也不影响判定）
    bool CommandFromSummon() const { return cmdFromSummon_; }
    void ClearCommand() { cmdReady_ = false; cmdKind_ = KNone; }

    // 菜单是否正在等玩家选目标（主循环用来压掉地图点击/提示）
    bool IsOpen() const { return st_ != S_None; }

    // ---- 召唤兽指令面板（Lua 界面\窗口\战斗\战斗_召唤菜单.lua）----
    //   窗口 60x92，底图 'ui/zhfs.tcp'，4 键 (3, 3 + (k-1)*22)，
    //   图标与人物菜单前 4 个完全一样：法术 / 道具 / 防御 / 保护；物理=直接点敌方。
    void SetSummonMode(bool on);
    bool SummonMode() const { return summonMode_; }

    // 资源是否就绪（自检/探针用：会触发加载）
    bool Ready();

    // 外部（主循环）往菜单顶部推一条短提示（Lua 窗口层:提示窗口 的等价物）
    void ShowToast(const char* utf8);

    // 多召唤列表：备用召唤兽名字（主循环每帧灌一次，"召唤"时从中挑一只）
    void SetSummonNames(const std::vector<std::string>& names) { summonNames_ = names; }

    // ---- 战斗中"道具"按钮 → 真正的道具窗（lua 战斗_人物菜单.lua:31-35）----
    //   lua 的做法：点"道具"不是弹自绘列表，而是 窗口层:打开战斗道具(nid)，
    //   弹出界面\窗口\道具\道具.lua 那个背包窗（6x4 物品网格），右键选出"战斗是否可用"的药，
    //   拿到道具 id 后再走"选择目标"。这里同理：
    //     · ClickButton(道具) → 回调 OnRequestBag（主循环去弹 BagWindow 的战斗模式）
    //     · 背包里选好药 → ArmItem(id) → 进入选目标（鼠标变道具形状）
    std::function<void()> OnRequestBag;
    void ArmItem(int itemId);

    // ---- BUFF 图标栏（内丹特效）--------------------------------------------
    //   与 slots_ 同序：一个单位一个 tag，id=0 表示没有图标。
    //   服务端 内丹特效 BUFF 统一叫"内丹特效"、id 取 _bid[转生+1]，所以这里
    //   单独带上内丹名（1301~1317 是同组 4 个内丹共用 4 个 id，只看 id 分不出是谁）。
    struct BuffTag { int id = 0; std::string name; };
    void SetUnitBuffs(const std::vector<BuffTag>& tags) { buffs_ = tags; }
    const std::vector<BuffTag>& UnitBuffs() const { return buffs_; }

    // 视口尺寸（有渲染器时以渲染器为准；无渲染器时用于布局自检）
    void SetViewport(int w, int h);

    // 自检用：当前页第 i 行 / 第 i 个按钮的屏幕矩形（返回 false = 该格子不存在）
    bool RowRect(int i, int* x, int* y, int* w, int* h) const;
    bool ButtonRect(int i, int* x, int* y, int* w, int* h) const;

    // ---- 法术窗（Lua 界面\窗口\战斗\战斗_法术界面.lua）----
    //   底图 gires/main/border.tcp 九宫拉伸（p1..p4=5）：人物 420x350 / 召唤 290x290
    //   6 个 140x180 区域（5,5 / 145,5 / 285,5 / 10,185 / 150,185 / 290,185）
    //   每区：竖排标题(0,0,20,150) + 列表(20,0,120,150)，行高 28 行距 3
    //   行内：图标 magic/icon/%04d.tga 拉伸 28x28、名字 (30,5) F16B、
    //         MP/HP 不够在 (x+13,y+12) 盖 gires4/通用/小叹号.tcp
    struct SpellRow
    {
        int         skillId   = 0;
        std::string name;
        int         icon      = 0;       // 0 = 法门/法宝（lua 对那 15 个技能不画图标）
        double      costMp    = 0.0;
        double      costHp    = 0.0;
        bool        forgotten = false;   // 预留给 lua 的 t.遗忘（本机数据里没有）
        bool        hasSchool = false;   // 有【门派】→ 坐标提示多 门派/师傅/法系/熟练度 四行
        std::string school, master, family, desc;
    };
    struct SpellArea
    {
        int x = 0, y = 0;                // 相对窗口左上
        std::string label;               // 竖排标题
        std::vector<SpellRow> rows;
        int scroll = 0;                  // 可视 5 行，超出靠滚轮
    };

    // 自检用：第 area 区第 row 行的屏幕矩形（false = 不可见）
    bool SpellRowRect(int area, int row, int* x, int* y, int* w, int* h) const;
    bool IsListOpen() const { return st_ == S_Skill || st_ == S_Item || st_ == S_Summon; }
    // 关掉 法术/道具/召唤 列表回到指令态（「自动」按钮生效时用：指令已由外部提交，
    //   列表窗口不能让它在下一回合又弹出来）
    void CloseListState();
    int  ArmedKind() const { return armKind_; }
    int  ArmedSkill() const { return armSkill_; }

    // 指针层（lua 界面\自定义.lua 自绘按钮 获得回调 → 鼠标层:手指形状）：
    //   鼠标是否压在可点的指令按钮 / 技能列表行上 → 主循环把自绘指针切成 手指(c)
    bool HoverButtonAt(int mx, int my) const;
    bool HoverRowAt(int mx, int my) const;
    bool HoverAnyAt(int mx, int my) const { return HoverButtonAt(mx, my) || HoverRowAt(mx, my); }

    // 自检钩子：等价于在指令态点「法术」/按 Alt+S，直接打开法术窗（配合 GDXY2_SHOT 截图核对）
    void DebugOpenSpellWindow();
    // 自检钩子：直接打开「召唤」备用召唤兽列表（GDXY2_SUMMONCLICK 用）
    void DebugOpenSummonList();
    bool DebugRowRect(int row, int* x, int* y, int* w, int* h) const;   // 当前页第 row 行的矩形
    void DebugClickButton(int i) { ClickButton(i); }                   // 等价于点第 i 个指令按钮

private:
    enum State { S_None = 0, S_Menu, S_Skill, S_Target, S_Item, S_Summon };

    bool LoadAll();                    // 懒加载：底图 + 8 按钮 + 数字
    Was*  GetSprite(const char* wasPath, std::vector<std::unique_ptr<Was>>& pool);
    void  Layout();                    // 算面板/按钮的位置（随窗口尺寸变）
    void  ClickButton(int i);
    bool  ClickSlot(int mx, int my, int kind, int skill);   // 点在某个单位上就提交指令
    int   RandomEnemy();                                    // 随机一个存活敌人的位置
    void  Submit(int kind, int target, int skill);
    void  Toast(const char* s);
    bool  SlotAllowed(const Slot& s) const;   // 当前武装的指令能不能点这个单位
    int   ListCount() const;                  // 当前列表条数（技能 / 道具）
    void  FillItemList();                     // 道具列表（按效果值排序）
    void  DrawItemList(SDL_Renderer* r);      // 道具列表（战斗可用集，画真实道具图）
    SDL_Texture* ItemIcon(int id);            // item/item120/<id>.tga → 缩放进列表行
    void  ClearItemIcons();
    void  DrawSummonList(SDL_Renderer* r);    // 备用召唤兽列表
    int   ArmCount() const { return (st_ == S_Item) ? (int)items_.size() : (int)skills_.size(); }

    void  DrawPanel(SDL_Renderer* r);
    // ---- 战斗鼠标指针（Lua 界面\鼠标层.lua）----
    //   形状/素材/循环播放在 BattleCursor 里统一管；这里只管"当前该用哪种形状"
    //   攻击(n/o 14/15)、保护(p/q 16/17)、道具(r/s 18/19)、捕捉(t/u 20/21)、法术(j/k 10/11)
    void  UpdateCursor();                     // 每帧算模式 + 悬停命中 + 允许与否
    void  DrawBuffIcons(SDL_Renderer* r);   // BUFF 图标栏（内丹特效，画在单位框左下角）

    // ---- 法术窗 ----
    void  BuildSpellWindow(const std::vector<Unit>* units);   // 打开/刷新内容（分区 + 排序 + 标题）
    void  LayoutSpellWindow();                               // 居中 + 6 个区域坐标
    void  DrawSpellWindow(SDL_Renderer* r);                  // 底图/标题/列表/小叹号/关闭按钮
    void  DrawSpellTips(SDL_Renderer* r);                    // 技能提示 + 坐标提示（两个鼠标浮窗）
    bool  HandleSpellDown(int mx, int my, int button);       // 法术窗里的左/右键
    bool  SpellRowAt(int mx, int my, int* area, int* row) const;
    bool  SpellAreaVisible(int i) const;                     // 召唤模式只显示前两区
    SDL_Texture* SpellIcon(int icon);                        // magic/icon/%04d.tga
    void  ClearSpellIcons();
    void  LayoutSkillRows();
    int   SkillRowsPerPage() const { return 7; }
    int   RowsPerPage() const { return (st_ == S_Item) ? 4 : 7; }   // 道具行走 lua 道具格大小
    int   RowH() const { return (st_ == S_Item) ? 52 : 26; }        // 道具行 48 图标 + 2*2 边
    void  DrawCountdown(SDL_Renderer* r, float left);
    void  DrawTargets(SDL_Renderer* r, const std::vector<Unit>* units);
    void  DrawHints(SDL_Renderer* r);
    void  Text(SDL_Renderer* r, const char* s, int x, int y, SDL_Color c, bool centerX = false);

private:
    SDL_Renderer* renderer_ = nullptr;
    TTF_Font*     font_     = nullptr;

    bool loaded_    = false;
    bool loadTried_ = false;

    Was* panel_      = nullptr;   // ui/rwfs.tcp（人物菜单 60x180）
    Was* summonPanel_= nullptr;   // ui/zhfs.tcp（召唤菜单 60x92）
    bool summonMode_ = false;     // true → 画召唤菜单（4 键）
    int  nBtn_       = 8;         // 当前面板按钮数
    Was* btn_[8]     = { nullptr };
    std::vector<WasButton> btns_;      // 8 个指令按钮统一走 WasButton（与登录页同一套）
    Was* digit_[10]  = { nullptr };

    std::vector<std::unique_ptr<Was>> pool_;

    State st_      = S_None;
    bool  menuVis_ = false;      // 指令面板这一帧是否画着（Update(menuOpen) 同步，供 HoverButtonAt 用）
    int   armKind_ = KNone;      // 已武装、等点目标
    int   armSkill_= 0;
    int   mx_ = 0, my_ = 0;

    bool cmdReady_   = false;
    int  cmdKind_    = KNone;
    int  cmdTarget_  = 0;
    int  cmdSkill_   = 0;
    bool cmdFromSummon_ = false;   // Submit 时记录来源菜单（true=召唤兽菜单）

    float  toastTtl_ = 0.0f;
    std::string toast_;

    std::vector<Slot> slots_;

    // 布局（窗口尺寸变化后由 Layout() 重算）
    int  pw_ = 60, ph_ = 180;   // 面板
    int  px_ = 0,  py_ = 0;
    struct BRect { int x, y, w, h; };
    BRect brect_[8] = {};
    // 技能列表
    int  slx_ = 0, sly_ = 0, slw_ = 210, slh_ = 96;
    BRect srow_[7]  = {};        // 一页最多 7 行
    int  srowCount_ = 0;         // 本页实际行数
    BRect sprev_ = {}, snext_ = {};   // 上下翻页按钮
    std::vector<int> skills_;    // 英雄会的技能 id
    std::vector<double> skillProfs_; // 各技能独立熟练度，与 skills_ 同下标
    std::vector<int> items_;     // 背包里战斗可用的道具 id（道具列表用）
    std::vector<int> itemCounts_;// 对应库存数量（列表右侧显示 ×N）
    std::vector<std::string> summonNames_;   // 备用召唤兽名字
    std::vector<BuffTag> buffs_;             // BUFF 图标栏（与 slots_ 同序）
    Was* buffFrame_ = nullptr;               // gires3/button/buff-di.tcp（22x22 格子边框）
    // 战斗鼠标指针（gires/cursor/a..v.tca，循环播放的自绘指针）
    BattleCursor cursor_;
    double prof_ = 1000.0;       // 熟练度（算 MP 消耗）
    int    page_ = 0;            // 当前页
    int    vw_ = 1366, vh_ = 768;// 视口（无渲染器时的布局依据）
    int    hoverRow_ = -1;

    // 战斗道具列表的真实道具图标（与背包同一套 item/item120/<id>.tga）
    std::map<int, Image*> itemIcons_;
    std::map<int, bool>   itemIconMissing_;

    // ---- 法术窗（战斗_法术界面.lua）----
    bool      spellNeedBuild_ = true;      // 内容脏了：下一帧 Draw 重建
    int       spellW_ = 420, spellH_ = 350;
    int       spx_ = 0, spy_ = 0;          // 窗口左上（每帧按视口居中）
    double    spellMp_ = 0.0, spellHp_ = 0.0;   // 施法者当前 MP/HP（小叹号 & 技能提示用）
    SpellArea areas_[6];
    Was*      spellBorder_ = nullptr;      // gires/main/border.tcp
    Was*      spellBang_   = nullptr;      // gires4/通用/小叹号.tcp
    Was*      spellClose_  = nullptr;      // ui2/关闭_1.tcp（创建关闭按钮3）
    Was*      spellTipBg_  = nullptr;      // gires4/经典红木/元件按钮/透明框_2.tcp（坐标提示底）
    std::map<int, Image*> spellIcons_;
    std::map<int, bool>   spellIconMissing_;

    float luanTimer_ = 0.0f;    // 数字动画计时（不影响真实倒计时）
};
