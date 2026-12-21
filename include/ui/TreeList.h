#pragma once
// ============================================================================
//  TreeList.h -- 多级（树形）菜单，独立可复用模块
//
//  移植自 lua 引擎的 GUI列表 / GUI树形列表（D:\GGELUA2\ggelua\GUI\列表.lua），
//  任务窗口用的就是这套「分类 + 子项」的两级结构（界面_任务.lua:40-96）。
//  以后别的窗口（好友分组、帮派成员、宠物技能……）要复用时直接 Has 一个即可。
//
//  lua 口径（任务窗口里写死的参数，全部保留成可改的 setter）：
//   · 缩进宽度 20、行高度 20（界面_任务.lua:44-46），默认值与 lua 树形列表一致（15）
//   · 分类行前面 19x19 收展按钮：常态 +按钮.tcp、选中 -按钮.tcp（界面_任务.lua:61-66）
//   · 分类行右侧 x=75 处的 "[N]" 数量文本（界面_任务.lua:72-79）
//   · 选中行：整行铺蓝 (0,0,240,128)（GUI\列表.lua:31 选中精灵）
//   · 点已选中的分类行 = 收/展（GUI\列表.lua:617-626）
//   · 滚轮滚动 + 竖滚动条（竖滚动条/竖滚动块/上键按钮/下键按钮，创建我的滑块 @ 自定义.lua:907）
//
//  用法：
//    TreeList t;  t.Init(renderer);  t.SetBounds(x,y,w,h);
//    int cat = t.AddCategory("称谓剧情");
//    t.AddItem(cat, "(一称)教训飞贼", 123, false);   // 业务 id + 是否可取消
//    t.SetExpanded(cat, true);
//    t.OnSelectItem = [](int rowId, int nid, bool canCancel) { ... };
//    t.Render(renderer);   t.HandleEvent(e);
// ============================================================================

#include <SDL2/SDL.h>
#include <string>
#include <vector>
#include <functional>

class Was;

class TreeList
{
public:

    // 一行：分类行（category）或任务/子项（nid != 0）
    struct Row
    {
        int         id = 0;             // 行唯一 id（选中/回调都用它）
        int         nid = 0;            // 业务 id（任务 nid）；0 = 分类行
        int         parent = 0;         // 分类行的行 id；子项指向所属分类
        int         level = 1;          // 1 = 分类，2 = 子项
        std::string text;
        bool        category = false;
        bool        expanded = false;
        bool        canCancel = true;
        int         count = 0;          // 分类行项目数量（"[N]"）
    };

public:

    bool Init(SDL_Renderer* r);                         // 懒加载按钮/滚动条素材

    void SetBounds(int x, int y, int w, int h);
    int  X() const { return x_; }
    int  Y() const { return y_; }
    int  W() const { return w_; }
    int  H() const { return h_; }

    void SetIndentWidth(int v) { indent_ = v; Dirty(); }
    void SetRowHeight(int v)   { rowH_ = v;   Dirty(); }
    void SetTextColor(Uint8 r, Uint8 g, Uint8 b) { cr_ = r; cg_ = g; cb_ = b; }
    void SetFontSize(int v) { fontSize_ = v; Dirty(); }

    void Clear();                                        // 清空所有行
    int  AddCategory(const std::string& name);           // 返回行 id
    int  AddItem(int catRowId, const std::string& name, int nid, bool canCancel = true);
    void SetExpanded(int catRowId, bool on);
    bool IsExpanded(int catRowId) const;
    void UpdateCategoryCount(int catRowId);              // 数量变了就刷 "[N]"

    // 收展状态变化回调（lua 收展:选中事件(b) → 展开[类型]=b），窗口层可持久化
    std::function<void(int catRowId, bool expanded)> OnExpandChanged;

    // ---- 选中 ----
    int  SelectedRow() const { return selRow_; }
    void SetSelectedRow(int rowId);
    void SelectNid(int nid);                             // 按业务 id 选中（lua _当前选中 还原用）
    bool SelectName(const std::string& name);            // 按名称选中（lua 遍历项目 比 名称）

    // 返回当前选中行的业务 id（分类行 = 0）
    int  SelectedNid() const;
    bool SelectedCanCancel() const;
    std::string SelectedText() const;                    // 选中行文字（lua item.名称）

    // 行点选回调：rowId / nid（分类行 0）/ 是否可取消
    std::function<void(int rowId, int nid, bool canCancel)> OnSelectItem;

    // 指针层：是否压在可点区域上（收展按钮 / 滚动条按钮）
    bool HoverFinger(int mx, int my) const;

    bool HandleEvent(const SDL_Event& e);
    void Render(SDL_Renderer* r);

    // 内容总高（用于判断要不要画滚动条）
    int  ContentHeight() const;
    int  RowCount() const { return (int)rows_.size(); }
    const Row& GetRow(int index) const { return rows_[index]; }

private:

    void Dirty() { layoutDirty_ = true; }
    void EnsureLayout();
    int  RowAt(int mx, int my) const;                     // 命中行下标（-1 未命中）
    void ClampScroll();
    void ScrollBy(int dy);

    int ExpandBtnSize() const { return 19; }
    bool InExpandButton(int rowIndex, int mx, int my) const;

    SDL_Renderer* r_ = nullptr;
    bool loaded_ = false;
    bool loadTried_ = false;
    Was* plus_ = nullptr;          // +按钮.tcp
    Was* minus_ = nullptr;         // -按钮.tcp
    Was* track_ = nullptr;         // 竖滚动条.tcp
    Was* thumb_ = nullptr;         // 竖滚动块.tcp
    Was* upBtn_ = nullptr;         // 上键按钮.tcp
    Was* downBtn_ = nullptr;       // 下键按钮.tcp

    int  x_ = 0, y_ = 0, w_ = 0, h_ = 0;
    int  indent_ = 15;
    int  rowH_ = 20;
    int  fontSize_ = 14;
    Uint8 cr_ = 255, cg_ = 255, cb_ = 255;

    bool layoutDirty_ = true;
    std::vector<Row> rows_;
    std::vector<int> order_;       // 当前可见行下标（按显示顺序）
    int  contentH_ = 0;
    int  scroll_ = 0;
    int  selRow_ = 0;              // 选中行 id（0 = 无）
    int  hoverRow_ = 0;            // 悬停行 id（0 = 无，lua 焦点精灵黄条）
    int  nextId_ = 1;

    bool draggingThumb_ = false;
    int  dragOffset_ = 0;
};
