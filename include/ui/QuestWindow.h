#pragma once
// ============================================================================
//  QuestWindow -- 任务窗口（移植 lua lua-Client\界面\窗口\界面\界面_任务.lua）
//
//  lua 结构（全部照搬，坐标是窗口内坐标）：
//    窗口 555x440，经典红木窗口底图 + '任务栏' 标题（界面_任务.lua:11-28）
//    标签栏底图 拉伸宽 520 @ (20,61)
//    列表框底图 220x313 @ (17,72) 、291x313 @ (241,72)
//    列表框标题 220 @ (17,71) 、291 @ (241,71)
//    标签按钮「当前任务」100x41 @ (30,30)（界面_任务.lua:33）
//    当前任务区域 (17,67,520,400) 里：
//      · 树形列表 190x290 @ (2,25)          → 窗口内 (19,92)
//      · 任务详情文本 255x285 @ (230,25)    → 窗口内 (247,92)
//      · 「放弃任务」大按钮 @ (413,322)      → 窗口内 (430,389)
//    关闭按钮 (w-26,0)（界面_任务.lua:30 → 自定义.lua:1244）
//
//  数据：lua 走 __rpc:角色_打开任务窗口() 返回 {nid,类型,名称,获得时间,是否可取消}，
//  详情走 __rpc:角色_获取任务详情(nid)。本工程单机无服务端，所以对外暴露
//  SetTasks() 接口（服务端逻辑以后接上来直接灌），并提供 LoadFromDb() 读
//  data\game.db 的「任务」表兜底（nid/名称/获得时间/数据）。
// ============================================================================

#include <SDL2/SDL.h>
#include <string>
#include <vector>
#include <map>
#include <functional>

#include "ui/UIWindow.h"
#include "ui/TreeList.h"
#include "ui/RichText.h"

class Was;
class WasButton;

struct QuestTask
{
    int         nid = 0;            // 任务 nid（lua 的 v.nid）
    std::string type;               // 类型（分类名，lua v.类型，缺省"其它任务"）
    std::string name;               // 显示名（lua 角色_打开任务窗口 返回的 别名 or 名称）
    std::string rawName;            // 真实名称（存档里的 名称，查 QuestCatalog 用）
    long long   gotTime = 0;        // 获得时间（排序用）
    bool        canCancel = true;   // 是否可取消
    std::string detail;             // 富文本详情（lua 角色_获取任务详情 的返回值）
};

class QuestWindow : public UIWindow
{
public:

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    ~QuestWindow() override;

    // lua 角色_打开任务窗口() 的等价接口：整表灌进来（内部按 获得时间 升序排）
    void SetTasks(std::vector<QuestTask> tasks);
    const std::vector<QuestTask>& Tasks() const { return tasks_; }

    // 「放弃任务」前的确认框（lua 界面_任务.lua:127 窗口层:确认窗口）
    // 传进来的回调只负责弹框，用户点「确定」时再调 onOk —— 这样任务窗不依赖具体确认框实现
    using ConfirmHandler = std::function<void(const std::string& text, std::function<void()> onOk)>;
    void SetConfirmHandler(ConfirmHandler h) { confirm_ = std::move(h); }

    // 详情文本里的 #m(...) 超链接：回调串形如 "{东海渔村,45,158}"
    // （和 NPC 对话窗口的 OnLink 同一口径，由 main 注入同一套寻路）
    using LinkHandler = std::function<void(const std::string& cb)>;
    void SetLinkHandler(LinkHandler h) { link_ = std::move(h); }

    // 放弃任务落库（lua 角色_取消任务 → 服务端 任务:删除）
    //   返回 false = 没删成功（DB 写失败等），窗口就保留这条任务，避免"看着删了、重开又回来"
    using AbandonHandler = std::function<bool(int nid, const std::string& rawName)>;
    void SetAbandonHandler(AbandonHandler h) { abandon_ = std::move(h); }

    // 单机兜底：读 game.db「任务」表（nid / 名称 / 获得时间），元数据按名称查
    // QuestCatalog（lua 任务脚本的 类型/别名/是否可取消/详情），并过滤 BUFF/隐藏
    void LoadFromDb(int roleId);
    // 任务窗口自检用：造几条 lua 口径的示例数据（GDXY2_QUESTDEMO=1）
    static std::vector<QuestTask> DemoTasks();

    void RefreshList();                 // 时间排序 + 分类重建
    void Open();                        // lua 窗口层:打开任务：居中 + 刷新列表
    void Close();

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 指针层：窗口内按钮/收展按钮/滚动条 → 手指形状
    bool HoverFinger(int mx, int my) const;
    bool HitTest(int mx, int my) const { return IsInWindow(mx, my); }

    bool Ready() const { return loaded_; }
    int  ListCount() const { return tree_.RowCount(); }

protected:

    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;

private:

    void Rebuild();
    void ApplySelection();              // lua 选中事件：刷详情 + 置禁止(放弃任务)
    void AbandonSelected();             // lua 角色_取消任务(nid)：删行 + 清空详情 + 重建
    void RenderBackdrop();
    void RenderDetail();
    void SyncDetail();
    int  FindTask(int nid) const;
    // 详情文本里的 #m(...) 命中（坐标口径同 NPC 对话窗口 HitLink）
    bool HitLink(int mx, int my, std::string* out) const;

    static const int kW = 555;
    static const int kH = 440;

    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;
    bool loaded_ = false;

    Was* base_ = nullptr;        // 普通界面底.tcp（拉伸成 w,h）
    Was* flower_ = nullptr;      // 普通界面花.tcp（区域 w-6,h-3 @ +3,0）
    Was* tabBar_ = nullptr;      // 标签栏底图.tcp（拉伸宽 520 @ 20,61）
    Was* listBox_ = nullptr;     // 列表框底图.tcp（220x313 / 291x313）
    Was* listTitle_ = nullptr;   // 列表框标题.tcp（220 / 291）
    Was* tab_ = nullptr;         // 标签.tcp（100x41 选中态）
    // 详情区滑块（lua 当前任务详情:创建我的滑块，宽 23）
    Was* dTrack_ = nullptr;      // 竖滚动条.tcp
    Was* dThumb_ = nullptr;      // 竖滚动块.tcp
    Was* dUp_ = nullptr;         // 上键按钮.tcp
    Was* dDown_ = nullptr;       // 下键按钮.tcp

    WasButton* closeBtn_ = nullptr;   // 关闭按钮.tcp
    WasButton* giveupBtn_ = nullptr;  // 按钮.tcp + 文字「放弃任务 / 不可取消」

    TreeList tree_;
    RichText detail_;
    int detailScroll_ = 0;
    int titleH_ = 0;          // 关闭按钮/标题带高（拖动区）

    std::vector<QuestTask> tasks_;   // 已按 获得时间 升序
    int  selectedNid_ = 0;
    std::string selectedName_;                 // lua _当前选中（按名称还原选中）
    std::map<std::string, bool> expandState_;  // lua 当前任务列表.展开[类型]
    std::map<int, std::string>  catType_;      // 分类行 id → 类型名
    ConfirmHandler confirm_;                   // 放弃任务确认框（main 注入）
    LinkHandler    link_;                      // 详情里的 #m 超链接（main 注入，同对话窗口）
    AbandonHandler abandon_;                   // 放弃任务落库（main 注入）
};
