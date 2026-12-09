#include "AttrWindow.h"
#include "core/DatabaseInit.hpp"
#include "utils.hpp"
#include "Image.h"
#include "ImageRenderer.h"
#include "TextRender.h"
#include "ui/NoticeWindow.h"

#include <stdio.h>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>

// ============================================================================
//  AttrWindow.cpp -- 属性窗口
//
//  素材：与 lua 完全同一套（背景/头像/头像框都从解包 data 目录取）
//  坐标：直接采用 lua 人物\属性.lua 里的文本控件坐标 (x, y, 宽, 高)
// ============================================================================

namespace
{

enum Row
{
    RowName = 0, RowTitle, RowRace, RowGang,
    RowRole, RowLevel, RowShengWang, RowZhanJi,
    RowHp, RowMp, RowAtk, RowSpd, RowExp,
    RowGenGu, RowLingXing, RowLiLiang, RowMinJie, RowQianLi,
    RowCount
};

struct RowDef
{
    int x, y, w, h;
    int size;        // 字号
    bool bold;
};

// lua 原坐标（337x450），背景美术里已画好标签，这里只画数值
const RowDef kRows[RowCount] =
{
    { 218,  37,  95, 17, 15, false },   // 名称   （lua: F14 置大小(15)）
    { 218,  67,  95, 17, 15, false },   // 称谓
    { 218,  96,  95, 17, 15, false },   // 种族
    { 218, 124,  95, 17, 15, false },   // 帮派
    {  58, 150,  60, 17, 16, true  },   // 角色
    {  69, 180,  58, 17, 16, true  },   // 等级
    { 218, 151,  95, 17, 16, true  },   // 声望
    { 218, 179,  95, 17, 16, true  },   // 战绩
    {  61, 216, 124, 17, 16, true  },   // 气血
    {  61, 245, 124, 17, 16, true  },   // 魔法
    {  61, 274, 124, 17, 16, true  },   // 攻击
    {  61, 304, 124, 17, 16, true  },   // 速度
    {  61, 334, 124, 17, 16, true  },   // 经验
    { 252, 216,  60, 17, 16, true  },   // 根骨
    { 252, 245,  60, 17, 16, true  },   // 灵性
    { 252, 274,  60, 17, 16, true  },   // 力量
    { 252, 303,  60, 17, 16, true  },   // 敏捷
    { 292, 334,  42, 17, 16, true  }    // 潜力
};

const int kRootY[4] = { 216, 245, 274, 303 };   // lua: 225-9+i*29-29

std::string Num(long long v)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

std::string RaceName(int raceId)
{
    switch (raceId)
    {
    case 1: return "人";
    case 2: return "魔";
    case 3: return "仙";
    case 4: return "鬼";
    default: return "未知";
    }
}

bool ReadLoose(const char* relPath, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(relPath).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

bool EndsWith(const std::string& s, const char* suffix)
{
    size_t n = strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

} // namespace


AttrWindow::AttrWindow()
    : attrType(AttrType::HERO)
    , role_(nullptr)
    , bgImg_(nullptr)
    , bgW_(0)
    , bgH_(0)
    , faceId_(-1)
    , face_(nullptr)
{
    add_[0] = add_[1] = add_[2] = add_[3] = 0;
}

AttrWindow::~AttrWindow()
{
    if (face_) { face_->Release(); face_ = nullptr; }
    if (bgImg_) { bgImg_->Release(); bgImg_ = nullptr; }
}

bool AttrWindow::LoadBackground()
{
    // ① lua 原始素材（解包目录）
    const char* rel = (attrType == AttrType::HERO)
                    ? "gires2/0xA16FD45C.tcp"
                    : "gires2/0x4924E353.tga";

    std::vector<uint8_t> bytes;
    if (ReadLoose(rel, bytes))
    {
        if (EndsWith(rel, ".tcp"))
        {
            if (bgWas.LoadFromMemory(renderer, bytes.data(), bytes.size()))
            {
                bgW_ = bgWas.GetWidth();
                bgH_ = bgWas.GetHeight();
            }
        }
        else
        {
            bgImg_ = Image::CreateFromFile(ResDataPathGbk(rel).c_str());
            if (bgImg_)
            {
                bgW_ = bgImg_->GetWidth();
                bgH_ = bgImg_->GetHeight();
            }
        }
    }

    if (bgW_ > 0 && bgH_ > 0) return true;

    // ② 兜底：工程自带 assets\*.was
    const std::string fallback = (attrType == AttrType::HERO)
                               ? ResFindPath("22781065.was")
                               : ResFindPath("0F702E16.was");
    if (bgWas.Load(renderer, fallback.c_str()))
    {
        bgW_ = bgWas.GetWidth();
        bgH_ = bgWas.GetHeight();
        fprintf(stderr, "[AttrWindow] lua 背景缺失，退回 %s\n", fallback.c_str());
        return bgW_ > 0;
    }

    fprintf(stderr, "[AttrWindow] 背景加载失败: %s\n", rel);
    return false;
}

void AttrWindow::LoadDecor()
{
    std::vector<uint8_t> bytes;
    if (ReadLoose("gires4/经典红木/元件按钮/头像框花.tcp", bytes))
        faceFrame_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    // lua：创建加按钮用「微调右.tcp」、创建减按钮用「微调左.tcp」（11x15，3 帧）
    bytes.clear();
    if (ReadLoose("gires4/经典红木/元件按钮/微调右.tcp", bytes))
        addSprite_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    bytes.clear();
    if (ReadLoose("gires4/经典红木/元件按钮/微调左.tcp", bytes))
        subSprite_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    // lua 人物属性窗底部 6 个「红木中按钮」统一用 按钮.tcp（85x24，3 帧）
    bytes.clear();
    if (ReadLoose("gires4/经典红木/元件按钮/按钮.tcp", bytes))
    {
        if (!redButtonSprite_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
            fprintf(stderr, "[AttrWindow] 红木中按钮 sprite 加载失败\n");
    }
}

bool AttrWindow::Init(SDL_Renderer* r, AttrType type, int posX, int posY)
{
    renderer = r;
    attrType = type;
    windowX = posX;
    windowY = posY;

    if (!LoadBackground())
        return false;

    // lua 界面\自定义.lua:1244 创建关闭按钮：
    //   gires4/经典红木/窗口底图/关闭按钮.tcp，帧1正常 / 帧2按下 / 帧3经过。
    closeBtn = std::make_unique<WasButton>(renderer,
        ResDataPathGbk("gires4/经典红木/窗口底图/关闭按钮.tcp").c_str());

    LoadDecor();
    BuildButtons();
    LayoutButtons();
    SetupCallbacks();
    RefreshFace();
    Open();
    SyncGuard(true);      // 打开即建立可信基线（之后显示值一律走 guard）
    return true;
}

void AttrWindow::BuildButtons()
{
    addBtn.clear();
    subBtn.clear();

    const bool hasPlus  = addSprite_.GetWidth()  > 0;
    const bool hasMinus = subSprite_.GetWidth()  > 0;

    for (int i = 0; i < 4; ++i)
    {
        addBtn.push_back(std::make_unique<WasButton>());
        subBtn.push_back(std::make_unique<WasButton>());

        if (hasPlus)  addBtn[i]->InitFromSprite(renderer, &addSprite_);   // 11x15 原生尺寸
        else          { addBtn[i]->Init(renderer, ResFindPath("2BD1DEF7.was").c_str()); addBtn[i]->SetSize(14, 14); }

        if (hasMinus) subBtn[i]->InitFromSprite(renderer, &subSprite_);
        else          { subBtn[i]->Init(renderer, ResFindPath("2BD1DEF7.was").c_str()); subBtn[i]->SetSize(14, 14); }
    }

    for (int i = 0; i < 4; ++i)
    {
        // 按下立刻加/减 1；按住后由 OnHold 每 ~120ms 继续加/减。
        // 原来只挂 OnClick，鼠标按住不会连点，点四维很累。
        addBtn[i]->OnPress = [this, i]() {
            addHoldTick_[i] = 0;
            ApplyAdd(i, +1);
        };
        addBtn[i]->OnHold = [this, i]() {
            addHoldTick_[i] += 50;
            if (addHoldTick_[i] < 120) return;
            addHoldTick_[i] = 0;
            ApplyAdd(i, +1);
        };
        addBtn[i]->OnRelease = [this, i]() {
            addHoldTick_[i] = 0;
        };

        subBtn[i]->OnPress = [this, i]() {
            subHoldTick_[i] = 0;
            ApplyAdd(i, -1);
        };
        subBtn[i]->OnHold = [this, i]() {
            subHoldTick_[i] += 50;
            if (subHoldTick_[i] < 120) return;
            subHoldTick_[i] = 0;
            ApplyAdd(i, -1);
        };
        subBtn[i]->OnRelease = [this, i]() {
            subHoldTick_[i] = 0;
        };
    }

    // lua 人物属性窗口底部 6 个红木中按钮：
    //   七十二变 / 技能查看 / 抗性 / 更改称谓 / 更改属性 / 作坊
    // 原「保存 / +10万经验 / +等级 / +转生」已迁到 F12 GM 管理面板。
    luaBtn.clear();
    if (attrType == AttrType::HERO)
    {
        for (int i = 0; i < 6; ++i)
        {
            luaBtn.push_back(std::make_unique<WasButton>());
            if (redButtonSprite_.GetWidth() > 0)
                luaBtn[i]->InitFromSprite(renderer, &redButtonSprite_);
            else
                luaBtn[i]->Init(renderer,
                    ResDataPathGbk("gires4/经典红木/元件按钮/按钮.tcp").c_str());
        }

        luaBtn[0]->OnClick = [this]() {
            if (OnOpenTransform) OnOpenTransform();
            else Log("[ATTR] 七十二变 窗口未实现\n");
        };
        luaBtn[1]->OnClick = [this]() {
            if (OnOpenSkill) OnOpenSkill();
            else Log("[ATTR] 技能窗口未实现\n");
        };
        luaBtn[2]->OnClick = [this]() {
            if (OnOpenResist) OnOpenResist();
            else Log("[ATTR] 人物抗性 窗口未实现\n");
        };
        luaBtn[3]->OnClick = [this]() {
            if (OnOpenTitle) OnOpenTitle();
            else Log("[ATTR] 人物称谓 窗口未实现\n");
        };
        luaBtn[4]->OnClick = [this]() {
            // lua：更改属性 = 把加点通过 角色_人物加点 落库并刷新属性
            TriggerSavePoints();
        };
        luaBtn[5]->OnClick = [this]() {
            if (OnOpenWorkshop) OnOpenWorkshop();
            else Log("[ATTR] 作坊窗口未实现\n");
        };
    }
}

void AttrWindow::LayoutButtons()
{
    // lua：减少属性 x=287、增加属性 x=299，与四维行同 y
    if (closeBtn) closeBtn->SetPosition(windowX + bgW_ - 32, windowY + 6);

    for (int i = 0; i < 4; ++i)
    {
        if (i < (int)subBtn.size())
            subBtn[i]->SetPosition(windowX + 287, windowY + kRootY[i] + 1);
        if (i < (int)addBtn.size())
            addBtn[i]->SetPosition(windowX + 299, windowY + kRootY[i] + 1);
    }

    // lua 人物属性窗口底部 6 个红木中按钮：宽 86，两排
    //   上排 y=365：x=30 七十二变 / 130 技能查看 / 230 抗性
    //   下排 y=399：x=30 更改称谓 / 130 更改属性 / 230 作坊
    static const int kLuaX[6] = { 30, 130, 230, 30, 130, 230 };
    static const int kLuaY[6] = { 365, 365, 365, 399, 399, 399 };
    for (int i = 0; i < (int)luaBtn.size() && i < 6; ++i)
    {
        if (luaBtn[i])
            luaBtn[i]->SetBounds(windowX + kLuaX[i], windowY + kLuaY[i], 86, 24);
    }
}

void AttrWindow::DrawButtonLabels()
{
    static const char* kLuaLabels[6] = {
        "七十二变", "技能查看", "抗  性", "更改称谓", "更改属性", "作  坊"
    };

    // lua 创建红木中按钮：F14 / 15px / 粗体 / RGB(187,165,75)
    TextStyle st;
    st.size   = 15;
    st.bold   = true;
    st.align  = TextAlign::Center;
    st.color  = SDL_Color{ 187, 165, 75, 255 };
    st.shadow = false;

    for (int i = 0; i < (int)luaBtn.size() && i < 6; ++i)
    {
        if (!luaBtn[i]) continue;
        const SDL_Rect& r = luaBtn[i]->GetRect();
        TextRender::Get().DrawIn(kLuaLabels[i], r, st);
    }

    // 提示统一走屏幕中央公共提示框（lua 窗口层:提示窗口），面板上不再画底部小字
}

void AttrWindow::SetGrowthCallbacks(std::function<bool()> onSave,
                                    std::function<bool()> onAddExp,
                                    std::function<bool()> onAddLevel,
                                    std::function<bool()> onReincarn)
{
    OnSavePoints = std::move(onSave);
    OnAddExp     = std::move(onAddExp);
    OnAddLevel   = std::move(onAddLevel);
    OnReincarn   = std::move(onReincarn);
}

void AttrWindow::SetWindowCallbacks(std::function<void()> onTransform,
                                    std::function<void()> onSkill,
                                    std::function<void()> onResist,
                                    std::function<void()> onTitle,
                                    std::function<void()> onWorkshop)
{
    OnOpenTransform = std::move(onTransform);
    OnOpenSkill     = std::move(onSkill);
    OnOpenResist    = std::move(onResist);
    OnOpenTitle     = std::move(onTitle);
    OnOpenWorkshop  = std::move(onWorkshop);
}

bool AttrWindow::TriggerSavePoints()
{
    if (attrType != AttrType::HERO || !OnSavePoints) return false;
    const bool ok = OnSavePoints();
    if (ok) { ClearAdds(); UpdateButtons(); SyncGuard(false); }
    if (role_ && role_->HasData())
    {
        Log("[ATTR] 保存后显示 四维=%lld/%lld/%lld/%lld 潜力=%lld 本地加点=%d/%d/%d/%d ok=%d\n",
            GNum("根骨"), GNum("灵性"),
            GNum("力量"), GNum("敏捷"), GNum("潜力"),
            add_[0], add_[1], add_[2], add_[3], ok ? 1 : 0);
    }
    return ok;
}

bool AttrWindow::TriggerAddExp()
{
    if (attrType != AttrType::HERO || !OnAddExp) return false;
    const bool ok = OnAddExp();
    UpdateButtons();
    if (ok) SyncGuard(false);
    return ok;
}

bool AttrWindow::TriggerAddLevel()
{
    if (attrType != AttrType::HERO || !OnAddLevel) return false;
    const bool ok = OnAddLevel();
    UpdateButtons();
    if (ok) SyncGuard(false);
    return ok;
}

bool AttrWindow::TriggerReincarn()
{
    if (attrType != AttrType::HERO || !OnReincarn) return false;
    const bool ok = OnReincarn();
    UpdateButtons();
    if (ok) SyncGuard(false);
    return ok;
}

void AttrWindow::ClearAdds()
{
    add_[0] = add_[1] = add_[2] = add_[3] = 0;
}

void AttrWindow::ShowToast(const std::string& text, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (text.empty()) return;
    NoticeWindow::Get().Add(text);
}

// ============================================================================
//  防 CE 改数值
//
//  CE 的常见打法（本窗口都堵住了）：
//   ① 扫数值锁定：窗口里根本没有 1234 这种明文，也没有固定地址 ——
//      数值存在 ValueGuard 里，3 份随机布局副本，存的是 (v^key, MAC)，
//      每帧换 key 整体重编码，上一帧扫到的字节这一帧就废了。
//   ② 直接改缓存：改动会让 MAC 对不上，下一帧 Poll/Get 用多数票修回去。
//   ③ 改数据源（RoleInfo / LuaValue 表里的数）：取数入口 GNum() 会做跳变预算，
//      超预算的候选值直接丢弃 —— 显示沿用上一帧的可信值，改了也看不见。
// ============================================================================

const char* AttrWindow::GuardKeyName(int id)
{
    switch (id)
    {
    case GF_Level:     return "等级";
    case GF_ShengWang: return "声望";
    case GF_ZhanJi:    return "战绩";
    case GF_Hp:        return "气血";
    case GF_HpMax:     return "最大气血";
    case GF_Mp:        return "魔法";
    case GF_MpMax:     return "最大魔法";
    case GF_Atk:       return "攻击";
    case GF_Spd:       return "速度";
    case GF_Exp:       return "经验";
    case GF_ExpMax:    return "最大经验";
    case GF_GenGu:     return "根骨";
    case GF_LingXing:  return "灵性";
    case GF_LiLiang:   return "力量";
    case GF_MinJie:    return "敏捷";
    case GF_QianLi:    return "潜力";
    default:           return "";
    }
}

void AttrWindow::InitGuard() const
{
    if (guardInit_) return;
    guard_.Init((size_t)GF_Count);
    guardInit_ = guard_.Ready();
}

void AttrWindow::SyncGuard(bool initial) const
{
    if (!guardInit_) InitGuard();
    if (!guardInit_ || !role_ || !role_->HasData()) return;

    // 首次建立基线直接写入；之后（切角色/加点保存/升级/加经验）只接受"像样"的
    // 变化，免得 CE 先把数据源改成天文数字、玩家点一下正常按钮就被顺手采信。
    static const long long kTrustedJump = 1000000LL;        // 单次重取允许的最大涨落
    static const long long kSanity      = 1000000000000LL;  // 1e12，超了直接不认

    for (int id = 0; id < GF_Count; ++id)
    {
        const long long v = role_->DataNum(GuardKeyName(id));
        if (v > kSanity || v < -kSanity) continue;
        if (initial) guard_.Set((size_t)id, v);
        else         guard_.Clamp((size_t)id, v, kTrustedJump, kTrustedJump);
    }
}

long long AttrWindow::GNum(const char* key) const
{
    if (!role_) return 0;

    const long long raw = role_->DataNum(key);      // 数据源（可能已被 CE 改过）

    if (!guardInit_)
    {
        InitGuard();
        SyncGuard(true);
    }
    if (!guardInit_) return raw;

    int id = -1;
    for (int i = 0; i < GF_Count; ++i)
        if (strcmp(GuardKeyName(i), key) == 0) { id = i; break; }
    if (id < 0) return raw;                         // 未纳管（头像/外形/种族…）透传

    long long up = 0, down = 0;
    if (id == GF_Hp || id == GF_Mp || id == GF_Exp)
    {
        // 会自然变化的量：一帧最多允许一整个上限的涨落（满血/清空/升级都够用），
        // 凭空 +99999999 这种一定超预算 -> 丢弃，显示仍是上一帧的可信值。
        const int maxId = (id == GF_Hp) ? GF_HpMax
                        : (id == GF_Mp) ? GF_MpMax : GF_ExpMax;
        up = down = guard_.Get((size_t)maxId);
        if (up == ValueGuard::kInvalid || up <= 0 || up > 1000000000LL)
            up = 1000000000LL;
    }

    return guard_.Clamp((size_t)id, raw, up, down);
}

void AttrWindow::SanitizeAdds()
{
    if (attrType != AttrType::HERO || !role_ || !role_->HasData())
    {
        add_[0] = add_[1] = add_[2] = add_[3] = 0;
        return;
    }

    long long pot = GNum("潜力");       // 上限本身也经 guard，CE 改不动
    if (pot < 0) pot = 0;

    long long sum = 0;
    for (int i = 0; i < 4; ++i)
    {
        long long v = add_[i];
        if (v < 0) v = 0;
        if (v > 1000000) v = 1000000;
        const long long room = pot - sum;
        if (v > room) v = room;         // CE 把本地加点改成 9999 -> 立刻压回潜力上限
        add_[i] = (int)v;
        sum += v;
    }
}

void AttrWindow::SetupCallbacks()
{
    if (closeBtn) closeBtn->OnClick = [this]() { Close(); };
    UpdateButtons();
}

bool AttrWindow::IsDragArea(int mx,int my) const
{
    if (!IsInWindow(mx,my))
        return false;

    if (closeBtn && closeBtn->IsHovered())
        return false;

    for (auto& b : addBtn) if (b && b->IsHovered()) return false;
    for (auto& b : subBtn) if (b && b->IsHovered()) return false;
    for (auto& b : luaBtn) if (b && b->IsHovered()) return false;

    return true;
}

void AttrWindow::OnMove()
{
    LayoutButtons();
}

bool AttrWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + bgW_ &&
           my >= windowY && my < windowY + bgH_;
}

void AttrWindow::SetRole(const RoleInfo* r)
{
    role_ = r;
    RefreshFace();
    UpdateButtons();
    SyncGuard(true);        // 换角色 = 我们自己的可信事件，重取基线
}

long long AttrWindow::PotentialLeft() const
{
    if (!role_ || !role_->HasData()) return 0;
    long long left = GNum("潜力");
    for (int i = 0; i < 4; ++i) left -= add_[i];
    return left < 0 ? 0 : left;
}

int AttrWindow::AddPoints(int idx) const
{
    if (idx < 0 || idx > 3) return 0;
    return add_[idx];
}

void AttrWindow::ApplyAdd(int idx, int delta)
{
    if (attrType != AttrType::HERO || !role_ || !role_->HasData()) return;
    if (idx < 0 || idx > 3) return;

    if (delta > 0 && PotentialLeft() <= 0) return;
    if (delta < 0 && add_[idx] <= 0) return;

    add_[idx] += delta;
    UpdateButtons();
}

void AttrWindow::UpdateButtons()
{
    long long left = PotentialLeft();
    for (int i = 0; i < 4; ++i)
    {
        if (i < (int)addBtn.size())
            addBtn[i]->SetEnabled(attrType == AttrType::HERO && left > 0);
        if (i < (int)subBtn.size())
            subBtn[i]->SetEnabled(attrType == AttrType::HERO && add_[i] > 0);
    }

    const bool hasRole = (attrType == AttrType::HERO && role_ && role_->HasData());
    for (auto& b : luaBtn) if (b) b->SetEnabled(hasRole);
}

void AttrWindow::RefreshFace()
{
    int id = 0;
    if (role_ && role_->HasData())
    {
        id = (int)GNum("头像");
        if (id <= 0) id = (int)GNum("外形");
    }
    if (id == faceId_) return;

    if (face_) { face_->Release(); face_ = nullptr; }

    // 还没 Init（renderer 为空）时不记 faceId_，等 Init 里的 RefreshFace 再来一次
    if (id <= 0 || !renderer) { faceId_ = -1; return; }

    faceId_ = id;

    char p[96];
    snprintf(p, sizeof(p), "photo/facelarge/%d.tga", id);
    face_ = Image::CreateFromFile(ResDataPathGbk(p).c_str());
    if (!face_)
        fprintf(stderr, "[AttrWindow] 头像缺失: %s\n", p);
}

std::string AttrWindow::ValueOf(int row) const
{
    if (attrType != AttrType::HERO || !role_) return "-";
    if (!role_->HasData() && row != RowName && row != RowLevel) return "-";

    switch (row)
    {
    case RowName:  return role_->DBStr("名称");
    case RowTitle: return role_->DataStr("称谓");
    case RowRace:  return RaceName((int)GNum("种族"));
    case RowGang:  return "无";
    case RowRole:  return role_->DBStr("名称");
    case RowLevel:
    {
        long long lv = GNum("等级");
        if (lv <= 0) lv = role_->DBNum("等级");
        return Num(lv);
    }
    case RowShengWang: return Num(GNum("声望"));
    case RowZhanJi:    return Num(GNum("战绩"));
    case RowHp:
        return Num(GNum("气血")) + "/" + Num(GNum("最大气血"));
    case RowMp:
        return Num(GNum("魔法")) + "/" + Num(GNum("最大魔法"));
    case RowAtk: return Num(GNum("攻击"));
    case RowSpd: return Num(GNum("速度"));
    case RowExp:
        return Num(GNum("经验")) + "/" + Num(GNum("最大经验"));
    case RowGenGu:
    case RowLingXing:
    case RowLiLiang:
    case RowMinJie:
    {
        int idx = row - RowGenGu;
        long long base = GNum(idx == 0 ? "根骨" : idx == 1 ? "灵性"
                                  : idx == 2 ? "力量" : "敏捷");
        std::string s = Num(base + add_[idx]);
        if (add_[idx] > 0) s = "#G" + s;      // 加点后标绿（lua 用 #G）
        return s;
    }
    case RowQianLi:
        return Num(PotentialLeft());
    default:
        return "-";
    }
}

void AttrWindow::DrawTexts()
{
    // 没有角色数据时不要静默画一张空背景（曾经 roleId=0 就是这么"看起来坏了"），
    // 人物页给一句红色提示，宠物页本来就没有数据源，保持原样。
    if (attrType == AttrType::HERO && (!role_ || !role_->HasData()))
    {
        TextStyle st;
        st.size  = 16;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 255, 110, 110, 255 };
        SDL_Rect box = { windowX + 40, windowY + 200, bgW_ - 80, 22 };
        TextRender::Get().DrawIn(role_ ? "角色数据为空（数据 blob 未解析）" : "未读到角色数据（roleId=0）", box, st);
    }

    if (attrType != AttrType::HERO || !role_) return;

    for (int i = 0; i < RowCount; ++i)
    {
        const RowDef& d = kRows[i];
        if (d.w <= 0) continue;

        std::string v = ValueOf(i);
        if (v.empty()) continue;

        TextStyle st;
        st.size   = d.size;
        st.bold   = d.bold;
        st.align  = TextAlign::Left;          // lua 文本控件是左对齐
        st.color  = SDL_Color{ 245, 235, 205, 255 };
        st.shadow = true;

        SDL_Rect box = { windowX + d.x, windowY + d.y, d.w, d.h };
        TextRender::Get().DrawIn(v, box, st);
    }
}

bool AttrWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);

    if (!IsOpen())
        return consumed;

    if (!IsActive())
        return consumed;

    if (closeBtn)
        consumed |= closeBtn->HandleEvent(e);

    for (auto& b : addBtn) if (b) consumed |= b->HandleEvent(e);
    for (auto& b : subBtn) if (b) consumed |= b->HandleEvent(e);
    for (auto& b : luaBtn) if (b) consumed |= b->HandleEvent(e);

    return consumed;
}

void AttrWindow::Update()
{
    if (!isOpen || !renderer) return;

    // ① guard 每帧换 key 整体重编码 + MAC 校验：
    //    CE 上一帧扫到的字节，这一帧已经全废；副本被改过的用多数票修回去。
    if (guardInit_)
    {
        guard_.Poll();
        const uint64_t hits = guard_.TamperHits();
        // 日志限流：CE 锁着数值时每帧都会命中，别每帧刷一行。
        // 每累计 200 次或每过 1 秒报一次，够定位，又不至于把日志冲爆。
        const uint32_t now = SDL_GetTicks();
        if (hits > tamperShown_ &&
            (hits - tamperShown_ >= 200 || now - tamperLogTick_ > 1000))
        {
            tamperShown_ = hits;
            tamperLogTick_ = now;
            Log("[SECURITY] 属性窗口：拦截外部改数值 %llu 次（已回滚显示值）\n",
                (unsigned long long)hits);
        }
    }

    // ② 本地加点缓冲每帧自检：CE 改成 9999 也立刻压回潜力上限
    SanitizeAdds();

    // 按钮的 OnHold 只在 Update() 里触发（+等级 按住连升靠这个）
    if (closeBtn) closeBtn->Update();
    for (auto& b : addBtn) if (b) b->Update();
    for (auto& b : subBtn) if (b) b->Update();
    for (auto& b : luaBtn) if (b) b->Update();
}

void AttrWindow::Render()
{
    if (!isOpen || !renderer) return;

    SanitizeAdds();       // 画之前再压一次，改完立刻画也来不及

    // ① 背景（.tcp 精灵 / .tga 位图）
    if (bgW_ > 0 && bgWas.GetWidth() > 0)
        bgWas.Render(renderer, windowX, windowY);
    else if (bgImg_)
        ImageRenderer::Draw(renderer, bgImg_, (float)windowX, (float)windowY, 1.0f, 0);

    // ② 头像 @ (46,39) 原生尺寸 75x100（lua 原坐标）
    if (face_)
        ImageRenderer::Draw(renderer, face_,
                            (float)(windowX + 46), (float)(windowY + 39), 1.0f, 0);

    // ③ 头像框花 @ (43,35) 80x107，盖在头像上
    if (faceFrame_.GetWidth() > 0)
        faceFrame_.Render(renderer, windowX + 43, windowY + 35);

    // ④ 数值
    DrawTexts();

    // ⑤ 按钮
    if (closeBtn) closeBtn->Render();
    for (auto& b : subBtn) if (b) b->Render();
    for (auto& b : addBtn) if (b) b->Render();
    for (auto& b : luaBtn) if (b) b->Render();
    DrawButtonLabels();
}
