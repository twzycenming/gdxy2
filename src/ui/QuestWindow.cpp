#include "ui/QuestWindow.h"
#include "InputScale.h"

#include "ui/WasButton.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "utils.hpp"
#include "core/SQLiteDB.h"
#include "core/QuestCatalog.h"
#include "core/NewbieQuest.hpp"   // 新手剧情：按当前进度取动态 别名 / 详情
#include "core/StoryQuest.hpp"    // 称谓剧情：按当前进度取 lua _详情[进度+1]
#include "core/QuestStore.hpp"    // 任务详情模板填充（打海盗 位置/怪名/剩余分钟）
#include "core/GangQuest.hpp"     // 帮派任务：分类/位置/剩余分钟的详情
#include "core/Datu.hpp"          // 打图任务：详情要位置+怪名+倒计时
#include "core/IslandFind.hpp"    // 海岛寻人：详情要位置+找人目标+倒计时
#include "core/QuestChain.hpp"    // 任务链：详情两段链接（战斗目标 / 复命 NPC）
#include "core/Digong.hpp"        // 地宫挑战：详情要幻境坐标
#include "core/NpcAutoLink.hpp"   // 剧情任务详情里的 NPC 名字 → #m 寻路链接
#include "res/Was.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace
{

// lua 每条任务脚本自己实现「任务取详情」。目录（QuestCatalog）里的模板是静态抽取的，
// 少数带链接的模板会残留占位符（地宫那条在生成时就截断成 '#m({幻境,'），
// 所以先问模块要运行期文案（打图/任务链/地宫 各有自己的数据），拿不到再退回目录模板填充。
std::string QuestDetailOf(const std::string& name, long long roleId)
{
    std::string t;
    if (name == Datu::kQuestName)             t = Datu::DetailText(roleId);
    else if (name == IslandFind::kQuestName)  t = IslandFind::DetailText(roleId);
    else if (name == QuestChain::kQuestName)  t = QuestChain::DetailText(roleId);
    else if (name == Digong::kQuestName)      t = Digong::DetailText(roleId);
    else if (name == GangQuest::kQuest)       t = GangQuest::DetailText(roleId);
    // 称谓/坐骑剧情：lua 任务:任务取详情 → _详情[进度 + 1]（目录里只有初始进度那一段）
    //   这两个系列全部有 lua 详情表，所以直接以它为唯一来源、不再回退目录模板：
    //   lua 的脚本写 return _详情[进度+1] 没有 or '' 兜底，进度越界就是 nil（窗口空白），
    //   这里必须照样返回空串，不能拿目录首段顶上。
    //   注意：一个中文字 3 字节，「称谓」「坐骑」都是 6 字节，compare 的 count 必须写 6
    //   「领取称谓」不以「称谓」开头，但它是 lua 领取称谓.lua 的 任务取详情（按种族给领称人），
    //   必须一起走剧情详情，否则会回落到 QuestCatalog 里那条写死人族的模板。
    if (name.compare(0, 6, "称谓") == 0 || name.compare(0, 6, "坐骑") == 0 ||
        name == "领取称谓")
    {
        return StoryQuest::DetailText(roleId, name);
    }
    if (!t.empty()) return t;
    return QuestStore::DetailText(roleId, name);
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
    if (!ReadLooseRes(rel, bytes)) { Log("[QUEST] 素材缺失 %s\n", rel); return nullptr; }
    Was* w = new Was();
    if (!w->LoadFromMemory(r, bytes.data(), bytes.size())) { delete w; return nullptr; }
    return w;
}

// lua 取拉伸图像_宽高 / 取拉伸图像_宽度（目标矩形拉伸，不保持比例）
void DrawStretch(SDL_Renderer* r, Was* w, int x, int y, int dw, int dh)
{
    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex || f->width <= 0 || f->height <= 0) return;
    SDL_Rect dst = { x, y, dw, dh };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

// lua 取sf(...):置区域(0,0,w,h):显示(x,y) —— 按源区域裁剪，1:1 画
void DrawAt(SDL_Renderer* r, Was* w, int x, int y){
    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex) return;
    SDL_Rect dst = { x, y, f->width, f->height };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

void DrawRegion(SDL_Renderer* r, Was* w, int x, int y, int sw, int sh)
{    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex) return;
    sw = std::min(sw, f->width);
    sh = std::min(sh, f->height);
    SDL_Rect src = { 0, 0, sw, sh };
    SDL_Rect dst = { x, y, sw, sh };
    SDL_RenderCopy(r, f->tex, &src, &dst);
}

int WasH(Was* w, int fallback)
{
    if (!w) return fallback;
    const WasFrame* f = w->GetFrame(0);
    return (f && f->height > 0) ? f->height : fallback;
}

// lua HYF 标题色
SDL_Color kTitleColor = { 187, 165, 75, 255 };

} // namespace

QuestWindow::~QuestWindow()
{
    delete closeBtn_;
    delete giveupBtn_;
    delete base_;
    delete flower_;
    delete tabBar_;
    delete listBox_;
    delete listTitle_;
    delete tab_;
    delete dTrack_;
    delete dThumb_;
    delete dUp_;
    delete dDown_;
}

bool QuestWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    if (loaded_) return true;
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    base_      = LoadWas(r, "gires4/经典红木/窗口底图/普通界面底.tcp");
    flower_    = LoadWas(r, "gires4/经典红木/窗口底图/普通界面花.tcp");
    tabBar_    = LoadWas(r, "gires4/经典红木/元件按钮/标签栏底图.tcp");
    listBox_   = LoadWas(r, "gires4/经典红木/元件按钮/列表框底图.tcp");
    listTitle_ = LoadWas(r, "gires4/经典红木/元件按钮/列表框标题.tcp");
    tab_       = LoadWas(r, "gires4/经典红木/元件按钮/标签.tcp");
    dTrack_    = LoadWas(r, "gires4/经典红木/元件按钮/竖滚动条.tcp");
    dThumb_    = LoadWas(r, "gires4/经典红木/元件按钮/竖滚动块.tcp");
    dUp_       = LoadWas(r, "gires4/经典红木/元件按钮/上键按钮.tcp");
    dDown_     = LoadWas(r, "gires4/经典红木/元件按钮/下键按钮.tcp");

    tree_.Init(r);
    tree_.SetIndentWidth(20);          // 界面_任务.lua:44
    tree_.SetRowHeight(20);            // 界面_任务.lua:45
    tree_.SetTextColor(255, 255, 255); // 界面_任务.lua:47

    closeBtn_ = new WasButton();
    closeBtn_->Init(r, ResDataPathGbk("gires4/经典红木/窗口底图/关闭按钮.tcp").c_str());
    closeBtn_->OnClick = [this]() { Close(); };

    giveupBtn_ = new WasButton();
    giveupBtn_->Init(r, ResDataPathGbk("gires4/经典红木/元件按钮/按钮.tcp").c_str());
    giveupBtn_->OnClick = [this]() {
        if (!selectedNid_) return;
        // lua 界面_任务.lua:127：
        //   if 窗口层:确认窗口('确定要取消任务吗？') then 角色_取消任务(nid) ... end
        // 确认框由 main 注入（ConfirmDialog），这里只把"确定之后要干什么"交出去
        if (confirm_)
        {
            const int nid = selectedNid_;
            confirm_("确定要取消任务吗？", [this, nid]() {
                selectedNid_ = nid;          // 弹框期间可能改选，回填后执行
                AbandonSelected();
            });
        }
        else
        {
            AbandonSelected();
        }
    };

    detail_.SetRenderer(r);
    detail_.SetFont(14, false);
    detail_.SetWidth(255);
    detail_.SetLineSpacing(2);
    detail_.SetDefaultColor(0xFFFFFF);

    tree_.OnSelectItem = [this](int rowId, int nid, bool canCancel) {
        (void)rowId; (void)nid; (void)canCancel;
        ApplySelection();
    };

    // lua 收展:选中事件(b) → 当前任务列表.展开[类型] = b（重开窗口照旧）
    tree_.OnExpandChanged = [this](int catId, bool expanded) {
        auto it = catType_.find(catId);
        if (it != catType_.end()) expandState_[it->second] = expanded;
    };

    loaded_ = true;
    Log("[QUEST] 初始化 窗口=%dx%d 底图=%d 花边=%d 列表框=%d 标签=%d 关闭=%d 按钮=%d\n",
        kW, kH, base_ ? 1 : 0, flower_ ? 1 : 0, listBox_ ? 1 : 0, tab_ ? 1 : 0,
        closeBtn_ ? 1 : 0, giveupBtn_ ? 1 : 0);
    return loaded_;
}

void QuestWindow::SetTasks(std::vector<QuestTask> tasks)
{
    tasks_ = std::move(tasks);
    std::sort(tasks_.begin(), tasks_.end(), [](const QuestTask& a, const QuestTask& b) {
        return a.gotTime < b.gotTime;      // 时间排序（界面\资源.lua:42-50）
    });
    Rebuild();
}

std::vector<QuestTask> QuestWindow::DemoTasks()
{
    // 只用于 UI 自检（GDXY2_QUESTDEMO=1），内容照 lua 任务脚本文本口径（#Y/#W/#G/#R）
    // QuestTask 的 name 是显示名（lua 别名 or 名称），rawName 是存档名称（查目录用）
    auto mk = [](int nid, const char* type, const char* name, long long t,
                 bool canCancel, std::string detail) {
        QuestTask q;
        q.nid = nid;
        q.type = type;
        q.name = name;
        q.rawName = name;
        q.gotTime = t;
        q.canCancel = canCancel;
        q.detail = std::move(detail);
        return q;
    };
    std::vector<QuestTask> out;
    out.push_back(mk(1001, "称谓剧情", "(一称)教训飞贼", 1700000001LL, false,
                    "#W前往#Y长安(201,199)#W找#G杜老板#W聊一聊！#r"
                    "去#Y大唐境内(304,85)#W的山路上看看，教训那群抢药的#G飞贼#W。（ALT+A攻击飞贼）"));
    out.push_back(mk(1002, "称谓剧情", "(二称)食婴鬼", 1700000003LL, false,
                    "#W前往#Y长安城#W寻找#G程夫人#W，打听食婴鬼的传闻。#r"
                    "程夫人说，城西的#G破庙#W里常有婴儿哭声。#r"
                    "去#Y破庙#W看看，别忘了带上#R火把#W。#r"
                    "破庙里有一个#Y黑衣人#W，打倒他！#r"
                    "打完回#Y长安城#W找#G程夫人#W复命。#r"
                    "（ALT+A 攻击黑衣人，ALT+W 使用法术）#r"
                    "#R注意#W：血量低于 30% 时记得吃药。#r"
                    "#G奖励#W：称谓「食婴鬼」+ 200 点经验 + 10 两银子。#r"
                    "后续任务：找#G牛魔王#W打听食婴鬼的来历。#r"
                    "任务步骤：#r"
                    "1. 与#G程夫人#W对话领取任务；#r"
                    "2. 前往#Y城西破庙#W；#r"
                    "3. 击败#Y黑衣人#W（建议 20 级以上）；#r"
                    "4. 回到#G程夫人#W处交付；#r"
                    "5. 领取称谓奖励。#r"
                    "任务提示：#r"
                    "· 破庙门口有#G守卫#W，先清掉再进去；#r"
                    "· 黑衣人每 3 回合召唤一次#R小怪#W；#r"
                    "· 气血不足时用#Y金创药#W；#r"
                    "· 法力不足时用#Y还神丹#W；#r"
                    "· 战斗中按#GALT+D#W防御可减少伤害；#r"
                    "· 逃跑会失败并浪费一回合；#r"
                    "· 若队伍中有#G化生寺#W弟子可解封；#r"
                    "· 任务可放弃，但放弃后需重新领取。"));
    out.push_back(mk(1003, "日常", "师门任务", 1700000002LL, true,
                    "#W当前进度：#Y0/20#W 次#r"
                    "#G任务说明：#W回到#Y师门#W向掌门领取任务。"));
    out.push_back(mk(1004, "日常", "抓鬼任务", 1700000004LL, true,
                    "#R提示#W：需要 3 人以上组队，前往#Y长安城#W寻找#G钟馗#W。"));
    out.push_back(mk(1005, "活动", "情花任务", 1700000006LL, true,
                    "#W去#Y女儿村#W找#G情花仙子#W领取情花，送给有缘人。"));
    // 再加一批，撑出滚动条（验证 TreeList 的滚轮 + 竖滚动条）
    const char* names[] = { "运镖任务", "点化任务", "封妖任务", "灵兽任务", "帮派任务",
                           "降妖任务", "寻宝任务", "护送任务" };
    for (int i = 0; i < 8; ++i)
        out.push_back(mk(1010 + i, "剧情", names[i], 1700000010LL + i, true,
                        "#W【剧情】#G" + std::string(names[i]) + "#W：前往#Y长安城#W找#G任务发布人#W了解详情。"));
    return out;
}

int QuestWindow::FindTask(int nid) const
{
    for (int i = 0; i < (int)tasks_.size(); ++i)
        if (tasks_[i].nid == nid) return i;
    return -1;
}

void QuestWindow::Rebuild()
{
    tree_.Clear();
    catType_.clear();
    std::vector<std::pair<std::string, int>> cats;   // 类型 → 分类行 id（首次出现的顺序）
    for (const QuestTask& t : tasks_)
    {
        const std::string type = t.type.empty() ? "其它任务" : t.type;
        int catId = 0;
        for (auto& c : cats) if (c.first == type) { catId = c.second; break; }
        if (!catId)
        {
            catId = tree_.AddCategory(type);
            catType_[catId] = type;
            // lua `分类:置展开(当前任务列表.展开[类型])`：首次 nil → 收起；之后照上次状态
            tree_.SetExpanded(catId, expandState_[type]);
            cats.push_back({ type, catId });
        }
        tree_.AddItem(catId, t.name, t.nid, t.canCancel);
        tree_.UpdateCategoryCount(catId);
    }
    if (giveupBtn_) giveupBtn_->SetEnabled(false);
    Log("[QUEST] 列表重建 任务=%d 分类=%d 行=%d\n",
        (int)tasks_.size(), (int)cats.size(), tree_.RowCount());
}

void QuestWindow::ApplySelection()
{
    selectedNid_ = tree_.SelectedNid();
    selectedName_ = (selectedNid_ != 0) ? tree_.SelectedText() : std::string();

    const int idx = FindTask(selectedNid_);
    Log("[QUEST] 选中 nid=%d 名称=%s idx=%d 详情长度=%d\n",
        selectedNid_, selectedName_.c_str(), idx,
        idx >= 0 ? (int)tasks_[idx].detail.size() : -1);
    if (idx >= 0)
    {
        // lua: 置禁止(item.nid == nil) → 再 置禁止(item.是否可取消 == false)
        if (giveupBtn_) giveupBtn_->SetEnabled(tasks_[idx].canCancel);
        SyncDetail();
    }
    else
    {
        if (giveupBtn_) giveupBtn_->SetEnabled(false);
        detail_.Clear();
        detailScroll_ = 0;
    }
}

// lua 角色_取消任务(nid)：从列表删掉这条 + 清空详情（界面_任务.lua:127-140）
void QuestWindow::AbandonSelected()
{
    if (!selectedNid_) return;
    const int nid = selectedNid_;
    const int idx = FindTask(nid);
    if (idx < 0) return;

    // ★ 先落库再改内存：只删 tasks_ 不写 game.db 的话，Alt+Q 重开会重新读回来
    //   （lua 角色_取消任务 → 服务端 任务:删除，存档里那条就没了）
    if (abandon_ && !abandon_(nid, tasks_[idx].rawName))
    {
        Log("[QUEST] 放弃任务失败（未落库），保留 nid=%d 名称=%s\n", nid, tasks_[idx].rawName.c_str());
        return;
    }

    std::vector<QuestTask> keep;
    keep.reserve(tasks_.size());
    for (const QuestTask& t : tasks_) if (t.nid != nid) keep.push_back(t);
    tasks_.swap(keep);

    selectedNid_ = 0;
    selectedName_.clear();
    detail_.Clear();
    detailScroll_ = 0;
    if (giveupBtn_) giveupBtn_->SetEnabled(false);
    Rebuild();
    Log("[QUEST] 放弃任务 nid=%d 剩余=%d\n", nid, (int)tasks_.size());
}

void QuestWindow::LoadFromDb(int roleId)
{
    std::vector<QuestTask> out;
    SQLiteDB db;
    if (!db.Open(ResDbPath(), true))
    {
        Log("[QUEST] 打开 game.db 失败：%s\n", db.LastError().c_str());
        SetTasks(out);
        return;
    }
    SQLiteDB::Rows rows;
    SQLiteDB::Params params;
    params.push_back(static_cast<int64_t>(roleId));
    if (db.Query("SELECT nid, 名称, 获得时间, 数据 FROM 任务 WHERE rid = ?1", params, rows))
    {
        for (const auto& row : rows)
        {
            QuestTask t;
            auto it = row.find("名称");
            t.rawName = (it != row.end()) ? SQLiteDB::ToString(it->second) : "";
            it = row.find("获得时间");
            t.gotTime = (it != row.end()) ? SQLiteDB::ToInt64(it->second) : 0;
            it = row.find("nid");
            if (it != row.end()) {
                const std::string s = SQLiteDB::ToString(it->second);
                t.nid = atoi(s.c_str());
            }
            if (t.rawName.empty() || t.nid <= 0) continue;

            // 元数据不在 DB schema 里 —— 照 lua 从任务脚本取（QuestCatalog）
            const QuestDef* def = QuestCatalog::FindByName(t.rawName);
            if (def)
            {
                // lua 角色_打开任务窗口：过滤 是否BUFF / 是否隐藏
                if (!QuestCatalog::Visible(*def)) continue;
                t.type = (def->type && *def->type) ? def->type : "其它任务";
                t.name = (def->alias && *def->alias) ? def->alias : def->name;
                t.canCancel = def->canCancel;
                // 详情：目录里的是 lua「任务取详情」的 format 模板，
                // 带任务怪/坐标的任务（打图/任务链/地宫）直接问模块要运行期文案，
                // 其余交给 QuestStore 按任务自己的数据填（打海盗 位置/怪名/剩余分钟、情花 位置）
                t.detail = QuestDetailOf(t.rawName, roleId);
                // 脚本任务（新手剧情）的别名/详情是运行期按进度算的（lua 任务.别名 / 任务取详情），
                // 目录里只有初始进度那一段，这里用当前进度覆盖。
                // ★ 必须只对「新手剧情」这一条覆盖：否则列表里每条任务的名字和详情
                //   都会被套成同一段新手剧情文案（表现为"领了不同任务，富文本显示都一样"）。
                const bool isNewbieQuest = def->script && std::string(def->script) == "新手剧情.lua";
                if (isNewbieQuest)
                {
                    const std::string alias = NewbieQuest::AliasOf(roleId);
                    if (!alias.empty()) t.name = alias;
                    const std::string dyn = NewbieQuest::DetailText(roleId);
                    if (!dyn.empty()) t.detail = dyn;
                }
                // 剧情任务（新手剧情 / 称谓剧情 / 坐骑剧情…）的 lua _详情 是纯文本，
                // NPC 名字没有 #m 链接（新手剧情那几条是脚本里手写了链接的）。
                // 这里按地图 NPC 表把名字补成 lua 口径的可点寻路：
                //   #u#m({地图名,x,y})名字#m#u   —— 已有 #m 段的文本原样跳过，不会重复包。
                //   「领取称谓」由 StoryQuest::DetailText 自己只给 NPC 那半句补链接：
                //   称谓名（如「古灵精怪」）在 NPC 表里也是一只怪，整句 linkify 会被包成错误链接。
                if (def->type && std::string(def->type).find("剧情") != std::string::npos &&
                    t.rawName != "领取称谓")
                    t.detail = NpcAutoLink::LinkifyNpcNames(t.detail);
            }
            else
            {
                // 目录里没有（lua 的 task/默认.lua 口径）：无类型、可取消、无详情
                t.type = "其它任务";
                t.name = t.rawName;
                t.canCancel = true;
                t.detail = "无详情";
            }
            out.push_back(t);
        }
    }
    db.Close();
    Log("[QUEST] 从 game.db 读到任务 %d 条（rid=%d）\n", (int)out.size(), roleId);
    if (getenv("GDXY2_QUESTLOG"))
        for (const QuestTask& t : out)
            Log("[QUEST]   nid=%d 名称=%s 详情=%s\n", t.nid, t.name.c_str(), t.detail.c_str());
    SetTasks(out);
}

void QuestWindow::SyncDetail()
{
    const int idx = FindTask(selectedNid_);
    if (idx < 0) { detail_.Clear(); return; }
    detail_.SetText(tasks_[idx].detail.empty() ? "无详情" : tasks_[idx].detail);
    detailScroll_ = 0;
}

void QuestWindow::Open()
{
    if (!loaded_) return;
    windowX = (screenW_ - kW) / 2;          // lua: (引擎.宽度 - 宽度) // 2
    windowY = (screenH_ - kH) / 2;
    detailScroll_ = 0;
    detail_.Clear();
    Rebuild();
    // lua: 若 _当前选中 存在，按 名称 回选并触发选中事件（刷详情 + 放弃任务可用性）
    if (!selectedName_.empty() && tree_.SelectName(selectedName_))
        ApplySelection();
    else if (!tasks_.empty() && tree_.SelectName(tasks_[0].name))
        ApplySelection();      // 首次打开没有「上次选中」：默认选第一条，任务栏右侧才不会是空的
    UIWindow::Open();
    Log("[QUEST] 打开任务窗口 @ %d,%d\n", windowX, windowY);
}

void QuestWindow::Close()
{
    detailScroll_ = 0;
    UIWindow::Close();
}

void QuestWindow::Update()
{
    if (!isOpen) return;
    detail_.Update(0.016f);
}

bool QuestWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW &&
           my >= windowY && my < windowY + kH;
}

bool QuestWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；任务行/详情滚动条/关闭按钮会认领按下
    return IsInWindow(mx, my);
}

// 详情文本里的 #m(...) 命中（口径同 NpcDialog::HitLink：
// 详情内容左上角在 (windowX+247, windowY+92)，滚动时整体上移 detailScroll_）
bool QuestWindow::HitLink(int mx, int my, std::string* out) const
{
    const int dx = windowX + 247, dy = windowY + 92;
    if (mx < dx || mx >= dx + 255 || my < dy || my >= dy + 285) return false;
    std::string cb;
    if (!detail_.HitLink(mx - dx, my - (dy - detailScroll_), &cb) || cb.empty()) return false;
    if (out) *out = cb;
    return true;
}

bool QuestWindow::HoverFinger(int mx, int my) const
{
    if (!isOpen) return false;
    if (closeBtn_ && closeBtn_->IsEnabled() && closeBtn_->HitTest(mx, my)) return true;
    if (giveupBtn_ && giveupBtn_->IsEnabled() && giveupBtn_->HitTest(mx, my)) return true;
    if (HitLink(mx, my, nullptr)) return true;      // 详情里的超链接也是手型
    return tree_.HoverFinger(mx, my);
}

bool QuestWindow::HandleEvent(const SDL_Event& e)
{
    if (!isOpen) return false;

    // 拖动 / 激活 / 右键关闭（UIWindow 基类口径）
    if (UIWindow::HandleEvent(e)) return true;

    // 只处理鼠标事件；键盘等交给主循环
    int mx = -1, my = -1;
    switch (e.type)
    {
    case SDL_MOUSEMOTION:   mx = e.motion.x;  my = e.motion.y;  break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: mx = e.button.x;  my = e.button.y;  break;
    case SDL_MOUSEWHEEL:    inputs::Mouse(&mx, &my);       break;
    default:                return false;
    }
    // 悬停行高亮需要持续跟随鼠标（移出列表/窗口时由 TreeList 自己清掉焦点行）
    if (e.type == SDL_MOUSEMOTION) tree_.HandleEvent(e);
    if (!IsInWindow(mx, my)) return false;      // 点窗口外：照 lua，不拦截（地图/聊天栏照常）

    if (closeBtn_ && closeBtn_->HandleEvent(e)) return true;
    if (giveupBtn_ && giveupBtn_->HandleEvent(e)) return true;
    if (tree_.HandleEvent(e)) return true;

    // 详情区滚轮（lua 当前任务详情:创建我的滑块）
    if (e.type == SDL_MOUSEWHEEL)
    {
        const int dx = windowX + 247, dy = windowY + 92;
        if (mx >= dx && mx < dx + 255 && my >= dy && my < dy + 285)
        {
            const int maxScroll = std::max(0, detail_.TotalHeight() - 285);
            detailScroll_ = std::max(0, std::min(detailScroll_ - e.wheel.y * 20, maxScroll));
            return true;
        }
    }
    // 详情文本里的 #m(...) 超链接：左键弹起时命中就回调（和对话窗口同一套）
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        std::string cb;
        if (HitLink(mx, my, &cb))
        {
            Log("[QUEST] 点任务详情链接: %s\n", cb.c_str());
            if (link_) link_(cb);
            return true;
        }
    }
    // 空白处左键按下返回 false：保留基类刚设好的拖窗待命（被控件认领的事件前面已 return true）
    return false;
}

void QuestWindow::RenderBackdrop()
{
    const int x = windowX, y = windowY;

    // lua 取经典红木窗口：先画 普通界面花(w-6,h-3)@ (3,0)，再画 普通界面底（九宫平铺）压在上面
    DrawRegion(r_, flower_, x + 3, y, kW - 6, kH - 3);
    {
        const WasFrame* f = base_ ? base_->GetFrame(0) : nullptr;
        if (f && f->tex)
            UiDraw::NineSliceTiled(r_, f->tex, f->width, f->height, x, y, kW, kH,
                                   110, 110, 50, 50, 45);
        else
            DrawStretch(r_, base_, x, y, kW, kH);
    }

    // ③ 标题「任务栏」（lua name 参数，HYF 色 187,165,75，居中 @ y=7）
    {
        TextStyle st;
        st.size = 16;
        st.bold = true;
        st.shadow = false;
        st.color = kTitleColor;
        const int tw = TextRender::Get().Width("任务栏", st.size, st.bold);
        TextRender::Get().Draw("任务栏", x + kW / 2 - tw / 2, y + 6, st);
    }

    // ④ 标签栏底图（拉伸宽 520 @ 20,61）
    DrawStretch(r_, tabBar_, x + 20, y + 61, 520, WasH(tabBar_, 10));

    // ⑤ 两块列表框底图 + 标题条
    DrawStretch(r_, listBox_, x + 17, y + 72, 220, 313);
    DrawStretch(r_, listBox_, x + 241, y + 72, 291, 313);
    DrawStretch(r_, listTitle_, x + 17, y + 71, 220, WasH(listTitle_, 20));
    DrawStretch(r_, listTitle_, x + 241, y + 71, 291, WasH(listTitle_, 20));

    // ⑥ 标签按钮「当前任务」：选中态 100x41 @ (30,30)
    DrawStretch(r_, tab_, x + 30, y + 30, 100, 41);
    {
        TextStyle st;
        st.size = 14;
        st.bold = true;
        st.shadow = false;
        st.color = kTitleColor;
        const int tw = TextRender::Get().Width("当前任务", st.size, st.bold);
        TextRender::Get().Draw("当前任务", x + 30 + (100 - tw) / 2, y + 30 + (41 - st.size) / 2 - 1, st);
    }

    // ⑦ 关闭按钮（lua 创建关闭按钮：控件 x = -26 + 父宽 → 窗口右侧留 26px，y = 0）
    if (closeBtn_)
    {
        closeBtn_->SetPosition(x + kW - 26, y);
        closeBtn_->Render();
    }

    // ⑧ 「放弃任务」按钮（lua 当前任务区域 (413,322) → 窗口 (430,389)）
    if (giveupBtn_)
    {
        const SDL_Rect& br = giveupBtn_->GetRect();
        giveupBtn_->SetBounds(x + 430, y + 389, br.w ? br.w : 80, br.h ? br.h : 24);
        giveupBtn_->Render();

        TextStyle st;
        st.size = 14;
        st.bold = true;
        st.shadow = false;
        if (giveupBtn_->IsEnabled()) {
            st.color = kTitleColor;
            const int tw = TextRender::Get().Width("放弃任务", st.size, st.bold);
            TextRender::Get().Draw("放弃任务", x + 430 + (br.w - tw) / 2, y + 389 + (br.h - st.size) / 2 + 1, st);
        } else {
            st.color = SDL_Color{ 120, 120, 120, 255 };
            const int tw = TextRender::Get().Width("不可取消", st.size, st.bold);
            TextRender::Get().Draw("不可取消", x + 430 + (br.w - tw) / 2, y + 389 + (br.h - st.size) / 2 + 1, st);
        }
    }
}

void QuestWindow::RenderDetail()
{
    const int dx = windowX + 247, dy = windowY + 92;
    SDL_Rect clip = { dx, dy, 255, 285 };
    SDL_RenderSetClipRect(r_, &clip);
    detail_.Draw(r_, dx, dy - detailScroll_);
    SDL_RenderSetClipRect(r_, nullptr);

    // 详情滑块（lua 当前任务详情:创建我的滑块：容器 (x+宽度, y, 23, 高+4)）
    const int maxScroll = std::max(0, detail_.TotalHeight() - 285);
    if (maxScroll > 0)
    {
        const int sx = dx + 255;
        const int thumbH = std::max(20, 285 * 285 / std::max(1, detail_.TotalHeight()));
        // 背景（竖滚动条 拉伸高度 = 列表高）
        DrawStretch(r_, dTrack_, sx + 2, dy, 18, 285);
        DrawAt(r_, dUp_, sx + 2, dy);
        DrawAt(r_, dDown_, sx + 2, dy + 285 - 15);
        const int travel = std::max(1, (285 - 30) - thumbH);
        const int ty = dy + 15 + (int)((float)detailScroll_ / maxScroll * travel);
        DrawStretch(r_, dThumb_, sx + 4, ty, 14, thumbH);
    }
}

void QuestWindow::Render()
{
    if (!isOpen || !loaded_) return;

    RenderBackdrop();

    // 树形列表：lua 当前任务区域 (2,25,190,290) → 窗口 (19,92)
    tree_.SetBounds(windowX + 19, windowY + 92, 190, 290);
    tree_.Render(r_);

    RenderDetail();
}
