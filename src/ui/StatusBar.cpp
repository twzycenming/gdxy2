#include "StatusBar.h"
#include "InputScale.h"
#include "MobileSafeArea.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/SummonStore.hpp"
#include "core/TaskBuff.hpp"
#include "core/utils.hpp"
#include "res/Image.h"
#include "res/ImageRenderer.h"
#include "ui/RichText.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"

namespace
{
bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// lua 进度控件（ggelua\GUI\进度.lua:34）：
//   精灵:置区域(0, 0, floor(位置/最大值 * 控件宽度), 控件高度)
// 精灵按控件宽度/高度从左上角裁，不是居中——素材比控件大时只露左上角那一块。
void DrawProgressSprite(SDL_Renderer* r, Was& bar, int x, int y, int w, int h, double ratio)
{
    const WasFrame* f = bar.GetFrame(0);
    if (!f || !f->tex || w <= 0 || h <= 0) return;

    ratio = std::max(0.0, std::min(1.0, ratio));
    const int cw = (int)std::floor((double)w * ratio);
    if (cw <= 0) return;

    SDL_Rect clip{ x, y, cw, h };
    SDL_RenderSetClipRect(r, &clip);
    SDL_Rect dst{ x, y, f->width, f->height };
    UiDraw::Blit(r, f->tex, nullptr, &dst);
    SDL_RenderSetClipRect(r, nullptr);
}
// lua 状态栏 BUFF网格:置数据：优先取任务「图标」，否则按名称查物品库；
// 双倍时间与两种驯养在 lua 里有单独的图标 id，这里逐项保持同源。
int BuffIconId(const std::string& name)
{
    if (name == "双倍时间" || name == "五倍时间") return 3609;
    if (name == "驯养坐骑") return 22147;
    if (name == "驯养召唤兽") return 25385;
    if (name == "祝福券") return 7242;   // 物品库原名是「祝福劵」

    if (const ItemDef* item = ItemByName(name.c_str())) return item->id;
    return 0;
}
} // namespace

StatusBar::StatusBar() = default;

StatusBar::~StatusBar()
{
    if (heroFace_) { heroFace_->Release(); heroFace_ = nullptr; }
    for (auto& kv : buffIcons_)
        if (kv.second) kv.second->Release();
    buffIcons_.clear();
}

bool StatusBar::Init(SDL_Renderer* renderer, int screenW, int screenH)
{
    r_ = renderer;
    screenW_ = screenW;
    screenH_ = screenH;

    LoadRes("gires4/经典红木/其他/血条栏/头像框.tcp", avatarFrame_, "头像框");
    LoadRes("gires4/经典红木/其他/血条栏/人面板.tcp", personPanel_, "人面板");
    LoadRes("gires4/经典红木/其他/血条栏/兽面板.tcp", summonPanel_, "兽面板");
    LoadRes("gires4/经典红木/其他/血条栏/人经验.tcp", heroExp_, "人经验");
    LoadRes("gires2/0xE8847FA1.tcp", heroHp_, "人红条");
    LoadRes("gires4/经典红木/其他/血条栏/人法.tcp", heroMp_, "人法");
    LoadRes("gires4/经典红木/其他/血条栏/兽经验.tcp", sumExp_, "兽经验");
    LoadRes("gires4/经典红木/其他/血条栏/兽血.tcp", sumHp_, "兽血");
    LoadRes("gires4/经典红木/其他/血条栏/兽法.tcp", sumMp_, "兽法");
    LoadRes("gires/main/pet.tca", petSame_, "宠物占位");
    // lua 鼠标层:坐标提示 的底框：gires4/经典红木/元件按钮/透明框_2.tcp（按文本宽高拉伸）
    LoadRes("gires4/经典红木/元件按钮/透明框_2.tcp", tipFrame_, "提示框");
    // lua 状态栏.lua:453-457 BUFF网格 底图
    LoadRes("gires3/button/buff-di.tcp", buffBg_, "BUFF格子底图");

    resOk_ = avatarFrame_.GetFrame(0) && personPanel_.GetFrame(0) && summonPanel_.GetFrame(0);
    Log("[STATUSBAR] 初始化 头像框=%d 人面板=%d 兽面板=%d 人物头像=%d\n",
        avatarFrame_.GetFrame(0) ? 1 : 0, personPanel_.GetFrame(0) ? 1 : 0,
        summonPanel_.GetFrame(0) ? 1 : 0, 0);

    // 人物头像等 SetRole 之后再按角色「头像」列取，避免先读默认 1.tga 再换一次
    return resOk_;
}

void StatusBar::LoadRes(const char* rel, Was& out, const char* tag)
{
    std::vector<uint8_t> bytes;
    if (!ReadLooseRes(rel, bytes))
    {
        Log("[STATUSBAR] 素材缺失: %s（%s）\n", rel, tag);
        return;
    }
    if (!out.LoadFromMemory(r_, bytes.data(), bytes.size()))
        Log("[STATUSBAR] 素材解析失败: %s（%s）\n", rel, tag);
    else
    {
        const WasFrame* f = out.GetFrame(0);
        Log("[STATUSBAR] 素材 %s（%s） %dx%d\n", rel, tag, f ? f->width : -1, f ? f->height : -1);
    }
}

void StatusBar::SetRoleId(long long roleId)
{
    roleId_ = roleId;
    summonLast_ = 0;
    summon_.valid = false;
    summonFaceId_ = -1;
    buffs_.clear();
    RefreshSummon();
    RefreshBuffs();
}

void StatusBar::Update()
{
    if (roleId_ <= 0) return;
    const unsigned now = SDL_GetTicks();
    if (now - summonLast_ < 1000) return;
    summonLast_ = now;
    RefreshSummon();
    RefreshBuffs();
}

void StatusBar::RefreshSummon()
{
    StatusSummonView v;
    int dbgLevel = -1, dbgHp0 = -1;
    float dbgGrow = 0.0f;
    if (roleId_ > 0)
    {
        std::vector<SummonStore::Summon> list;
        const bool ok = SummonStore::LoadAll(roleId_, list);
        if (ok && !list.empty())
        {
            // lua 角色:取人物状态数据：只有 self.参战召唤 存在才返回召唤数据。
            //   待机后 参战召唤=nil，右上必须清空，不能再拿列表第一只冒充参战兽。
            int pick = -1;
            for (int i = 0; i < (int)list.size(); ++i)
                if (list[i].active) { pick = i; break; }

            if (pick >= 0)
            {
                const SummonStore::Summon& s = list[(size_t)pick];
                dbgLevel = s.level;
                dbgGrow = s.grow;
                dbgHp0 = s.hp0;
                v.valid = true;
                v.nid = s.nid;
                v.name = s.name.empty() ? s.originName : s.name;
                v.originShape = s.originShape;
                v.shape = s.shape;
                v.maxHp = s.maxHp;
                v.hp = (s.hp < 0) ? s.maxHp : s.hp;
                v.maxMp = s.maxMp;
                v.mp = (s.mp < 0) ? s.maxMp : s.mp;
                v.exp = s.exp;
                v.maxExp = s.maxExp;
                v.loyalty = s.loyalty;
            }
        }
        if (!summonLogged_ || (ok != summonOkLogged_))
        {
            summonLogged_ = true;
            summonOkLogged_ = ok;
            Log("[STATUSBAR] 召唤读取 rid=%lld 结果=%d 条数=%d 选中=%s 参战=%d 等级=%d 成长=%.2f 初血=%d 血=%d/%d 法=%d/%d 经验=%lld/%lld\n",
                roleId_, ok ? 1 : 0, (int)list.size(),
                v.valid ? v.name.c_str() : "(无)", v.valid ? 1 : 0,
                dbgLevel, (double)dbgGrow, dbgHp0,
                v.hp, v.maxHp, v.mp, v.maxMp, v.exp, v.maxExp);
        }
    }
    summon_ = v;

    const int id = (v.originShape > 0) ? v.originShape : v.shape;
    if (id != summonFaceId_)
    {
        summonFace_.Destroy();
        summonFaceId_ = 0;
        if (id > 0)
        {
            char rel[160];
            snprintf(rel, sizeof(rel), "gires3/button/召唤兽头像/%d.tcp", id);
            std::vector<uint8_t> bytes;
            if (ReadLooseRes(rel, bytes) && summonFace_.LoadFromMemory(r_, bytes.data(), bytes.size()))
            {
                summonFaceId_ = id;
                Log("[STATUSBAR] 召唤头像 %s\n", rel);
            }
            else
                Log("[STATUSBAR] 召唤头像缺失: %s（回落 pet.tca）\n", rel);
        }
    }
}

void StatusBar::RefreshBuffs()
{
    buffs_.clear();
    if (roleId_ <= 0) return;

    int count = 0;
    const TaskBuff::Def* defs = TaskBuff::All(&count);
    for (int i = 0; i < count; ++i)
    {
        // 移魂换魄简.lua 的「是否BUFF」在 lua 中是注释掉的，因此不进右上角网格。
        if (std::string(defs[i].name) == "移魂换魄简") continue;
        const long long left = TaskBuff::Remaining(roleId_, defs[i].name);
        if (left <= 0) continue;

        BuffView v;
        v.name = defs[i].name;
        v.iconId = BuffIconId(v.name);
        v.remain = left;
        v.detail = TaskBuff::DetailText(roleId_, v.name);
        // 两种驯养的养成数值尚未接入；不要拿 Remaining 的「有效=1 秒」
        // 冒充倒计时，先只显示它确实处于生效状态。
        if ((v.name == "驯养坐骑" || v.name == "驯养召唤兽") && left == 1)
            v.detail = "#Y" + v.name + "#r#G状态生效中";
        buffs_.push_back(v);
    }
}

SDL_Texture* StatusBar::BuffIcon(int itemId)
{
    if (itemId <= 0 || !r_) return nullptr;
    auto it = buffIcons_.find(itemId);
    if (it != buffIcons_.end())
        return it->second ? it->second->AcquireTexture(r_) : nullptr;
    if (buffIconMissing_.count(itemId)) return nullptr;

    const std::string rel = ItemIconRelPath(itemId);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        buffIconMissing_.insert(itemId);
        Log("[STATUSBAR] BUFF图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    buffIcons_[itemId] = img;
    Log("[STATUSBAR] BUFF图标 %s %dx%d\n", rel.c_str(), img->GetWidth(), img->GetHeight());
    return img->AcquireTexture(r_);
}

void StatusBar::BuffCellRect(int index, int& x, int& y) const
{
    // lua 状态栏.lua:476-505：每行 5 格，从右往左放；放满一行再向下一行。
    const int row = index / 5;
    const int colFromRight = index % 5;
    x = screenW_ - 115 + (4 - colFromRight) * 22;
    y = 50 + row * 22;
}

int StatusBar::BuffAt(int mx, int my) const
{
    for (int i = 0; i < (int)buffs_.size() && i < 25; ++i)
    {
        int x = 0, y = 0;
        BuffCellRect(i, x, y);
        if (mx >= x && mx < x + 22 && my >= y && my < y + 22) return i;
    }
    return -1;
}

void StatusBar::RefreshHeroFace()
{
    int id = 0;
    if (role_ && role_->HasData())
    {
        id = (int)role_->DataNum("头像");
        if (id <= 0) id = (int)role_->DBNum("头像");
        if (id <= 0) id = (int)role_->DataNum("外形");
        if (id <= 0) id = (int)role_->DBNum("外形");
    }
    if (id <= 0) id = 1;   // lua 人物头像:置头像(id) 里 id = id or 1
    if (id == heroFaceId_ && heroFace_) return;

    if (heroFace_) { heroFace_->Release(); heroFace_ = nullptr; }

    char rel[128];
    snprintf(rel, sizeof(rel), "photo/facesmall/%d.tga", id);
    heroFace_ = Image::CreateFromFile(ResDataPathGbk(rel).c_str());
    if (!heroFace_)
    {
        Log("[STATUSBAR] 人物头像缺失: %s\n", rel);
        heroFaceId_ = -1;
        return;
    }
    heroFaceId_ = id;
    Log("[STATUSBAR] 人物头像 %s %dx%d\n", rel, heroFace_->GetWidth(), heroFace_->GetHeight());
}

void StatusBar::HeroAvatarRect(int& x, int& y) const
{
    // lua 人物控件 (-135,0) → 人物头像 (7,6)，正常精灵不置中心；按下精灵置中心(-1,-1) 再 +1
    x = screenW_ - 135 + 7;
    y = 0 + 6;
}

void StatusBar::SummonOrigin(bool battleMode, int& x, int& y) const
{
    // lua 界面层.lua:12 进入战斗 召唤控件:置坐标(0,0)；:26 退出恢复 (-244,0)
    //   移动端：战斗中这块贴在左上角，会被刘海/圆角压住，整体右移 SafeLeft()（PC/安卓为 0）
    x = battleMode ? ui::SafeLeft() : screenW_ - 244;
    y = 0;
}

void StatusBar::SummonAvatarRect(bool battleMode, int& x, int& y) const
{
    int ox = 0, oy = 0;
    SummonOrigin(battleMode, ox, oy);
    // 召唤头像 (5,5)，lua 置中心(3,3) → 左上再 -3
    x = ox + 5 - 3;
    y = oy + 5 - 3;
}

void StatusBar::SetBattleHeroVitals(long long hp, long long maxHp, long long mp, long long maxMp)
{
    battleHeroLive_ = true;
    battleHeroHp_ = hp;
    battleHeroMaxHp_ = maxHp;
    battleHeroMp_ = mp;
    battleHeroMaxMp_ = maxMp;
}

void StatusBar::SetBattleSummonVitals(bool present, long long hp, long long maxHp,
                                      long long mp, long long maxMp)
{
    battleSumLive_ = true;
    battleSumPresent_ = present;
    battleSumHp_ = hp;
    battleSumMaxHp_ = maxHp;
    battleSumMp_ = mp;
    battleSumMaxMp_ = maxMp;
}

long long StatusBar::HeroHpNow() const
{
    if (battleHeroLive_) return battleHeroHp_;
    return (role_ && role_->HasData()) ? role_->DataNum("气血") : 0;
}

long long StatusBar::HeroMaxHpNow() const
{
    if (battleHeroLive_) return battleHeroMaxHp_;
    return (role_ && role_->HasData()) ? role_->DataNum("最大气血") : 0;
}

long long StatusBar::HeroMpNow() const
{
    if (battleHeroLive_) return battleHeroMp_;
    return (role_ && role_->HasData()) ? role_->DataNum("魔法") : 0;
}

long long StatusBar::HeroMaxMpNow() const
{
    if (battleHeroLive_) return battleHeroMaxMp_;
    return (role_ && role_->HasData()) ? role_->DataNum("最大魔法") : 0;
}

long long StatusBar::SumHpNow() const
{
    if (battleSumLive_) return battleSumPresent_ ? battleSumHp_ : 0;
    return summon_.valid ? summon_.hp : 0;
}

long long StatusBar::SumMaxHpNow() const
{
    if (battleSumLive_) return battleSumPresent_ ? battleSumMaxHp_ : 0;
    return summon_.valid ? summon_.maxHp : 0;
}

long long StatusBar::SumMpNow() const
{
    if (battleSumLive_) return battleSumPresent_ ? battleSumMp_ : 0;
    return summon_.valid ? summon_.mp : 0;
}

long long StatusBar::SumMaxMpNow() const
{
    if (battleSumLive_) return battleSumPresent_ ? battleSumMaxMp_ : 0;
    return summon_.valid ? summon_.maxMp : 0;
}

long long StatusBar::SumExpNow() const
{
    return summon_.valid ? summon_.exp : 0;
}

long long StatusBar::SumMaxExpNow() const
{
    return summon_.valid ? summon_.maxExp : 0;
}

double StatusBar::HeroRatioHp() const
{
    const double maxHp = (double)HeroMaxHpNow();
    if (maxHp <= 0.0) return 0.0;
    return (double)HeroHpNow() / maxHp;
}

double StatusBar::HeroRatioMp() const
{
    const double maxMp = (double)HeroMaxMpNow();
    if (maxMp <= 0.0) return 0.0;
    return (double)HeroMpNow() / maxMp;
}

double StatusBar::HeroRatioExp() const
{
    if (!role_ || !role_->HasData()) return 0.0;
    const double maxExp = (double)role_->DataNum("最大经验");
    if (maxExp <= 0.0) return 0.0;
    return (double)role_->DataNum("经验") / maxExp;
}

void StatusBar::Render(bool battleMode)
{
    if (!r_) return;
    if (!resOk_) return;

    int sumX = 0, sumY = 0;
    SummonOrigin(battleMode, sumX, sumY);
    const int heroX = screenW_ - 135;

    // 状态栏:显示 —— 先头像背景，再人物背景（lua:16-17）
    avatarFrame_.Render(r_, heroX, 0);
    personPanel_.Render(r_, heroX + 52, 0);
    summonPanel_.Render(r_, sumX, sumY);

    // ---- 三条进度条（lua 坐标）----
    // 人物控件 (-135,0)：绿 (53,6,78,10) 红 (53,21,78,10) 蓝 (53,36,78,10)
    DrawProgressSprite(r_, heroExp_, heroX + 53, 6, 78, 10, HeroRatioExp());
    DrawProgressSprite(r_, heroHp_, heroX + 53, 21, 78, 10, HeroRatioHp());
    DrawProgressSprite(r_, heroMp_, heroX + 53, 36, 78, 10, HeroRatioMp());

    // 召唤控件：绿 (42,4,66,10) 红 (42,15,66,10) 蓝 (42,27,66,10)
    const double sumHpRatio = (SumMaxHpNow() > 0)
        ? (double)SumHpNow() / (double)SumMaxHpNow() : 0.0;
    const double sumMpRatio = (SumMaxMpNow() > 0)
        ? (double)SumMpNow() / (double)SumMaxMpNow() : 0.0;
    const double sumExpRatio = (SumMaxExpNow() > 0)
        ? (double)SumExpNow() / (double)SumMaxExpNow() : 0.0;
    DrawProgressSprite(r_, sumExp_, sumX + 42, 4, 66, 10, sumExpRatio);
    DrawProgressSprite(r_, sumHp_, sumX + 42, 15, 66, 10, sumHpRatio);
    DrawProgressSprite(r_, sumMp_, sumX + 42, 27, 66, 10, sumMpRatio);

    // ---- 头像 ----
    DrawAvatars(battleMode);

    // ---- BUFF网格（lua 状态栏.lua:453-527）----
    DrawBuffs();
}

void StatusBar::DrawBuffs()
{
    for (int i = 0; i < (int)buffs_.size() && i < 25; ++i)
    {
        int x = 0, y = 0;
        BuffCellRect(i, x, y);
        buffBg_.Render(r_, x, y);

        SDL_Texture* tex = BuffIcon(buffs_[i].iconId);
        if (tex)
        {
            // lua 图标:置拉伸(20,20,true)，底框内的偏移是 (1,1)
            SDL_Rect dst{ x + 1, y + 1, 20, 20 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
    }
}

void StatusBar::DrawAvatars(bool battleMode)
{
    // 人物头像：photo/facesmall/<头像>.tga 40x40
    RefreshHeroFace();
    if (heroFace_)
    {
        int x = 0, y = 0;
        HeroAvatarRect(x, y);
        // lua 人物头像 按下精灵 置中心(-1,-1)：按下时整体 +1,+1
        if (pressedHero_) { x += 1; y += 1; }
        ImageRenderer::Draw(r_, heroFace_, (float)x, (float)y, 1.0f, 0);
    }

    // 召唤头像：gires3/button/召唤兽头像/<原形|外形>.tcp 35x35；无召唤用 pet.tca 占位
    int sx = 0, sy = 0;
    SummonAvatarRect(battleMode, sx, sy);
    if (summonFaceId_ > 0 && summonFace_.GetFrame(0))
    {
        // lua 正常 置中心(3,3) / 按下 置中心(2,2)：按下时整体 +1,+1
        summonFace_.Render(r_, pressedSummon_ ? sx + 1 : sx, pressedSummon_ ? sy + 1 : sy);
    }
    else if (petSame_.GetFrame(0))
    {
        int ox = 0, oy = 0;
        SummonOrigin(battleMode, ox, oy);
        // 占位：召唤头像 (5,5)，lua 置中心(-1,-1) → +1
        petSame_.Render(r_, ox + 5 + 1, oy + 5 + 1);
    }
}

void StatusBar::RenderTooltip(bool battleMode)
{
    int mx = 0, my = 0;
    inputs::Mouse(&mx, &my);
    if (mx <= 0 && my <= 0) return;

    std::string tip;
    // lua 状态栏里有两套提示：
    //   人物头像 / 召唤头像 / BUFF -> 鼠标层:坐标提示(x, y)，左上角就是 (x,y)，在鼠标下方
    //   各进度条                  -> self:置提示(...)，通用 提示.lua，放在鼠标上方
    bool coordinateTip = false;
    int  belowOffset = 0;        // 坐标提示在鼠标下方的偏移（lua: 头像45 / 召唤35 / BUFF40）

    int hx = 0, hy = 0, sx = 0, sy = 0;
    HeroAvatarRect(hx, hy);
    SummonAvatarRect(battleMode, sx, sy);
    const int heroX = screenW_ - 135;
    int sumOx = 0, sumOy = 0;
    SummonOrigin(battleMode, sumOx, sumOy);

    auto In = [&](int x, int y, int w, int h) {
        return mx >= x && mx < x + w && my >= y && my < y + h;
    };

    const int buffIndex = BuffAt(mx, my);
    if (buffIndex >= 0)
    {
        // lua BUFF网格:获得鼠标 → 角色_获取任务详情(nid) → 鼠标层:坐标提示(x, y+40)
        tip = buffs_[buffIndex].detail;
        coordinateTip = true;
        belowOffset = 40;
    }
    else if (In(hx, hy, 40, 40))
    {
        // lua 人物头像 获得鼠标：'%s  等级：%s转%s级'
        std::string name = role_ ? role_->DBStr("名称") : std::string();
        if (name.empty() && role_) name = role_->DataStr("名称");
        long long level = 0, reincarn = 0;
        if (role_ && role_->HasData())
        {
            level = role_->DBNum("等级");
            if (level <= 0) level = role_->DataNum("等级");
            reincarn = role_->DBNum("转生");
            if (reincarn <= 0) reincarn = role_->DataNum("转生");
        }
        char buf[160];
        snprintf(buf, sizeof(buf), "%s  等级：%lld转%lld级", name.c_str(), reincarn, level);
        tip = buf;
        coordinateTip = true;
        belowOffset = 45;
    }
    else if (In(sx, sy, 35, 35))
    {
        // lua 召唤头像 获得鼠标：'%s  忠诚：%s'
        if (summon_.valid)
        {
            char buf[160];
            snprintf(buf, sizeof(buf), "%s  忠诚：%d", summon_.name.c_str(), summon_.loyalty);
            tip = buf;
        }
        else
            tip = "无召唤兽";
        coordinateTip = true;
        belowOffset = 35;
    }
    else if (In(heroX + 53, 6, 78, 10) && role_ && role_->HasData())
    {
        char buf[160];
        snprintf(buf, sizeof(buf), "EXP(经验):%lld/%lld",
                 role_->DataNum("经验"), role_->DataNum("最大经验"));
        tip = buf;
    }
    else if (In(heroX + 53, 21, 78, 10) && (battleHeroLive_ || (role_ && role_->HasData())))
    {
        char buf[160];
        snprintf(buf, sizeof(buf), "HP(气血):%lld/%lld",
                 HeroHpNow(), HeroMaxHpNow());
        tip = buf;
    }
    else if (In(heroX + 53, 36, 78, 10) && (battleHeroLive_ || (role_ && role_->HasData())))
    {
        char buf[160];
        snprintf(buf, sizeof(buf), "MP(法力):%lld/%lld",
                 HeroMpNow(), HeroMaxMpNow());
        tip = buf;
    }
    else if (In(sumOx + 42, 4, 66, 10) && summon_.valid)
    {
        char buf[160];
        snprintf(buf, sizeof(buf), "EXP(经验):%lld/%lld", SumExpNow(), SumMaxExpNow());
        tip = buf;
    }
    else if (In(sumOx + 42, 15, 66, 10) && (summon_.valid || battleSumLive_))
    {
        char buf[160];
        snprintf(buf, sizeof(buf), "HP(气血):%lld/%lld", SumHpNow(), SumMaxHpNow());
        tip = buf;
    }
    else if (In(sumOx + 42, 27, 66, 10) && (summon_.valid || battleSumLive_))
    {
        char buf[160];
        snprintf(buf, sizeof(buf), "MP(法力):%lld/%lld", SumMpNow(), SumMaxMpNow());
        tip = buf;
    }

    if (tip.empty()) return;

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{255, 245, 210, 255};
    st.shadow = true;
    int tw = 0, th = 0;
    RichText richTip;
    const bool useRichTip = (buffIndex >= 0);
    if (useRichTip)
    {
        richTip.SetRenderer(r_);
        richTip.SetFont(st.size, false);
        richTip.SetWidth(420);
        richTip.SetText(tip);
        richTip.Measure(&tw, &th);
    }
    else
        TextRender::Get().Measure(tip, st.size, false, &tw, &th);

    // lua 界面\鼠标\提示.lua 鼠标提示()：
    //   提示框 透明框_2.tcp 九宫格拉伸到 (文本宽+10, 文本高+10)，文本画在 (+5,+5)
    //   x + 提示宽 > 引擎.宽度 -> x = 引擎.宽度 - 提示宽
    //   y - 文本高 - 10 < 0 -> y = 文本高 + 10（即贴顶）；最终 置坐标(x, y - 文本高 - 10)
    // lua 坐标提示.lua 置坐标(x, y)，在鼠标下方。
    // 工程补充：横向优先放鼠标左侧（整框放得下时，指针永远压不到提示）；
    //          纵向仍按 lua 方向，底部放不下再翻到鼠标上方。
    const int boxW = tw + 10;
    const int boxH = th + 10;
    int tx = UiDraw::TipX(mx, boxW, screenW_);
    int ty = coordinateTip
        ? UiDraw::TipY(my, boxH, screenH_, true, 8, belowOffset)
        : UiDraw::TipY(my, boxH, screenH_, false, 10);

    const WasFrame* f = tipFrame_.GetFrame(0);
    if (f && f->tex && f->width > 10 && f->height > 10)
    {
        // lua 资源.lua 取拉伸精灵_宽高：透明框_2.tcp 九宫格 p1=p2=p3=p4=5
        const int p = 5;
        const int sw = f->width, sh = f->height;
        SDL_Rect parts[9] = {
            { 0, 0, p, p }, { p, 0, sw - 2 * p, p }, { sw - p, 0, p, p },
            { 0, p, p, sh - 2 * p }, { p, p, sw - 2 * p, sh - 2 * p }, { sw - p, p, p, sh - 2 * p },
            { 0, sh - p, p, p }, { p, sh - p, sw - 2 * p, p }, { sw - p, sh - p, p, p },
        };
        SDL_Rect dst[9] = {
            { tx, ty, p, p }, { tx + p, ty, boxW - 2 * p, p }, { tx + boxW - p, ty, p, p },
            { tx, ty + p, p, boxH - 2 * p }, { tx + p, ty + p, boxW - 2 * p, boxH - 2 * p }, { tx + boxW - p, ty + p, p, boxH - 2 * p },
            { tx, ty + boxH - p, p, p }, { tx + p, ty + boxH - p, boxW - 2 * p, p }, { tx + boxW - p, ty + boxH - p, p, p },
        };
        for (int i = 0; i < 9; ++i)
            if (parts[i].w > 0 && parts[i].h > 0 && dst[i].w > 0 && dst[i].h > 0)
                UiDraw::Blit(r_, f->tex, &parts[i], &dst[i]);
    }
    else
        UiDraw::Fill(r_, tx, ty, boxW, boxH, 0, 0, 0, 190);

    if (useRichTip)
        richTip.Draw(r_, tx + 5, ty + 5);
    else
        TextRender::Get().Draw(tip, tx + 5, ty + 5, st);
}

bool StatusBar::HoverAny(int mx, int my, bool battleMode) const
{
    int hx = 0, hy = 0, sx = 0, sy = 0;
    HeroAvatarRect(hx, hy);
    SummonAvatarRect(battleMode, sx, sy);
    auto In = [&](int x, int y, int w, int h) {
        return mx >= x && mx < x + w && my >= y && my < y + h;
    };
    if (In(hx, hy, 40, 40)) return true;
    if (In(sx, sy, 35, 35)) return true;
    if (BuffAt(mx, my) >= 0) return true;
    return false;
}

bool StatusBar::HandleEvent(const SDL_Event& e, bool battleMode)
{
    if (e.type != SDL_MOUSEBUTTONDOWN && e.type != SDL_MOUSEBUTTONUP) return false;

    int hx = 0, hy = 0, sx = 0, sy = 0;
    HeroAvatarRect(hx, hy);
    SummonAvatarRect(battleMode, sx, sy);

    const bool InHero   = (e.button.x >= hx && e.button.x < hx + 40 &&
                           e.button.y >= hy && e.button.y < hy + 40);
    const bool InSummon = (e.button.x >= sx && e.button.x < sx + 35 &&
                           e.button.y >= sy && e.button.y < sy + 35);

    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        if (e.button.button == SDL_BUTTON_LEFT)
        {
            // lua BUFF网格:左键弹起 只吞事件，不执行操作，也不能穿透成地图寻路。
            if (BuffAt(e.button.x, e.button.y) >= 0) return true;
            // 吞掉按下事件，避免同时触发地图寻路；lua 真正动作在「左键弹起」
            if (InHero) { pressedHero_ = true; return true; }
            if (InSummon) { pressedSummon_ = true; return true; }
        }
    }
    else if (e.type == SDL_MOUSEBUTTONUP)
    {
        if (e.button.button == SDL_BUTTON_LEFT)
        {
            if (BuffAt(e.button.x, e.button.y) >= 0) return true;
            if (pressedHero_)
            {
                pressedHero_ = false;
                if (InHero)
                {
                    // lua 人物头像 左键弹起 -> 窗口层:打开人物()（lua 无战斗限制，仅 Alt+W 判 战场层.是否可见）
                    if (OnOpenHero) OnOpenHero();
                    return true;
                }
            }
            if (pressedSummon_)
            {
                pressedSummon_ = false;
                if (InSummon)
                {
                    // lua 召唤头像 左键弹起 -> 窗口层:打开召唤()
                    if (OnOpenSummon) OnOpenSummon();
                    return true;
                }
            }
        }
        else if (e.button.button == SDL_BUTTON_RIGHT && !battleMode)
        {
            // lua 状态栏 右键：
            //   召唤头像 -> 窗口层:打开召唤物品(召唤数据)   （现在实现了 召唤兽物品 窗口）
            //   人物红条 -> 角色_恢复气血()；人物蓝条 -> 角色_恢复法力()
            if (InSummon)
            {
                if (summon_.valid && OnOpenSummonItem) OnOpenSummonItem();
                else Log("[STATUSBAR] 召唤头像右键：当前无召唤兽\n");
                return true;
            }
            const int heroX = screenW_ - 135;
            auto InRect = [&](int x, int y, int w, int h) {
                return e.button.x >= x && e.button.x < x + w &&
                       e.button.y >= y && e.button.y < y + h;
            };
            if (InRect(heroX + 53, 21, 78, 10))
            {
                if (OnRestoreHp) OnRestoreHp();
                return true;
            }
            if (InRect(heroX + 53, 36, 78, 10))
            {
                if (OnRestoreMp) OnRestoreMp();
                return true;
            }
        }
    }
    return false;
}
