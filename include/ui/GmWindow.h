#pragma once
// ============================================================================
//  GmWindow.h -- F12 GM / 测试管理面板（单机版）
//
//  lua 客户端 main.lua 的 F12 分支只留了 `--__GMUI = require('GMUI')`，
//  GMUI.lua 并不在项目里；服务端也只有 添加物品/改仙玉/查询角色 等 RPC。
//  这里按现有 C++ 能力补一个测试面板，让测试角色能快速拿到强力装备，
//  否则活动怪（火德星君、龙王等）打不动、无法验收。
//
//  功能：
//    · GM 神装：按性别给 武器/帽子/衣服/项链/鞋子/披风 共 6 件，直接穿上
//    · 添加物品：输入名称 + 数量，走 ItemStore 叠加入库
//    · 补满气血/魔法
//    · 一键升到 180 级（保留已穿装备加成）
//    · 仙玉 +100000
//    · 活动次数清零（改角色 数据 blob，不写 daily.txt）
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "MultiSelectButton.h"
#include "TextBox.h"

struct RoleInfo;

class GmWindow : public UIWindow
{
public:
    static const int kPanelW = 520;
    static const int kPanelH = 540;

    GmWindow();
    ~GmWindow() override;

    bool Init(SDL_Renderer* r, RoleInfo* role, int screenW = 0, int screenH = 0);
    void SetRole(RoleInfo* role) { role_ = role; }

    // 地图跳转：两个下拉框共用左边输入框与「跳转」按钮
    //   SetMapList    = 下拉框 0「新」：装饰表 scene_ani_all.bin 里扫出的图
    //   SetOldMapList = 下拉框 1「旧」：assets/data/misc/aninfo/<号>.dat（旧地图特效坐标表）
    //   两个列表元素都是 (地图号, 该图特效/装饰条数)
    void SetMapList(const std::vector<std::pair<int, int>>& list);
    void SetOldMapList(const std::vector<std::pair<int, int>>& list);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void Refresh();

    // ── 调试显示复选框（面板底部，勾选后直接在地图上叠对应调试效果）──────
    //   障碍         : 红色障碍格（astar 障碍点）
    //   遮罩         : 地图遮罩的调试边框（复用原 g_showMaskDebug 接口，同 GDXY2_MASKBORDER）
    //   地图特效调试 : 新格式地图装饰的白框 + 编号；同时是编辑模式（GM 可左键点选、按住鼠标拖动，Alt+S 写回 scene_ani_*.bin）
    //   动画边框     : NPC / 刷出的怪 / 角色 / 假人 当前动画帧的调试边框（GM 可点选后按住鼠标拖动，Alt+S 保存）
    //   传送点边框   : 地图 Jump 踩点传送点动画的白色边框（GM 可选中后按住鼠标拖动调坐标，Alt+S 写回原 inc）
    //   神秘仙人     : 强制显示 1001 长安的隐身 NPC「神秘仙人」（取消则恢复定时隐身）
    //   面板关掉后勾选状态仍保持（成员不销毁）
    bool ShowObstacles()   const;
    bool ShowMaskBorder()  const;
    bool MapFxDebug()      const;
    bool ShowAnimBorder()  const;
    bool ShowJumpBorder()  const;
    bool ShowStealthNpc()  const;
    bool Inited() const { return inited_; }

    // 自检口子（命令行用，等价于用户点一下 / 点「跳转」）
    void DebugOpenCombo();          // 展开「新」下拉（截图核对用）
    void DebugOpenOldCombo();       // 展开「旧」下拉（aninfo 那批图）
    void DebugGoto(int mapId);      // 填地图号并直接跳转（跨图实测用）
    void DebugNotify(const std::string& msg) { Notify(msg); }   // 自检用：走面板真实提示出口

    void Render() override;
    void Update() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 操作后让 main 刷新背包/属性窗等
    std::function<void()> OnChanged;
    // 给左下聊天栏发一条 GM 结果（空回调时只写日志）
    std::function<void(const std::string&)> OnNotify;

    // 跳图请求：GmWindow 不能直接调 doSwitchMap（要在主循环里换 map/重建障碍），
    // 所以只把请求交出去，由 main 写进 npcMenuXfer 走统一切图通道。
    //   参数 = (地图号, 格x, 格y)，格 = 20px
    std::function<void(int /*mapId*/, int /*gx*/, int /*gy*/)> OnGotoMap;

    // 人物属性窗原底部 4 个按钮迁到这里；回调仍由 main 复用属性窗成长链路：
    //   保存加点 / +10万经验 / +等级 / +转生
    void SetGrowthCallbacks(std::function<bool()> onSave,
                            std::function<bool()> onAddExp,
                            std::function<bool()> onAddLevel,
                            std::function<bool()> onReincarn);

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    // 地图跳转的一个下拉框：(地图号, 条数) 列表 + 10 行一屏的展开态
    struct MapCombo
    {
        std::vector<std::pair<int, int>> items;   // (地图号, 条数)
        const char* caption = "";                 // 框内左侧字样：新 / 旧
        int  sel = -1;       // 选中下标（-1 = 还没选过，不预设默认值）
        int  scroll = 0;     // 展开时列表第一行下标
        bool open = false;   // 是否展开
        int  hover = -1;     // 悬停行（-1 无）
        SDL_Rect box{};      // 关闭态框体（点它展开/收起）
        SDL_Rect list{};     // 展开态列表区域
        SDL_Rect arrow{};    // 右侧 ▼ 热区
    };

    void Layout();
    void DoGear();
    void DoHeal();
    void DoLevel();
    void DoXianYu();
    void DoReset();
    void DoAddItem();
    void DoSavePoints();
    void DoAddExp();
    void DoAddLevel(bool notify = true);
    void DoReincarn();
    void DoPrepareReincarn3();   // 转生任务3 造状态（2转142+称谓+五法+任务物品）
    void DoPrepareSummonReincarn(); // 召唤兽转生就绪（0转 Lv100 亲密100000）
    void DoPrepareDivineBeast();    // 神兽飞升就绪（超级蝙蝠 Lv100 + 银子 600W）
    void DoGotoSelectedMap();       // 跳到下拉框选中的地图（落点=该图第一条装饰）
    void DoExportWdfTcp();          // 把任意 WDF 的全部哈希资源导出为 .tcp
    void LayoutMapCombo();
    void DrawMapCombo();
    void Notify(const std::string& msg);
    void DrawStatus();

private:
    SDL_Renderer* r_ = nullptr;
    RoleInfo* role_ = nullptr;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> gearBtn_;
    std::unique_ptr<MultiSelectButton> healBtn_;
    std::unique_ptr<MultiSelectButton> level180Btn_;
    std::unique_ptr<MultiSelectButton> xianyuBtn_;
    std::unique_ptr<MultiSelectButton> resetBtn_;
    std::unique_ptr<MultiSelectButton> addBtn_;

    // 原人物属性窗底部 4 个按钮
    std::unique_ptr<MultiSelectButton> savePointsBtn_;
    std::unique_ptr<MultiSelectButton> expBtn_;
    std::unique_ptr<MultiSelectButton> addLevelBtn_;
    std::unique_ptr<MultiSelectButton> reincBtn_;
    std::unique_ptr<MultiSelectButton> qs3Btn_;
    std::unique_ptr<MultiSelectButton> summonReincBtn_;
    std::unique_ptr<MultiSelectButton> divineBtn_;
    std::unique_ptr<MultiSelectButton> mapGotoBtn_;    // 跳到下拉框选中地图

    // ── 调试显示复选框（面板最底部一行）──
    std::unique_ptr<MultiSelectButton> obstacleCheck_;    // 障碍（红色障碍格）
    std::unique_ptr<MultiSelectButton> maskBorderCheck_;  // 遮罩（原 g_showMaskDebug 接口）
    std::unique_ptr<MultiSelectButton> mapFxCheck_;       // 地图特效调试（装饰白框+编号）
    std::unique_ptr<MultiSelectButton> animBorderCheck_;  // 动画边框（NPC/怪/角色/假人）
    std::unique_ptr<MultiSelectButton> jumpBorderCheck_;  // 传送点边框（Jump 踩点传送点动画）
    std::unique_ptr<MultiSelectButton> stealthNpcCheck_;  // 神秘仙人（强制显示隐身 NPC）
    bool inited_ = false;

    // ── 地图跳转：输入框 + 两个下拉框（新 / 旧），共用一个「跳转」──────────
    MapCombo combos_[2];     // 0 = 新（scene_ani_all），1 = 旧（misc/aninfo）
    int comboFocus_ = 0;     // 最近操作的下拉框：输入框空时「跳转」用它兜底
    std::unique_ptr<TextBox> mapIdBox_;      // 共用的地图号输入框（选任一下拉都会回填）
    void SyncComboScroll(MapCombo& c);       // 让选中项落在可见的 10 行内
    bool PickComboItem(MapCombo& c, int id); // 按地图号定位选中项；找不到就保持不选（返回 false）
    void SaveComboSel(int i);                // 把某个下拉的选中项记进 gdxy2.ini
    void DrawOneCombo(MapCombo& c);

    std::unique_ptr<TextBox> itemBox_;
    std::unique_ptr<TextBox> qtyBox_;
    std::unique_ptr<TextBox> wdfBox_;          // WDF 完整路径
    std::unique_ptr<MultiSelectButton> exportBtn_;  // 导出 TCP

    std::vector<std::string> statusLines_;
    std::string message_;

    std::function<bool()> OnSavePoints;
    std::function<bool()> OnAddExp;
    std::function<bool()> OnAddLevel;
    std::function<bool()> OnReincarn;

    int addLevelHoldTick_ = 0;   // F12「+等级」按住连点节流

    int screenW_ = 0, screenH_ = 0;
};
