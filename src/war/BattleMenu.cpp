#include "BattleMenu.h"
#include "InputScale.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "WdfManager.hpp"
#include "Was.h"
#include "SkillData.h"
#include "BattleField.h"
#include "BattleItems.h"
#include "Inventory.h"
#include "Neidan.h"
#include "utils.hpp"
#include "Image.h"
#include "core/ItemLibrary.hpp"
#include "core/SkillCatalog.hpp"
#include "ui/UiDraw.h"
#include "ui/RichText.h"
#include "ui/MobileSafeArea.hpp"
#include "res/ResLoad.h"

// 解包资源目录（用户指定：与打包 WDF 同一份美术资源）

// 8 个按钮：名字 / 图标 / Lua 里的快捷键（0 = 无）
struct BtnDef
{
    const char* txt;
    const char* art;
    SDL_Keycode alt;     // Alt + 这个键 = 点它
};
static const BtnDef kBtns[8] = {
    { "法术", "gires2/0x4807374B.tca", SDLK_w },
    { "道具", "gires2/0xDAA034ED.tca", SDLK_e },
    { "防御", "gires2/0x9982472F.tca", SDLK_d },
    { "保护", "gires2/0x42630051.tca", SDLK_t },
    { "召唤", "gires2/0x8B348C9D.tca", 0 },
    { "召还", "gires2/0xCC01E14B.tca", 0 },
    { "捕捉", "gires2/0x7C8F095F.tca", SDLK_b },
    { "逃跑", "gires2/0x2745230D.tca", 0 },
};

static bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = fread(out.data(), 1, (size_t)n, f);
    fclose(f);
    return got == (size_t)n;
}

static std::string ToBackslash(std::string s)
{
    for (auto& c : s) if (c == '/') c = '\\';
    return s;
}

BattleMenu::BattleMenu() {}

BattleMenu::~BattleMenu()
{
    ClearItemIcons();
    ClearSpellIcons();
}

SDL_Texture* BattleMenu::ItemIcon(int id)
{
    if (id <= 0 || !renderer_) return nullptr;

    auto it = itemIcons_.find(id);
    if (it != itemIcons_.end())
        return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    if (itemIconMissing_.count(id))
        return nullptr;

    const std::string rel = ItemIconRelPath(id);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        itemIconMissing_[id] = true;
        Log("[MENU] 道具图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    itemIcons_[id] = img;      // 缓存里持有一份引用
    return img->AcquireTexture(renderer_);
}

void BattleMenu::ClearItemIcons()
{
    for (auto& kv : itemIcons_)
        if (kv.second) kv.second->Release();
    itemIcons_.clear();
    itemIconMissing_.clear();
}

Was* BattleMenu::GetSprite(const char* wasPath, std::vector<std::unique_ptr<Was>>& pool)
{
    if (!renderer_) return nullptr;

    std::vector<uint8_t> buf;
    bool ok = ResLoadLooseFirst(wasPath, buf, nullptr) && !buf.empty();
    if (!ok) return nullptr;

    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(renderer_, buf.data(), buf.size())) return nullptr;

    Was* raw = w.get();
    pool.push_back(std::move(w));
    return raw;
}

bool BattleMenu::LoadAll()
{
    if (loadTried_) return loaded_;
    loadTried_ = true;
    if (!renderer_) return false;

    panel_       = GetSprite("ui/rwfs.tcp", pool_);   // 人物菜单 60x180
    summonPanel_ = GetSprite("ui/zhfs.tcp", pool_);   // 召唤菜单 60x92
    for (int i = 0; i < 8; ++i)
        btn_[i] = GetSprite(kBtns[i].art, pool_);
    for (int i = 0; i < 10; ++i) {
        char p[40];
        snprintf(p, sizeof(p), "misc/war/%d.tcp", i);
        digit_[i] = GetSprite(p, pool_);
    }

    // 战斗鼠标指针：gires/cursor/a..v.tca（Lua 鼠标层:初始化 :11-16，全部循环播放）
    //   每张素材在 BattleCursor 里懒加载，这里只触发一次 Init
    cursor_.Init(renderer_);

    // 法术窗素材（战斗_法术界面.lua）：border.tcp 九宫拉伸底图 / 小叹号 / 关闭_1 / 透明框_2
    spellBorder_ = GetSprite("gires/main/border.tcp", pool_);
    spellBang_   = GetSprite("gires4/通用/小叹号.tcp", pool_);
    spellClose_  = GetSprite("ui2/关闭_1.tcp", pool_);
    spellTipBg_  = GetSprite("gires4/经典红木/元件按钮/透明框_2.tcp", pool_);
    if (!spellBorder_) Log("[MENU] 法术窗底图 gires/main/border.tcp 缺失，用边框兜底\n");
    if (!spellBang_)   Log("[MENU] 法术窗小叹号 gires4/通用/小叹号.tcp 缺失\n");
    if (!spellClose_)  Log("[MENU] 法术窗关闭按钮 ui2/关闭_1.tcp 缺失\n");
    if (!spellTipBg_)  Log("[MENU] 坐标提示底图 透明框_2.tcp 缺失\n");

    // 8 个指令按钮统一成 WasButton：hover=第 1 帧、按下=第 2 帧，与原来 SetFrame(1/2) 口径一致
    btns_.clear();    btns_.resize(8);
    for (int i = 0; i < 8; ++i) {
        btns_[i].InitFromSprite(renderer_, btn_[i]);
        int bi = i;
        btns_[i].OnClick = [this, bi]() {
            if (st_ == S_Menu || st_ == S_Skill) ClickButton(bi);
        };
    }

    loaded_ = (panel_ != nullptr);
    Layout();
    return loaded_;
}

bool BattleMenu::Ready()
{
    return LoadAll();
}

void BattleMenu::SetViewport(int w, int h)
{
    if (w > 0) vw_ = w;
    if (h > 0) vh_ = h;
    Layout();
}

bool BattleMenu::RowRect(int i, int* x, int* y, int* w, int* h) const
{
    if (i < 0 || i >= srowCount_) return false;
    const BRect& r = srow_[i];
    if (x) *x = r.x; if (y) *y = r.y; if (w) *w = r.w; if (h) *h = r.h;
    return true;
}

bool BattleMenu::ButtonRect(int i, int* x, int* y, int* w, int* h) const
{
    if (i < 0 || i >= nBtn_) return false;
    const BRect& r = brect_[i];
    if (x) *x = r.x; if (y) *y = r.y; if (w) *w = r.w; if (h) *h = r.h;
    return true;
}

// 指针层：指令按钮悬停（lua 自绘按钮 获得回调 → 手指形状）
bool BattleMenu::HoverButtonAt(int mx, int my) const
{
    if (!menuVis_) return false;           // 面板没画着就不认（回合演算时指针要走战场逻辑）
    int hit = -1;
    for (int i = 0; i < nBtn_ && i < (int)btns_.size(); ++i)
        if (btns_[i].IsEnabled() && btns_[i].HitTest(mx, my)) { hit = i; break; }
    if (getenv("GDXY2_CURSORTRACE")) {
        static int lastHit = -2, lastVis = -1;
        if (hit != lastHit || (int)menuVis_ != lastVis) {
            lastHit = hit; lastVis = (int)menuVis_;
            Log("[MENU] hovercheck vis=%d st=%d nBtn=%d hit=%d at(%d,%d) brect0=%d,%d,%d,%d\n",
                (int)menuVis_, (int)st_, nBtn_, hit, mx, my,
                brect_[0].x, brect_[0].y, brect_[0].w, brect_[0].h);
        }
    }
    return hit >= 0;
}

// 指针层：技能/道具/召唤列表的行悬停（可点选 → 手指形状）
bool BattleMenu::HoverRowAt(int mx, int my) const
{
    // 法术窗是 6 个分区列表（行高 28 行距 3），单独判
    if (st_ == S_Skill) return SpellRowAt(mx, my, nullptr, nullptr);

    if (!IsListOpen()) return false;
    for (int i = 0; i < srowCount_; ++i) {
        const BRect& r = srow_[i];
        if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h) return true;
    }
    return false;
}

void BattleMenu::Layout()
{
    int w = vw_, h = vh_;
    if (renderer_) SDL_GetRendererOutputSize(renderer_, &w, &h);

    Was* usePanel = (summonMode_ && summonPanel_) ? summonPanel_ : panel_;
    nBtn_ = summonMode_ ? 4 : 8;        // Lua：召唤菜单只有 4 个按钮
    if (usePanel) { pw_ = usePanel->GetWidth(); ph_ = usePanel->GetHeight(); }
    if (pw_ <= 0) pw_ = 60;
    if (ph_ <= 0) ph_ = (summonMode_ ? 92 : 180);

    // 移动端：右缘是刘海/圆角死区，整体左移 SafeRight()（与 GameUI/StatusBar 等
    //   其它 HUD 同一口径，含「边距调节」手工微调）；召唤菜单同走这里。
    //   PC 恒 0（SetSafeInsets/ini 微调只在移动端分支写入），坐标与 Lua 1:1 不变。
    px_ = w - pw_ - 40 - ui::SafeRight();   // Lua: 引擎.宽度 - 宽度 - 40
    py_ = (h - ph_) / 2;                // Lua: (引擎.高度 - 高度) // 2

    for (int i = 0; i < nBtn_; ++i) {
        int bw = 55, bh = 21;
        if (btn_[i]) { bw = btn_[i]->GetWidth(); bh = btn_[i]->GetHeight(); }
        brect_[i].x = px_ + 3;                  // Lua: 创建按钮(name, 3, 3 + (k-1)*22)
        brect_[i].y = py_ + 3 + i * 22;
        brect_[i].w = bw;
        brect_[i].h = bh;
        if (i < (int)btns_.size()) {
            btns_[i].SetBounds(brect_[i].x, brect_[i].y, brect_[i].w, brect_[i].h);
            btns_[i].SetEnabled(i < nBtn_);      // 召唤菜单只有 4 键，其余关掉
        }
    }

    slw_ = 320;
    const int rows = RowsPerPage();
    slh_ = 30 + rows * RowH() + 30;
    slx_ = (w - slw_) / 2;
    sly_ = (h - slh_) / 2;
    LayoutSkillRows();
}

// P5：技能面板的行/翻页按钮位置（道具列表复用同一套几何）
int BattleMenu::ListCount() const
{
    if (st_ == S_Item)   return (int)items_.size();
    if (st_ == S_Summon) return (int)summonNames_.size();
    return (int)skills_.size();
}

void BattleMenu::LayoutSkillRows()
{
    const int rows = RowsPerPage();
    int n = ListCount();
    int perPage = rows;
    int pages = (n + perPage - 1) / perPage;
    if (pages < 1) pages = 1;
    if (page_ >= pages) page_ = pages - 1;
    if (page_ < 0) page_ = 0;

    int start = page_ * perPage;
    srowCount_ = 0;
    for (int i = 0; i < rows; ++i) {
        int idx = start + i;
        if (idx >= n) break;
        srow_[i].x = slx_ + 8;
        srow_[i].y = sly_ + 30 + i * RowH();
        srow_[i].w = slw_ - 16;
        srow_[i].h = RowH() - 2;
        ++srowCount_;
    }
    // 翻页按钮：面板底部左右两个
    sprev_.x = slx_ + 8;               sprev_.y = sly_ + slh_ - 26;
    sprev_.w = 60;                     sprev_.h = 20;
    snext_.x = slx_ + slw_ - 68;       snext_.y = sly_ + slh_ - 26;
    snext_.w = 60;                     snext_.h = 20;
}

void BattleMenu::SetSkills(const std::vector<int>& ids, double prof,
                           const std::vector<double>& skillProfs)
{
    skills_ = ids;
    skillProfs_ = skillProfs;
    prof_   = prof;
    page_   = 0;
    spellNeedBuild_ = true;          // 技能/熟练度变了：法术窗内容下一帧重建
    LayoutSkillRows();
    Log("[MENU] skills=%d prof=%.0f（各技能独立熟练度=%d）\n",
        (int)ids.size(), prof, (int)skillProfs_.size());
}

static double BattleMenuSkillProf(const std::vector<int>& ids,
                                  const std::vector<double>& profs,
                                  double fallback, int skillId)
{
    const size_t n = std::min(ids.size(), profs.size());
    for (size_t i = 0; i < n; ++i)
        if (ids[i] == skillId) return profs[i];
    return fallback;
}

void BattleMenu::Reset()
{
    cursor_.Reset();
    st_       = S_None;
    armKind_  = KNone;
    armSkill_ = 0;
    page_     = 0;
    toastTtl_ = 0.0f;
    cmdReady_ = false;
    cmdKind_  = KNone;
    cmdTarget_= 0;
    cmdSkill_ = 0;
    spellNeedBuild_ = true;          // 下次开法术窗按新的当前MP/HP/技能重建
}

void BattleMenu::Update(float dt, bool menuOpen, float left)
{
    (void)left;
    luanTimer_ += dt;
    if (toastTtl_ > 0.0f) toastTtl_ -= dt;

    menuVis_ = menuOpen;                   // 指针层：面板是否画着（决定按钮能不能悬停变手指）
    if (!menuOpen && st_ != S_None) {      // 回合演算开始 -> 收菜单
        Log("[MENU] close\n");
        st_      = S_None;
        armKind_ = KNone;
        cursor_.Reset();
    }
    if (menuOpen && st_ == S_None) { st_ = S_Menu; Log("[MENU] open\n"); }   // 菜单阶段自动弹出（Lua 开菜单）

    UpdateCursor();
    cursor_.Update();
}

// 战斗中"当前该用哪种鼠标形状" —— 对照 Lua
//   鼠标层:攻击形状/保护形状/道具形状/捕捉形状/法术形状
//   战斗\对象.lua:78-120 —— 悬停在对象上：可点=可形状，否则=禁止形状；不在对象上=正常箭头
// 自检钩子：GDXY2_SPELLHOVER="x,y" 强行把菜单的悬停坐标钉在该点（无桌面鼠标时截图核对浮窗用）
static bool DebugHoverPoint(int* x, int* y)
{
    static int dx = -1, dy = -1;
    static bool parsed = false;
    if (!parsed)
    {
        parsed = true;
        if (const char* h = getenv("GDXY2_SPELLHOVER"))
        {
            if (sscanf(h, "%d,%d", &dx, &dy) != 2) { dx = -1; dy = -1; }
        }
    }
    if (dx < 0 || dy < 0) return false;
    *x = dx; *y = dy;
    return true;
}

void BattleMenu::UpdateCursor()
{
    BattleCursor::Mode m = BattleCursor::M_Normal;
    if (st_ == S_Target) {
        switch (armKind_) {
        case KProtect: m = BattleCursor::M_Protect; break;
        case KCatch:   m = BattleCursor::M_Catch;   break;
        case KItem:    m = BattleCursor::M_Item;    break;
        case KSkill:   m = BattleCursor::M_Skill;   break;
        case KPhys:    m = BattleCursor::M_Attack;  break;
        default:       m = BattleCursor::M_Normal;  break;   // 逃跑/防御 不用点目标
        }
    } else if (st_ == S_Menu) {
        m = BattleCursor::M_Attack;   // 菜单开着直接点人 = 物理攻击（Lua 对象.lua:80-84）
    }
    cursor_.SetMode(m);

    // 命中判定用实时鼠标坐标（系统光标被藏起来时事件坐标可能停在按钮上）
    int mx = mx_, my = my_;
    if (!DebugHoverPoint(&mx, &my)) inputs::Mouse(&mx, &my);
    mx_ = mx; my_ = my;

    bool hover = false, allow = false;
    for (const Slot& s : slots_) {
        if (mx < s.x || mx >= s.x + s.w || my < s.y || my >= s.y + s.h) continue;
        hover = true;
        allow = SlotAllowed(s);
        break;
    }
    cursor_.SetHover(hover, allow);
}

void BattleMenu::Toast(const char* s)
{
    toast_    = s;
    toastTtl_ = 1.6f;
}

// 主循环把战斗内核的提示（满血 / 对象不可用 / 没道具了）推到这里显示
void BattleMenu::ShowToast(const char* utf8)
{
    Toast(utf8);
    toastTtl_ = 2.5f;
    Log("[MENU] 提示 %s\n", utf8 ? utf8 : "");
}

// 隐藏/恢复系统光标 —— 交给 BattleCursor（Lua 鼠标层 用自绘指针替换系统指针）

bool BattleMenu::ClickSlot(int mx, int my, int kind, int skill)
{
    for (const Slot& s : slots_) {
        if (mx < s.x || mx >= s.x + s.w || my < s.y || my >= s.y + s.h) continue;
        if (!SlotAllowed(s)) {
            if (armKind_ == KProtect)
                Toast(s.selfUnit ? "保护：不能保护自己" : "保护：只能点己方存活的人");
            else
                Toast((s.enemy ? "这个技能不能点敌方" : "这个指令只能点敌方"));
            return true;
        }
        Submit(kind, s.pos, skill);
        return true;
    }
    return false;
}

// 当前武装的指令允许点谁（服务端 取法术目标 的阵营规则：对象位段决定 我方/敌方）
bool BattleMenu::SlotAllowed(const Slot& s) const
{
    if (armKind_ == KSkill) {
        // 主动内丹（1209~1212）：服务端对象位段是"对敌一个目标"，只能点敌方
        if (IsNeidanActiveId(armSkill_)) return s.enemy;
        const SkillDef* sk = FindSkill(armSkill_);
        if (sk) {
            if (SkillTargetsAlly(sk)) return !s.enemy;        // 增益：点己方
            if (SkillFollowFirst(sk)) return true;            // 大手印等：两边都能点
            return s.enemy;
        }
        return s.enemy;
    }
    // 保护：Lua 保护只保护己方存活对象，且不能点自己（SetGuard 侧同样拦）
    if (armKind_ == KProtect) return !s.enemy && !s.selfUnit;
    if (armKind_ == KItem)    return true;                    // 药：自己人/召唤兽都行
    return s.enemy;                                           // 物理 / 捕捉
}

int BattleMenu::RandomEnemy()
{
    int cand[32];
    int n = 0;
    for (const Slot& s : slots_)
        if (s.enemy && n < 32) cand[n++] = s.pos;
    if (n <= 0) return 0;
    return cand[std::rand() % n];
}

void BattleMenu::Submit(int kind, int target, int skill)
{
    cursor_.Reset();
    cmdKind_   = kind;
    cmdTarget_ = target;
    cmdSkill_  = skill;
    cmdReady_  = true;
    // 记住"这条指令是哪个菜单出的"：主循环后面会 SetSummonMode(false) 切回人物菜单，
    //   若再用左右当前模式判断，防御特效就会落到人物身上（lua 是只给 操作目标 加动画）
    cmdFromSummon_ = summonMode_;
    st_        = S_None;
    armKind_   = KNone;
    // 便于实机核对指令有没有真的回传（写 debug.txt，也打到控制台）
    Log("[MENU] submit kind=%d target=%d skill=%d\n", kind, target, skill);
}

// 切换召唤兽指令面板（Lua 窗口层:打开召唤菜单 / 关闭召唤菜单）
void BattleMenu::SetSummonMode(bool on)
{
    if (summonMode_ == on) return;
    summonMode_ = on;
    nBtn_       = on ? 4 : 8;
    armKind_ = KNone;
    st_      = on ? S_Menu : S_None;
    page_    = 0;
    Layout();
    Log("[MENU] 召唤菜单 %s\n", on ? "打开" : "关闭");
}

// 道具列表：只列背包里有货的（服务端 从 self.对象.物品 取），按效果值从大到小
void BattleMenu::FillItemList()
{
    items_.clear();
    itemCounts_.clear();
    std::vector<InvSlot> list = Inventory::Get().BattleList();
    for (size_t i = 0; i < list.size(); ++i) {
        items_.push_back(list[i].itemId);
        itemCounts_.push_back(list[i].count);
    }
}

// 背包里选好药 → 进入"选目标"（对应 lua 道具.lua:226-229 把 m.I 交给战斗流程，
//   然后 战斗\对象.lua 的 选择目标 里 鼠标层.是否道具 分支：鼠标变道具形状 + 点目标 → 回复操作('道具', 位置, _道具)）
void BattleMenu::ArmItem(int itemId)
{
    const BattleItemDef* d = BattleItemById(itemId);
    armKind_  = KItem;
    armSkill_ = itemId;
    st_       = S_Target;
    cursor_.Reset();                 // 下一帧 UpdateCursor 会按 armKind_ 切到道具形状（r/s 18/19）
    char buf[192];
    if (d) snprintf(buf, sizeof(buf), "%s：点一个目标", d->name);
    else   snprintf(buf, sizeof(buf), "道具：点一个目标");
    Toast(buf);
    Log("[MENU] 背包选药 id=%d %s 对象=%s%s → 选目标（鼠标切道具形状）\n",
        itemId, d ? d->name : "?",
        (d && d->hero) ? "人物" : "", (d && d->summon) ? "召唤兽" : "");
}

void BattleMenu::ClickButton(int i)
{
    // 召唤菜单：法术 / 道具 / 防御 / 保护（物理靠点敌方目标）
    if (summonMode_) {
        switch (i)
        {
        case 0: st_ = S_Skill; spellNeedBuild_ = true; break;   // 法术（召唤兽技能表 → 290x290 法术窗）
        case 1:                                           // 道具（给召唤兽吃药）
            // lua 战斗_召唤菜单.lua 的道具按钮同样是 窗口层:打开战斗道具
            if (OnRequestBag) { OnRequestBag(); break; }
            FillItemList();
            if (items_.empty()) { Toast("没有战斗可用的道具"); break; }
            st_ = S_Item; page_ = 0; Layout();
            break;
        case 2: Submit(KDefend, 0, 0); break;              // 防御
        case 3:                                            // 保护
            armKind_ = KProtect; st_ = S_Target;
            Toast("保护：点己方一个人（替他挡物理伤害）");
            break;
        }
        return;
    }
    switch (i)
    {
    case 0:                        // 法术 -> 打开法术窗（Lua: 窗口层:打开人物法术界面）
        st_ = S_Skill;
        spellNeedBuild_ = true;
        break;
    case 1:                        // 道具
        // lua 战斗_人物菜单.lua:31-35「道具按钮」→ 窗口层:打开战斗道具(nid)
        //   不是自绘列表，而是弹道具窗（6x4 物品网格），在里面选"战斗是否可用"的药
        if (OnRequestBag) { OnRequestBag(); break; }
        FillItemList();
        if (items_.empty()) { Toast("没有战斗可用的道具"); break; }
        st_ = S_Item; page_ = 0; LayoutSkillRows();
        break;
    case 2:                        // 防御：直接回传指令（Lua: 添加动画 defense + 回复操作）
        Submit(KDefend, 0, 0);
        break;
    case 3:                        // 保护
        armKind_ = KProtect; st_ = S_Target;
        Toast("保护：点己方一个人（替他挡物理伤害）");
        break;
    case 4:                        // 召唤
        if (summonNames_.empty()) Submit(KSummon, 0, -1);   // 没有备用列表 = 放回召还的那只
        else { st_ = S_Summon; page_ = 0; LayoutSkillRows(); }
        break;
    case 5:                        // 召还
        Submit(KSummonBack, 0, 0);
        break;
    case 6:                        // 捕捉
        armKind_ = KCatch; st_ = S_Target;
        Toast("捕捉：点可抓的野怪（召唤库里有原型的才抓得住）");
        break;
    case 7:                        // 逃跑
        Submit(KFlee, 0, 0);
        break;
    }
}

bool BattleMenu::HandleEvent(const SDL_Event& e)
{
    if (st_ == S_None) return false;

    if (e.type == SDL_MOUSEBUTTONDOWN)
        Log("[MENU] down st=%d at (%d,%d) btn=%d\n", (int)st_, e.button.x, e.button.y, e.button.button);
    else if (e.type == SDL_KEYDOWN && e.key.repeat == 0)
        Log("[MENU] key sym=%d mod=%d st=%d\n", (int)e.key.keysym.sym, (int)e.key.keysym.mod, (int)st_);

    if (e.type == SDL_MOUSEWHEEL) {
        if (st_ == S_Skill) {
            // 法术窗：每个区域是一个独立列表（行高 28 行距 3，150 高可视 5 行），
            // 滚轮只滚鼠标所在的那一区
            int mx = mx_, my = my_;
            if (!DebugHoverPoint(&mx, &my)) inputs::Mouse(&mx, &my);
            for (int k = 0; k < 6; ++k) {
                if (!SpellAreaVisible(k)) continue;
                const SpellArea& A = areas_[k];
                const int lx = spx_ + A.x + 20, ly = spy_ + A.y;
                if (mx < lx || mx >= lx + 120 || my < ly || my >= ly + 150) continue;
                int maxScroll = (int)A.rows.size() - 5;
                if (maxScroll < 0) maxScroll = 0;
                int v = A.scroll - e.wheel.y;
                if (v < 0) v = 0;
                if (v > maxScroll) v = maxScroll;
                areas_[k].scroll = v;
                return true;
            }
            return true;
        }
        if (st_ == S_Item || st_ == S_Summon) {
            int pages = (ListCount() + RowsPerPage() - 1) / RowsPerPage();
            if (e.wheel.y > 0 && page_ > 0) { --page_; LayoutSkillRows(); }
            if (e.wheel.y < 0 && page_ + 1 < pages) { ++page_; LayoutSkillRows(); }
            return true;
        }
    }

    if (e.type == SDL_MOUSEMOTION) {
        mx_ = e.motion.x;
        my_ = e.motion.y;
        if (st_ == S_Menu) {
            for (int i = 0; i < nBtn_ && i < (int)btns_.size(); ++i)
                btns_[i].HandleEventAt(e, mx_, my_);     // 悬停高亮（第 1 帧）由按钮自己管
        }
        return true;                       // 菜单开着就吃掉鼠标移动，别让地图去高亮
    }

    if (e.type == SDL_KEYDOWN && e.key.repeat == 0 && (e.key.keysym.mod & KMOD_ALT)) {
        SDL_Keycode k = e.key.keysym.sym;
        if (k == SDLK_a) {
            // Lua: Alt+A -> 回复操作('物理')
            // 用户口径：Alt+A 不选目标，直接随机打一个敌人（省掉点目标这一步）
            int t = RandomEnemy();
            if (t <= 0) { Toast("没有可攻击的敌人"); return true; }
            Submit(KPhys, t, 0);
            return true;
        }
        if (k == SDLK_s) {                 // Lua: Alt+S -> 打开/切到法术
            st_ = S_Skill;
            spellNeedBuild_ = true;
            return true;
        }
        for (int i = 0; i < nBtn_; ++i) {
            if (kBtns[i].alt && k == kBtns[i].alt) {
                if (st_ == S_Menu || st_ == S_Skill) ClickButton(i);
                return true;
            }
        }
        return true;                       // 其它 Alt+键 在菜单里也不该传给地图
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && st_ == S_Skill) {
        // 法术窗（战斗_法术界面.lua）：左键选技能、右键/关闭按钮收窗
        mx_ = e.button.x; my_ = e.button.y;
        return HandleSpellDown(mx_, my_, e.button.button);
    }

    // ---- 右键取消"选中"（lua 界面\鼠标层.lua:消息事件 SDL.MOUSE_UP 右键返回）----
    //   lua 流程：点 法术/道具/捕捉 后，鼠标层切成 法术/道具/捕捉 形状（并把 界面层/窗口层 藏起来），
    //   等玩家点目标；此时右键 → 附加:返回() / 正常形状() → 窗口层重新可见，
    //   等于取消这次选中、回到人物菜单，可以重新点按钮选新的技能/道具。
    //   ★ 原来这段写在「仅左键」的分支里（外层条件 e.button == SDL_BUTTON_LEFT），
    //   右键事件根本进不来，所以项目里右键取消一直等于没有。
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT && st_ == S_Target) {
        mx_ = e.button.x; my_ = e.button.y;
        const int canceled = armKind_;
        armKind_  = KNone;
        armSkill_ = 0;
        st_       = S_Menu;
        cursor_.Reset();                       // 下一帧 UpdateCursor 恢复正常指针
        if (canceled == KSkill)      Toast("已取消选中，可重新选择法术");
        else if (canceled == KItem)  Toast("已取消选中，可重新选择道具");
        else if (canceled == KCatch) Toast("已取消选中，可重新选择捕捉目标");
        else                         Toast("已取消选中");
        Log("[MENU] 右键取消选中 kind=%d → 回指令菜单\n", canceled);
        return true;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        mx_ = e.button.x; my_ = e.button.y;

        if (st_ == S_Menu) {
            for (int i = 0; i < nBtn_ && i < (int)btns_.size(); ++i) {
                if (btns_[i].HandleEventAt(e, mx_, my_))    // 命中按下 → 第 2 帧
                    return true;
            }
            // 菜单里直接点敌人 = 物理攻击这个目标（不必先按 Alt+A）
            if (ClickSlot(mx_, my_, KPhys, 0)) return true;
            return true;
        }

        if (st_ == S_Item || st_ == S_Summon) {
            // 翻页
            const BRect& pr = sprev_;
            const BRect& nx = snext_;
            if (mx_ >= pr.x && mx_ < pr.x + pr.w && my_ >= pr.y && my_ < pr.y + pr.h) {
                if (page_ > 0) { --page_; LayoutSkillRows(); }
                return true;
            }
            if (mx_ >= nx.x && mx_ < nx.x + nx.w && my_ >= nx.y && my_ < nx.y + nx.h) {
                int pages = (ListCount() + RowsPerPage() - 1) / RowsPerPage();
                if (page_ + 1 < pages) { ++page_; LayoutSkillRows(); }
                return true;
            }
            // 点某一行 = 选中它，进入选目标
            int start = page_ * RowsPerPage();
            for (int i = 0; i < srowCount_; ++i) {
                const BRect& r = srow_[i];
                if (mx_ >= r.x && mx_ < r.x + r.w && my_ >= r.y && my_ < r.y + r.h) {
                    int idx = start + i;
                    if (st_ == S_Skill) {
                        if (idx < (int)skills_.size()) {
                            armKind_  = KSkill;
                            armSkill_ = skills_[idx];
                            st_       = S_Target;
                            const SkillDef* s = FindSkill(armSkill_);
                            const bool ally = s && SkillTargetsAlly(s);
                            Toast(s ? (std::string(s->name) + (ally ? "：点己方" : "：点目标")).c_str()
                                    : "法术：点目标");
                        }
                    } else if (st_ == S_Summon) {
                        if (idx < (int)summonNames_.size()) {
                            // Submit(kind, target, skill)：召唤的"备用列表下标"走 skill 传，
                            //   服务端 指令_召唤 用的是 self.技能（DoSummonCall(skillId)）。
                            //   之前把下标塞进 target、skill 传 -1，结果 SummonReserveOut(-1)
                            //   走"没有备用列表 → 把召还下去的那只放回来"，外形/属性都还是原来那只。
                            Submit(KSummon, 0, idx);
                        }
                    } else {
                        if (idx < (int)items_.size()) {
                            armKind_  = KItem;
                            armSkill_ = items_[idx];
                            st_       = S_Target;
                            const char* nm = "";
                            for (int k = 0; k < BattleField::ItemCount(); ++k)
                                if (BattleField::ItemId(k) == armSkill_) { nm = BattleField::ItemName(k); break; }
                            Toast((std::string(nm) + "：点目标").c_str());
                        }
                    }
                    return true;
                }
            }
            // 点空白 = 关列表，回菜单
            st_ = S_Menu;
            return true;
        }

        if (st_ == S_Target) {
            if (ClickSlot(mx_, my_, armKind_, armSkill_)) return true;
            return true;
        }        return true;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) {
        if (st_ == S_Menu) {
            // 只有"按下也在按钮内"才算点击，语义和原来一样，只是交给 WasButton 判
            for (int i = 0; i < nBtn_ && i < (int)btns_.size(); ++i)
                btns_[i].HandleEventAt(e, e.button.x, e.button.y);
            return true;
        }
    }

    // 调试键 B（退出战斗）/ Esc 在菜单期间也放行，免得被倒计时拖住
    if (e.type == SDL_KEYDOWN && !(e.key.keysym.mod & KMOD_ALT) &&
        (e.key.keysym.sym == SDLK_b || e.key.keysym.sym == SDLK_ESCAPE))
        return false;

    return st_ != S_None;      // 其余鼠标/键盘（不含窗口事件）在菜单期间都不往下传
}

// ---------------------------------------------------------------- 绘制

void BattleMenu::Text(SDL_Renderer* r, const char* s, int x, int y, SDL_Color c, bool centerX)
{
    if (!font_ || !r || !s) return;
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font_, s, c);
    if (!surf) return;
    SDL_Texture* tx = SDL_CreateTextureFromSurface(r, surf);
    if (tx) {
        SDL_Rect dst = { centerX ? x - surf->w / 2 : x, y, surf->w, surf->h };
        SDL_RenderCopy(r, tx, NULL, &dst);
        SDL_DestroyTexture(tx);
    }
    SDL_FreeSurface(surf);
}

void BattleMenu::DrawPanel(SDL_Renderer* r)
{
    Was* usePanel = (summonMode_ && summonPanel_) ? summonPanel_ : panel_;
    if (!usePanel) return;
    usePanel->SetFrame(0);
    usePanel->Render(r, px_, py_);

    for (int i = 0; i < nBtn_; ++i) {
        if (i < (int)btns_.size()) {
            btns_[i].Render();                       // 状态→帧映射交给 WasButton
            continue;
        }
        if (!btn_[i]) continue;                      // 兜底：老路径（未初始化按钮时）
        btn_[i]->SetFrame(0);
        btn_[i]->Render(r, brect_[i].x, brect_[i].y);
    }
}

void BattleMenu::DrawCountdown(SDL_Renderer* r, float left)
{
    int n = (int)(left + 0.999f);          // 向上取整：60.0 -> 60
    if (n < 0) n = 0;

    int sw = 1366;
    if (r) SDL_GetRendererOutputSize(r, &sw, NULL);

    // 客户端 辅助\战斗_倒时.lua:30 + 精灵_数字.lua:置数字：按位数逐位画、整体居中
    // （60 秒倒计时 → "60" 两位；原实现只取 0~9 一位）
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", n);

    int total = 0;
    for (const char* c = buf; *c; ++c) {
        int di = *c - '0';
        Was* d = digit_[(di >= 0 && di <= 9) ? di : 0];
        if (d) total += d->GetWidth();
    }
    int x = sw / 2 - total / 2;
    for (const char* c = buf; *c; ++c) {
        int di = *c - '0';
        Was* d = digit_[(di >= 0 && di <= 9) ? di : 0];
        if (!d) continue;
        const int w = d->GetWidth();
        d->SetAnchor(Was::Anchor::FrameCenter);   // 中心锚点：按位宽推进即可
        d->SetFrame(0);
        d->Render(r, x + w / 2, 80);
        x += w;
    }
}

// ---------------------------------------------------------------------------
//  法术窗（Lua 界面\窗口\战斗\战斗_法术界面.lua 逐条对齐）
//
//  · 窗口：底图 gires/main/border.tcp 九宫拉伸（lua 取拉伸图像_宽高 的 p1..p4 = 5）
//          人物 420x350 / 召唤兽 290x290，坐标 (屏宽-宽)//2, (屏高-高)//2
//  · 关闭按钮：创建关闭按钮3() → 按钮 (-38, 10)、素材 ui2/关闭_1.tcp 第 1 帧
//  · 区域：x,y = 5,5；每区 +140；i == 3 时 x = 10、y += 180（6 个 140x180 控件）
//  · 区内容：竖排文本 (0,0,20,150) F16B #cCBB55B；列表 (20,0,120,150) 行高 28 行距 3
//  · 行：图标 magic/icon/%04d.tga 拉伸 28x28（15 个法门/法宝技能 lua 不画图标）；
//        名字 (30,5) F16B（遗忘 → #cff0000）；MP/HP 不够在 (x+13,y+12) 盖小叹号
//  · 悬停：技能提示（窗口正上方，宽 = 窗口宽，高 = 文字高 + 30，"消耗MP：x,当前MP：y"）
//          坐标提示（鼠标 +35,+35，透明框_2 拉成 文字宽高 + 10，门派/师傅/法系/熟练度 + 说明）
// ---------------------------------------------------------------------------
namespace
{

// 数据\技能库.lua 里 法系 → 缩写 是一一对应的（16 条），法术窗 技能1..3 的竖排标题就是它
const char* AbbrOfFamily(const char* fam)
{
    if (!fam || !*fam) return nullptr;
    static const struct { const char* fam; const char* abbr; } kMap[] = {
        { "封印",   "冰"   }, { "毒",     "毒"   }, { "混乱", "混"   }, { "昏睡", "睡"   },
        { "震慑",   "震慑" }, { "牛",     "牛"   }, { "盘",   "盘"   }, { "速",   "速"   },
        { "风",     "风"   }, { "火",     "火"   }, { "雷",   "雷"   }, { "水",   "水"   },
        { "魅惑",   "魅惑" }, { "鬼火",   "鬼火" }, { "三尸虫", "三尸" }, { "遗忘", "遗忘" },
    };
    for (const auto& m : kMap)
        if (std::strcmp(m.fam, fam) == 0) return m.abbr;
    return nullptr;
}

// lua 添加技能 里点名不画图标的 15 个法门/法宝技能（它们 图标 0121..0137 是给技能窗的）
bool IsFabaoNoIcon(const std::string& name)
{
    static const char* kNoIcon[] = {
        "银索金铃", "将军令", "大势锤", "七宝玲珑塔", "黑龙珠", "幽冥鬼手", "大手印",
        "绝情鞭", "情网", "宝莲灯", "金箍儿", "番天印", "锦襕袈裟", "白骨爪", "化蝶",
    };
    for (const char* n : kNoIcon)
        if (name == n) return true;
    return false;
}

// 召唤法术界面：lua 用 v.是否内丹 分到 区域2「其它」，这里用内丹 id 段近似
bool IsNeidanIdRange(int id)
{
    return (id >= 1209 && id <= 1212) || (id >= 1301 && id <= 1317);
}

// UTF-8 逐字切开（竖排标题一个字一行）
std::vector<std::string> SplitGlyphs(const std::string& s)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); )
    {
        std::string g(1, s[i]);
        ++i;
        while (i < s.size() && (s[i] & 0xC0) == 0x80) { g.push_back(s[i]); ++i; }
        out.push_back(g);
    }
    return out;
}

RichText& SpellTip1()   // 技能提示（F18B，文本控件 5,15,300,300）
{
    static RichText t;
    return t;
}

RichText& SpellTip2()   // 坐标提示（默认字体，文本控件 5,5,300,300）
{
    static RichText t;
    return t;
}

} // namespace

bool BattleMenu::SpellAreaVisible(int i) const
{
    if (i < 0 || i > 5) return false;
    return summonMode_ ? (i < 2) : true;      // 召唤法术界面只显示 区域1/区域2
}

bool BattleMenu::SpellRowRect(int area, int row, int* x, int* y, int* w, int* h) const
{
    if (!SpellAreaVisible(area)) return false;
    const SpellArea& A = areas_[area];
    if (row < 0 || row >= (int)A.rows.size()) return false;
    if (row < A.scroll || row >= A.scroll + 5) return false;    // 150 高 / 31 步进 = 可视 5 行
    const int vis = row - A.scroll;
    if (x) *x = spx_ + A.x + 20;               // 列表 20,0,120,150
    if (y) *y = spy_ + A.y + vis * 31;         // 行高度 28 + 行间距 3
    if (w) *w = 120;
    if (h) *h = 28;
    return true;
}

bool BattleMenu::SpellRowAt(int mx, int my, int* area, int* row) const
{
    for (int k = 0; k < 6; ++k)
    {
        if (!SpellAreaVisible(k)) continue;
        const SpellArea& A = areas_[k];
        const int lx = spx_ + A.x + 20, ly = spy_ + A.y;
        if (mx < lx || mx >= lx + 120 || my < ly || my >= ly + 150) continue;
        const int rel = (my - ly) + A.scroll * 31;
        const int idx = rel / 31;
        if (idx < 0 || idx >= (int)A.rows.size()) return false;
        if (rel % 31 >= 28) return false;      // 落在 3px 行间距里不算点中行
        if (area) *area = k;
        if (row)  *row  = idx;
        return true;
    }
    return false;
}

SDL_Texture* BattleMenu::SpellIcon(int icon)
{
    if (icon <= 0 || !renderer_) return nullptr;

    auto it = spellIcons_.find(icon);
    if (it != spellIcons_.end())
        return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    if (spellIconMissing_.count(icon)) return nullptr;

    char rel[64];
    std::snprintf(rel, sizeof(rel), "magic/icon/%04d.tga", icon);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel).c_str());
    if (!img)
    {
        spellIconMissing_[icon] = true;
        Log("[MENU] 法术图标缺失: %s\n", rel);
        return nullptr;
    }
    spellIcons_[icon] = img;
    return img->AcquireTexture(renderer_);
}

void BattleMenu::ClearSpellIcons()
{
    for (auto& kv : spellIcons_)
        if (kv.second) kv.second->Release();
    spellIcons_.clear();
    spellIconMissing_.clear();
}

void BattleMenu::LayoutSpellWindow()
{
    int w = vw_, h = vh_;
    if (renderer_) SDL_GetRendererOutputSize(renderer_, &w, &h);
    spx_ = (w - spellW_) / 2;
    spy_ = (h - spellH_) / 2;

    // lua：local x,y = 5,5；每区 +140；i == 3 时 x = 10, y = y + 180
    int ax = 5, ay = 5;
    for (int i = 0; i < 6; ++i)
    {
        areas_[i].x = ax;
        areas_[i].y = ay;
        ax += 140;
        if (i == 2) { ax = 10; ay += 180; }
    }
}

//  打开人物法术界面 / 打开召唤法术界面：清区 → 排序 → 按 区域 填 → 缩写 盖标题
void BattleMenu::CloseListState()
{
    if (st_ == S_Skill || st_ == S_Item || st_ == S_Summon) st_ = S_Menu;
}

void BattleMenu::DebugOpenSummonList()
{
    if (st_ != S_Menu || summonNames_.empty()) return;
    st_ = S_Summon;
    page_ = 0;
    LayoutSkillRows();
}

bool BattleMenu::DebugRowRect(int row, int* x, int* y, int* w, int* h) const
{
    if (row < 0 || row >= srowCount_) return false;
    const BRect& r = srow_[row];
    *x = r.x; *y = r.y; *w = r.w; *h = r.h;
    return true;
}

void BattleMenu::DebugOpenSpellWindow()
{
    if (st_ != S_Menu) return;      // 只有指令态才开（与点「法术」按钮同一条件）
    st_          = S_Skill;
    spellNeedBuild_ = true;
}

void BattleMenu::BuildSpellWindow(const std::vector<Unit>* units)
{
    spellNeedBuild_ = false;
    spellW_ = summonMode_ ? 290 : 420;
    spellH_ = summonMode_ ? 290 : 350;
    LayoutSpellWindow();

    // 当前MP/当前HP：本回合正在下指令的单位（slots_ 里 selfUnit 那格与 units 同序）
    double mp = 0.0, hp = 0.0;
    int caster = -1;
    for (int i = 0; i < (int)slots_.size(); ++i)
        if (slots_[i].selfUnit) { caster = i; break; }
    if (units)
    {
        if (caster >= 0 && caster < (int)units->size())
        {
            mp = (*units)[caster].mp;
            hp = (*units)[caster].hp;
        }
        else
        {
            for (const Unit& u : *units)
                if (!u.enemy) { mp = u.mp; hp = u.hp; break; }
        }
    }
    spellMp_ = mp;
    spellHp_ = hp;

    static const char* kLabel[6] = { "技能1", "技能2", "技能3", "法门", "天赋", "其它" };
    for (int i = 0; i < 6; ++i)
    {
        areas_[i].rows.clear();
        areas_[i].scroll = 0;
        if (summonMode_)
            areas_[i].label = (i == 0) ? "召唤兽" : ((i == 1) ? "其它" : "");
        else
            areas_[i].label = (i < 3) ? "" : kLabel[i];    // 打开人物法术界面：前两区先清空标题
    }

    struct Cand { int pos; int area; SpellRow row; };
    std::vector<Cand> list;

    for (int id : skills_)
    {
        const SkillDef* sd = FindSkill(id);
        if (!sd || !sd->name || !*sd->name) continue;

        const SkillCatalog::Rec* rec = SkillCatalog::Find(sd->name);
        Cand c;
        c.pos        = rec ? rec->pos : 0;
        c.area       = 6;
        c.row.skillId = id;
        c.row.name    = sd->name;

        if (!summonMode_)
        {
            // 人物：lua 只认 技能库[v.名称] 里有 区域 的条目
            if (rec && rec->area >= 1 && rec->area <= 6) c.area = rec->area;
            // lua：v.缩写 == nil → 当法宝处理，一律改到 区域6「其它」（那 15 个法门技能就是这条）
            if (!rec || !AbbrOfFamily(rec->family)) c.area = 6;
        }
        else
        {
            c.area = IsNeidanIdRange(id) ? 2 : 1;      // 是否内丹 → 其它 / 召唤兽
        }

        const double rowProf = BattleMenuSkillProf(skills_, skillProfs_, prof_, id);
        if (rec)
        {
            c.row.icon      = rec->icon;
            c.row.hasSchool = rec->school && *rec->school;
            if (c.row.hasSchool)
            {
                c.row.school = rec->school ? rec->school : "";
                c.row.master = rec->master ? rec->master : "";
                c.row.family = rec->family ? rec->family : "";
            }
            c.row.desc = SkillCatalog::Describe(rec, (long long)rowProf);
        }
        if (IsFabaoNoIcon(c.row.name)) c.row.icon = 0;  // 法门/法宝那 15 个 lua 不画图标

        // 主动内丹不是法术：花的是气血/魔法，SkillData 里 MP 消耗记 0，这里也不做 MP 校验
        c.row.costMp = IsNeidanActiveId(id) ? 0.0 : SkillMpCost(sd, rowProf);
        c.row.costHp = 0.0;    // 服务端 消耗.消耗HP 本机没落库，保持 0（小叹号只看 MP）

        list.push_back(c);
    }

    // lua：table.sort(nlist, 位置 升序)
    std::stable_sort(list.begin(), list.end(),
        [](const Cand& a, const Cand& b) {
            if (a.pos != b.pos) return a.pos < b.pos;
            return a.row.name < b.row.name;
        });

    for (const Cand& c : list)
    {
        int ai = c.area - 1;
        if (ai < 0) ai = 0;
        if (ai > 5) ai = 5;
        areas_[ai].rows.push_back(c.row);
        // lua：if v.缩写 ~= nil then 区域.文本:置文本('#cCBB55B'..v.缩写)
        if (!summonMode_ && c.row.hasSchool)
        {
            const char* ab = AbbrOfFamily(c.row.family.c_str());
            if (ab && *ab) areas_[ai].label = ab;
        }
    }

    Log("[MENU] 法术窗 %s 尺寸=%dx%d 技能=%d 各区=%d/%d/%d/%d/%d/%d MP=%.0f\n",
        summonMode_ ? "召唤兽" : "人物", spellW_, spellH_, (int)skills_.size(),
        (int)areas_[0].rows.size(), (int)areas_[1].rows.size(), (int)areas_[2].rows.size(),
        (int)areas_[3].rows.size(), (int)areas_[4].rows.size(), (int)areas_[5].rows.size(), spellMp_);
}

void BattleMenu::DrawSpellWindow(SDL_Renderer* r)
{
    if (!r) return;
    LayoutSpellWindow();
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    // border.tcp 只有一圈边框、中间是透明的（同 GameUI 频道菜单那条注释），
    // 先垫一层暗底，否则行文字压在战场/人物身上读不清
    UiDraw::Fill(r, spx_, spy_, spellW_, spellH_, 0, 0, 0, 120);

    const WasFrame* bf = spellBorder_ ? spellBorder_->GetFrame(0) : nullptr;
    if (bf && bf->tex)
        UiDraw::NineSlice(r, bf->tex, bf->width, bf->height, spx_, spy_, spellW_, spellH_, 5);
    else
        UiDraw::Frame(r, spx_, spy_, spellW_, spellH_, 188, 158, 92, 255);

    // 关闭按钮不在这里画：它在 lua 里是窗口里最后创建的按钮（子控件顺序在 6 个区域之后），
    // 必须压在区域标题/图标/名字之上，放到本函数末尾统一画

    for (int k = 0; k < 6; ++k)
    {
        if (!SpellAreaVisible(k)) continue;
        const SpellArea& A = areas_[k];

        // 竖排标题：文本控件 (0,0,20,150)，F16B，#cCBB55B = (203,181,91)
        if (!A.label.empty())
        {
            const std::vector<std::string> glyphs = SplitGlyphs(A.label);
            const int cx = spx_ + A.x + 10;                    // 20 宽居中
            int ly = spy_ + A.y;
            for (const std::string& g : glyphs)
            {
                Text(r, g.c_str(), cx, ly, SDL_Color{ 203, 181, 91, 255 }, true);
                ly += 18;
            }
        }

        // 列表：120x150，行 28 + 间距 3，超出的裁掉（lua 列表是裁剪控件）
        SDL_Rect clip = { spx_ + A.x + 20, spy_ + A.y, 120, 150 };
        SDL_RenderSetClipRect(r, &clip);

        for (int i = A.scroll; i < (int)A.rows.size() && i < A.scroll + 5; ++i)
        {
            int rx = 0, ry = 0, rw = 0, rh = 0;
            if (!SpellRowRect(k, i, &rx, &ry, &rw, &rh)) continue;
            const SpellRow& srow = A.rows[i];

            if (srow.icon > 0)
            {
                if (SDL_Texture* tex = SpellIcon(srow.icon))
                {
                    SDL_Rect dst = { rx, ry, 28, 28 };      // 置拉伸(28,28)
                    SDL_RenderCopy(r, tex, nullptr, &dst);
                }
            }

            // 消耗MP > 当前MP（或 消耗HP > 当前HP）→ 小叹号 (x+13, y+12)
            if (spellBang_ &&
                ((srow.costMp > 0.0 && srow.costMp > spellMp_) ||
                 (srow.costHp > 0.0 && srow.costHp > spellHp_)))
            {
                spellBang_->SetFrame(0);
                spellBang_->Render(r, rx + 13, ry + 12);
            }

            // 名字 (30,5) F16B；遗忘 → #cff0000
            Text(r, srow.name.c_str(), rx + 30, ry + 5,
                 srow.forgotten ? SDL_Color{ 255, 0, 0, 255 } : SDL_Color{ 255, 255, 255, 255 });
        }

        SDL_RenderSetClipRect(r, nullptr);
    }

    // 关闭按钮（创建关闭按钮3：按钮 -38,10；素材 ui2/关闭_1.tcp 第 1 帧）
    // 放在最后画 = 压在 6 个区域（竖排标题/图标/名字/小叹号）之上，与 lua 子控件顺序一致
    SDL_RenderSetClipRect(r, nullptr);
    if (spellClose_ && spellClose_->GetWidth() > 0)
    {
        spellClose_->SetAnchor(Was::Anchor::TopLeft);
        spellClose_->SetFrame(0);
        spellClose_->Render(r, spx_ + spellW_ - 38, spy_ + 10);
    }
}

void BattleMenu::DrawSpellTips(SDL_Renderer* r)
{
    if (!r || st_ != S_Skill) return;

    int a = -1, i = -1;
    if (!SpellRowAt(mx_, my_, &a, &i)) return;
    const SpellRow& row = areas_[a].rows[i];

    int sw = vw_;
    SDL_GetRendererOutputSize(r, &sw, nullptr);

    static bool tipsReady = false;
    if (!tipsReady)
    {
        SpellTip1().SetRenderer(r);
        SpellTip1().SetFont(18, true);      // __res.F18B
        SpellTip1().SetWidth(300);          // 文本控件 (5,15,300,300)
        SpellTip1().SetLineSpacing(2);
        SpellTip2().SetRenderer(r);
        SpellTip2().SetFont(16, false);
        SpellTip2().SetWidth(300);
        SpellTip2().SetLineSpacing(2);
        tipsReady = true;
    }

    // ---- 技能提示：窗口正上方，宽 = 法术界面.宽度，高 = 文字高 + 30 ----
    char mpbuf[128];
    std::snprintf(mpbuf, sizeof(mpbuf), "消耗MP：%.0f,当前MP：%.0f", row.costMp, spellMp_);
    static std::string lastTip1;                       // 文本没变就不重建排版/纹理
    if (lastTip1 != mpbuf) { SpellTip1().SetText(mpbuf); lastTip1 = mpbuf; }

    int tw = 0, th = 0;
    SpellTip1().Measure(&tw, &th);
    const int tipH = th + 30;
    int tipX = spx_;
    int tipY = spy_ - tipH;
    if (spy_ - tipH < 0) tipY = 0;                 // lua：y - h - 30 < 0 → y = h + 30
    if (tipX + spellW_ > sw) tipX = sw - spellW_;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    UiDraw::Fill(r, tipX, tipY, spellW_, tipH, 0, 0, 0, 170);
    const WasFrame* bf = spellBorder_ ? spellBorder_->GetFrame(0) : nullptr;
    if (bf && bf->tex)
        UiDraw::NineSlice(r, bf->tex, bf->width, bf->height, tipX, tipY, spellW_, tipH, 5);
    else
        UiDraw::Frame(r, tipX, tipY, spellW_, tipH, 188, 158, 92, 255);
    SpellTip1().Draw(r, tipX + 5, tipY + 15);

    // ---- 坐标提示：鼠标 +35,+35，底图 透明框_2 拉成 (文字宽+10, 文字高+10) ----
    std::string txt;
    if (row.hasSchool)
    {
        char head[512];
        std::snprintf(head, sizeof(head),
                      "【门派】%s#r【师傅】%s#r【法术系】%s#r【熟练度】%lld#r【消耗MP】%.0f#r#G",
                      row.school.c_str(), row.master.c_str(), row.family.c_str(),
                      (long long)BattleMenuSkillProf(skills_, skillProfs_, prof_, row.skillId), row.costMp);
        txt = head + row.desc;
    }
    else
    {
        txt = row.desc;
    }
    if (txt.empty()) return;

    static std::string lastTip2;
    if (lastTip2 != txt) { SpellTip2().SetText(txt); lastTip2 = txt; }
    int w2 = 0, h2 = 0;
    SpellTip2().Measure(&w2, &h2);
    int x2 = mx_ + 35, y2 = my_ + 35;
    if (x2 + w2 + 10 > sw) x2 = sw - w2 - 10;

    UiDraw::Fill(r, x2, y2, w2 + 10, h2 + 10, 0, 0, 0, 210);
    const WasFrame* tf = spellTipBg_ ? spellTipBg_->GetFrame(0) : nullptr;
    if (tf && tf->tex)
        UiDraw::NineSlice(r, tf->tex, tf->width, tf->height, x2, y2, w2 + 10, h2 + 10, 5);
    else
        UiDraw::Frame(r, x2, y2, w2 + 10, h2 + 10, 200, 165, 90, 255);
    SpellTip2().Draw(r, x2 + 5, y2 + 5);
}

bool BattleMenu::HandleSpellDown(int mx, int my, int button)
{
    // 右键 = 关窗回指令菜单
    if (button == SDL_BUTTON_RIGHT) { st_ = S_Menu; return true; }

    // 关闭按钮（创建关闭按钮3，按钮左上 = 窗口宽 - 38, 10）
    if (spellClose_ && spellClose_->GetWidth() > 0)
    {
        const int w = spellClose_->GetWidth(), h = spellClose_->GetHeight();
        const int bx = spx_ + spellW_ - 38, by = spy_ + 10;
        if (mx >= bx && mx < bx + w && my >= by && my < by + h)
        {
            st_ = S_Menu;
            return true;
        }
    }

    int a = -1, i = -1;
    if (SpellRowAt(mx, my, &a, &i))
    {
        const SpellRow& row = areas_[a].rows[i];
        armKind_  = KSkill;
        armSkill_ = row.skillId;
        st_       = S_Target;
        const SkillDef* s = FindSkill(armSkill_);
        const bool ally = s && SkillTargetsAlly(s);
        Toast(s ? (std::string(s->name) + (ally ? "：点己方" : "：点目标")).c_str()
                : "法术：点目标");
        return true;
    }

    // 点窗口外 = 关窗回菜单（与原来的列表口径一致）
    if (mx < spx_ || mx >= spx_ + spellW_ || my < spy_ || my >= spy_ + spellH_)
        st_ = S_Menu;

    return true;
}

void BattleMenu::DrawTargets(SDL_Renderer* r, const std::vector<Unit>* units)
{
    (void)units;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    for (const Slot& s : slots_) {
        bool hot    = (mx_ >= s.x && mx_ < s.x + s.w && my_ >= s.y && my_ < s.y + s.h);
        bool armed  = (st_ == S_Target);       // 已武装指令：可点的目标闪框
        bool allow  = armed && SlotAllowed(s); // 阵营规则：增益点己方、物理/捕捉点敌方

        if (allow) {
            // 可点目标：红框 + 头顶闪烁三角（用三条横线拼一个下箭头）
            SDL_SetRenderDrawColor(r, 230, 60, 50, hot ? 255 : 150);
            SDL_Rect rr = { s.x + 6, s.y + 8, s.w - 12, s.h - 8 };
            SDL_RenderDrawRect(r, &rr);

            int cx = s.x + s.w / 2;
            int cy = s.y - 6;
            int a = (int)((luanTimer_ * 6.0f)) & 1 ? 255 : 140;
            SDL_SetRenderDrawColor(r, 255, 220, 60, (Uint8)a);
            for (int k = 0; k < 6; ++k) {
                int half = 6 - k;
                SDL_RenderDrawLine(r, cx - half, cy + k, cx + half, cy + k);
            }
        }
        // lua 菜单态/普通态对敌人只有鼠标形状 + 对象整只高亮（战斗\对象.lua:67-120），
        // 不画单位格子外框；这里的旧「悬停敌人浅框」已移除，改由 ActionPlayer 的整只精灵高亮。
    }
}

// ---------------------------------------------------------------------------
//  BUFF 图标栏：内丹常驻特效（1301~1317）
//  客户端原版口径（界面\状态栏_手机.lua:393-447）：22x22 格子，底图
//  'gires3/button/buff-di.tcp'，图标拉伸到 20x20 画在格子里面。
//  这里没有"内丹特效"的专属小图标（原版 BUFF 网格只认 物品库 图标，内丹特效
//  在服务端是没有图标的），所以格子内层用"组配色 + 内丹首字"来区分 4 组 17 个内丹。
// ---------------------------------------------------------------------------
static std::string FirstGlyph(const std::string& s)
{
    if (s.empty()) return std::string();
    std::string out;
    out.push_back(s[0]);
    for (size_t i = 1; i < s.size(); ++i) {
        if ((s[i] & 0xC0) == 0x80) out.push_back(s[i]);   // UTF-8 续字节
        else break;
    }
    return out;
}

void BattleMenu::DrawBuffIcons(SDL_Renderer* r)
{
    if (buffs_.empty()) return;
    if (!buffFrame_) buffFrame_ = GetSprite("gires3/button/buff-di.tcp", pool_);

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    for (size_t i = 0; i < slots_.size() && i < buffs_.size(); ++i)
    {
        const BuffTag& t = buffs_[i];
        if (t.id <= 0) continue;
        const Slot& s = slots_[i];

        const int sz = 22;
        const int x  = s.x + 3;
        const int y  = s.y + s.h - sz - 2;      // 贴在单位框左脚边
        SDL_Rect box = { x, y, sz, sz };

        // 4 组配色（和 Neidan.h 里的分组一一对应）
        SDL_Color col;
        switch (NeidanFxGroup(t.id))
        {
        case 1: col = SDL_Color{ 176, 62, 52, 220 }; break;    // 1301~1303/1314
        case 2: col = SDL_Color{ 58, 108, 176, 220 }; break;   // 1304~1306/1315
        case 3: col = SDL_Color{ 190, 128, 40, 220 }; break;   // 1307~1309/1316
        case 4: col = SDL_Color{ 132, 76, 168, 220 }; break;   // 1310~1312/1317
        default: col = SDL_Color{ 90, 90, 90, 200 }; break;
        }
        SDL_SetRenderDrawColor(r, col.r, col.g, col.b, col.a);
        SDL_RenderFillRect(r, &box);

        if (buffFrame_) {                        // 原版格子边框（22x22，buff-di.tcp）
            buffFrame_->SetFrame(0);
            buffFrame_->Render(r, x, y);
            // 边框内部是深色底，组配色要"罩"在它上面才看得见（内缩 2px 不压到金边）
            SDL_Rect inner = { x + 2, y + 2, sz - 4, sz - 4 };
            SDL_SetRenderDrawColor(r, col.r, col.g, col.b, 110);
            SDL_RenderFillRect(r, &inner);
        } else {
            SDL_SetRenderDrawColor(r, 232, 220, 180, 255);
            SDL_RenderDrawRect(r, &box);
        }

        // lua 战斗内丹只挂特效动画，不在图标上写名字；只有普通 BUFF 带 name 时才画首字
        std::string g = FirstGlyph(t.name);
        if (!g.empty()) {
            // 深色衬底：保证浅色地面上"字"也看得清
            SDL_Rect label = { x + 2, y + sz - 14, sz - 4, 12 };
            SDL_SetRenderDrawColor(r, 0, 0, 0, 150);
            SDL_RenderFillRect(r, &label);
            Text(r, g.c_str(), x + sz / 2, y + 4, SDL_Color{ 252, 246, 226, 255 }, true);
        }
    }
}

// 道具列表：几何与技能列表一致（同一套行/翻页按钮）
void BattleMenu::DrawItemList(SDL_Renderer* r)
{
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_Rect bg = { slx_, sly_, slw_, slh_ };
    SDL_SetRenderDrawColor(r, 20, 22, 28, 232);
    SDL_RenderFillRect(r, &bg);
    SDL_SetRenderDrawColor(r, 190, 160, 90, 255);
    SDL_RenderDrawRect(r, &bg);

    int pages = (ListCount() + RowsPerPage() - 1) / RowsPerPage();
    if (pages < 1) pages = 1;
    char hdr[96];
    snprintf(hdr, sizeof(hdr), "道具 %d/%d 页  共%d个（战斗可用）", page_ + 1, pages, (int)items_.size());
    Text(r, hdr, slx_ + 10, sly_ + 8, SDL_Color{ 235, 205, 120, 255 });

    if (items_.empty()) {
        Text(r, "没有战斗可用的道具", slx_ + 12, sly_ + 40, SDL_Color{ 200, 120, 110, 255 });
        return;
    }

    int start = page_ * RowsPerPage();
    for (int i = 0; i < srowCount_; ++i) {
        const BRect& row = srow_[i];
        int idx = start + i;
        if (idx >= (int)items_.size()) break;

        bool hoverRow = (mx_ >= row.x && mx_ < row.x + row.w && my_ >= row.y && my_ < row.y + row.h);
        SDL_SetRenderDrawColor(r, hoverRow ? 78 : 40, hoverRow ? 72 : 44, 34, 255);
        SDL_Rect rowBg = { row.x, row.y, row.w, row.h };
        SDL_RenderFillRect(r, &rowBg);

        const int iid = items_[idx];
        const int cnt = (idx < (int)itemCounts_.size()) ? itemCounts_[idx] : 0;
        const char* nm = "";
        int kind = 0, val = 0;
        for (int k = 0; k < BattleField::ItemCount(); ++k)
            if (BattleField::ItemId(k) == iid) {
                nm  = BattleField::ItemName(k);
                kind = BattleField::ItemKind(k);
                val  = BattleField::ItemValue(k);
                break;
            }

        // lua 战斗道具窗复用 道具.lua 的道具网格：格子画的是背包里该道具的真实图
        // item/item120/<id>.tga（120x120 缩放进格子），这里按行高缩放到 22x22。
        if (SDL_Texture* ic = ItemIcon(iid))
        {
            SDL_Rect ib = { row.x + 2, row.y + 1, 48, 48 };
            SDL_RenderCopy(r, ic, nullptr, &ib);
        }

        Text(r, nm, row.x + 56, row.y + 16, SDL_Color{ 235, 225, 190, 255 });

        char b[48];
        if (kind == 1)      snprintf(b, sizeof(b), "气血 +%d", val);
        else if (kind == 2) snprintf(b, sizeof(b), "魔法 +%d", val);
        else                snprintf(b, sizeof(b), "id %d", iid);
        Text(r, b, row.x + 160, row.y + 17,
             (kind == 2) ? SDL_Color{ 120, 170, 235, 255 } : SDL_Color{ 150, 220, 150, 255 });

        char n[24];
        snprintf(n, sizeof(n), "x%d", cnt);
        Text(r, n, row.x + row.w - 44, row.y + 17, SDL_Color{ 235, 205, 120, 255 });
    }

    SDL_SetRenderDrawColor(r, 60, 52, 40, 255);
    SDL_Rect pr = { sprev_.x, sprev_.y, sprev_.w, sprev_.h };
    SDL_Rect nx = { snext_.x, snext_.y, snext_.w, snext_.h };
    SDL_RenderFillRect(r, &pr);
    SDL_RenderFillRect(r, &nx);
    Text(r, "上一页", sprev_.x + 8, sprev_.y + 1, page_ > 0 ? SDL_Color{ 230, 210, 150, 255 } : SDL_Color{ 110, 110, 110, 255 });
    Text(r, "下一页", snext_.x + 8, snext_.y + 1, (page_ + 1 < pages) ? SDL_Color{ 230, 210, 150, 255 } : SDL_Color{ 110, 110, 110, 255 });
}

void BattleMenu::DrawSummonList(SDL_Renderer* r)
{
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_Rect bg = { slx_, sly_, slw_, slh_ };
    SDL_SetRenderDrawColor(r, 20, 22, 28, 232);
    SDL_RenderFillRect(r, &bg);
    SDL_SetRenderDrawColor(r, 190, 160, 90, 255);
    SDL_RenderDrawRect(r, &bg);

    int pages = (ListCount() + RowsPerPage() - 1) / RowsPerPage();
    if (pages < 1) pages = 1;
    char hdr[96];
    snprintf(hdr, sizeof(hdr), "召唤兽 %d/%d 页  共%d只（备用）", page_ + 1, pages, (int)summonNames_.size());
    Text(r, hdr, slx_ + 10, sly_ + 8, SDL_Color{ 235, 205, 120, 255 });

    if (summonNames_.empty()) {
        Text(r, "没有备用召唤兽", slx_ + 12, sly_ + 40, SDL_Color{ 200, 120, 110, 255 });
        return;
    }

    int start = page_ * RowsPerPage();
    for (int i = 0; i < srowCount_; ++i) {
        const BRect& row = srow_[i];
        int idx = start + i;
        if (idx >= (int)summonNames_.size()) break;
        bool hoverRow = (mx_ >= row.x && mx_ < row.x + row.w && my_ >= row.y && my_ < row.y + row.h);
        SDL_SetRenderDrawColor(r, hoverRow ? 78 : 40, hoverRow ? 72 : 44, 34, 255);
        SDL_Rect rowBg = { row.x, row.y, row.w, row.h };
        SDL_RenderFillRect(r, &rowBg);
        Text(r, summonNames_[idx].c_str(), row.x + 8, row.y + 3, SDL_Color{ 235, 225, 190, 255 });
    }

    SDL_SetRenderDrawColor(r, 60, 52, 40, 255);
    SDL_Rect pr = { sprev_.x, sprev_.y, sprev_.w, sprev_.h };
    SDL_Rect nx = { snext_.x, snext_.y, snext_.w, snext_.h };
    SDL_RenderFillRect(r, &pr);
    SDL_RenderFillRect(r, &nx);
    Text(r, "上一页", sprev_.x + 8, sprev_.y + 1, page_ > 0 ? SDL_Color{ 230, 210, 150, 255 } : SDL_Color{ 110, 110, 110, 255 });
    Text(r, "下一页", snext_.x + 8, snext_.y + 1, (page_ + 1 < pages) ? SDL_Color{ 230, 210, 150, 255 } : SDL_Color{ 110, 110, 110, 255 });
}

void BattleMenu::DrawHints(SDL_Renderer* r)
{
    // 操作提示默认不显示（lua 原版战斗界面没有这行字），需要调试时用 GDXY2_HINTS=1 打开
    if (!getenv("GDXY2_HINTS")) return;
    Text(r, "左键点敌人=打它   Alt+A=随机物理   Alt+S=法术", px_ - 330, py_ + ph_ + 6,
         SDL_Color{ 230, 230, 230, 255 });
}

void BattleMenu::Draw(SDL_Renderer* r, bool menuOpen, float left, const std::vector<Unit>* units)
{
    if (!r) return;
    if (!LoadAll()) return;

    // BUFF 图标栏（内丹特效）：与菜单开没开无关，战斗全程都要挂在单位身上
    DrawBuffIcons(r);

    if (menuOpen) {
        if (st_ == S_None) st_ = S_Menu;
        Layout();
    }
    if (st_ == S_None && toastTtl_ <= 0.0f) { DrawHints(r); return; }

    if (menuOpen) {
        DrawPanel(r);
        DrawCountdown(r, left);
        DrawHints(r);
    }

    if (st_ == S_Target || st_ == S_Menu) DrawTargets(r, units);
    // 法术窗不在这里画：它必须压在左下角聊天框（信息面板）之上，
    // 由主循环在 RenderHUD（聊天框）之后调 DrawSpellLayer
    if (st_ == S_Item)  DrawItemList(r);
    if (st_ == S_Summon) DrawSummonList(r);

    if (toastTtl_ > 0.0f && !toast_.empty()) {
        int w = 1366;
        SDL_GetRendererOutputSize(r, &w, NULL);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        int tw = (int)toast_.size() * 14 + 24;
        SDL_Rect bg = { w / 2 - tw / 2, 120, tw, 28 };
        SDL_SetRenderDrawColor(r, 0, 0, 0, 190);
        SDL_RenderFillRect(r, &bg);
        SDL_SetRenderDrawColor(r, 200, 180, 90, 255);
        SDL_RenderDrawRect(r, &bg);
        Text(r, toast_.c_str(), w / 2, 126, SDL_Color{ 245, 235, 190, 255 }, true);
    }

    // 光标由主循环统一在帧末画（lua 鼠标层 是最顶层，
    // 要压在聊天栏/窗口/输入框之上），这里不再画
}

// 法术窗单独一层：主循环在 RenderHUD（左下角聊天框）之后调用，
// 保证窗口与两个悬停浮窗都压在信息面板之上（lua 里 法术界面 是后创建的窗口）
void BattleMenu::DrawSpellLayer(SDL_Renderer* r, const std::vector<Unit>* units)
{
    if (!r || st_ != S_Skill) return;
    if (!LoadAll()) return;
    if (spellNeedBuild_) BuildSpellWindow(units);    // 打开/技能变化后重建内容
    DrawSpellWindow(r);
    DrawSpellTips(r);                                // 技能提示 / 坐标提示
}
