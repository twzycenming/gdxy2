#include "HeroAnim.h"
#include "res/AnimRate.h"
#include "res/ResLoad.h"
#include "WdfManager.hpp"
#include "utils.hpp"
#include "PpPalette.h"
#include <stdio.h>
#include <stdint.h>
#include <vector>
#include <memory>
#include <unordered_map>
#include <unordered_set>

// ==================== ͳһ�� WDF �������ع��� ====================
// �� "char\0019\run.tcp" �������ڲ�·���� WDF ����ȡ .tcp
static bool ReadLoose(const char* path, std::vector<uint8_t>& buf)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    buf.resize((size_t)n);
    size_t rd = fread(buf.data(), 1, (size_t)n, f);
    fclose(f);
    return rd == (size_t)n;
}

static bool LoadWasFromWdfRaw(SDL_Renderer* r, int charId, const char* action, Was& out,
                          const std::vector<uint8_t>* ppText = nullptr, uint32_t dye = 0)
{
    char path[200];
    std::vector<uint8_t> buf;
    // [asset policy] 人物/召唤兽/野怪外形：解包 data 目录优先（lua 客户端同源），WDF 兜底。
    //   lua 对象\基类\动作.lua:101 读的就是 shape/char/%04d/%s.tcp（解包 data 目录）。
    //   （2026-11 用户确认：解包里这套外形（如 0016 的草席/篮子造型）就是正常美术，
    //     之前 WDF 那份是另一套旧版，观感不同。）
    static const char* kLooseFmt[] = {
        "shape/char/%04d/%s.tcp",
        "char/%04d/%s.tcp",
        "shape/%04d/%s.tcp",
    };
    for (size_t i = 0; i < sizeof(kLooseFmt) / sizeof(kLooseFmt[0]); ++i) {
        std::string tmpl(kLooseFmt[i]);
        size_t ps = tmpl.find("%s");
        if (ps != std::string::npos) tmpl.replace(ps, 2, action);
        char rel[300];
        snprintf(rel, sizeof(rel), tmpl.c_str(), charId);
        const char* src = "?";
        if (ResLoadLooseFirst(rel, buf, &src) && !buf.empty()) {
            if (getenv("GDXY2_RESMEM"))
                Log("[SHAPE] 外形%-4d 动作%-7s 来源=%s 字节=%d\n", charId, action, src, (int)buf.size());
            return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
        }
        buf.clear();
    }
    // WDF 兜底：人物/召唤兽 char\0019\run.tcp
    snprintf(path, sizeof(path), "char\\%04d\\%s.tcp", charId, action);
    if (WdfManager::Instance().GetResourceByName(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    // 孩子外形 400/420 等三位编号在 WDF 里是 char\400\stand.tcp（无前导 0）
    snprintf(path, sizeof(path), "char\\%d\\%s.tcp", charId, action);
    buf.clear();
    if (WdfManager::Instance().GetResourceByName(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    // 野怪外形（2001/2095 等）在 shape\char\2095\xx.tcp
    snprintf(path, sizeof(path), "shape\\char\\%04d\\%s.tcp", charId, action);
    buf.clear();
    if (WdfManager::Instance().GetResourceByName(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    snprintf(path, sizeof(path), "shape\\char\\%d\\%s.tcp", charId, action);
    buf.clear();
    if (WdfManager::Instance().GetResourceByName(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    snprintf(path, sizeof(path), "shape\\%04d\\%s.tcp", charId, action);
    buf.clear();
    if (WdfManager::Instance().GetResourceByName(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    snprintf(path, sizeof(path), "shape\\%d\\%s.tcp", charId, action);
    buf.clear();
    if (WdfManager::Instance().GetResourceByName(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    // 打包库里没有 → 解包目录（与 WDF 同一份美术资源）
    snprintf(path, sizeof(path),
             "%s/shape/char/%04d/%s.tcp", ResDataRoot(), charId, action);
    buf.clear();
    if (ReadLoose(path, buf))
        return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
    snprintf(path, sizeof(path),
             "%s/char/%04d/%s.tcp", ResDataRoot(), charId, action);
    buf.clear();
    if (!ReadLoose(path, buf))
        return false;
    return out.LoadFromMemory(r, buf.data(), (int)buf.size(), ppText, dye);
}

// 资源内存自检（GDXY2_RESMEM=1）：把每套 tcp 真正建出来的纹理字节数按「外形+动作」打出来，
//   用来确认战斗到底往内存里塞了多少动作/方向/帧。
static bool LoadWasFromWdf(SDL_Renderer* r, int charId, const char* action, Was& out,
                          const std::vector<uint8_t>* ppText = nullptr, uint32_t dye = 0)
{
    bool ok = LoadWasFromWdfRaw(r, charId, action, out, ppText, dye);
    if (ok && getenv("GDXY2_RESMEM"))
    {
        static long long total = 0;
        const long long bytes = out.TextureBytes();
        total += bytes;
        Log("[RESMEM] 外形%-4d 动作%-7s 方向=%2d 帧=%3d 纹理=%7.2fMB 累计=%8.2fMB\n",
            charId, action, out.GetDirectionCount(), out.GetTotalFrames(),
            (double)bytes / 1048576.0, (double)total / 1048576.0);
    }
    return ok;
}

// ==================== shared stand-only animation cache ====================
// Key: charId + direction. Same-shape / same-facing static NPCs share one
// stand.tcp texture set. Weak references keep the cache from owning textures
// after a map (and its NPC list) is destroyed.
namespace
{
std::unordered_map<uint64_t, std::weak_ptr<Was>>& StandCache()
{
    static std::unordered_map<uint64_t, std::weak_ptr<Was>> cache;
    return cache;
}

std::unordered_set<int>& NoStandShapes()
{
    static std::unordered_set<int> shapes;
    return shapes;
}

std::shared_ptr<Was> GetSharedStand(SDL_Renderer* r, int charId, int dir)
{
    if (NoStandShapes().count(charId)) return nullptr;

    uint64_t key = ((uint64_t)(uint32_t)charId << 8) | (uint64_t)(dir & 0xFF);
    auto& cache = StandCache();
    auto it = cache.find(key);
    if (it != cache.end())
    {
        auto alive = it->second.lock();
        if (alive) return alive;
        cache.erase(it);
    }

    auto w = std::make_shared<Was>();
    const char* src = "stand";
    if (!LoadWasFromWdf(r, charId, "stand", *w))
    {
        // 少数怪没有 stand.tcp：用 walk/run 当静态帧共享，至少还能画出来。
        src = "walk";
        if (!LoadWasFromWdf(r, charId, "walk", *w))
        {
            src = "run";
            if (!LoadWasFromWdf(r, charId, "run", *w))
            {
                NoStandShapes().insert(charId);
                return nullptr;
            }
        }
    }
    w->SetDirection(dir);
    cache[key] = w;
    Log("[ANIM CACHE] stand id=%d dir=%d src=%s load\n", charId, dir, src);
    return w;
}
}   // namespace

// ==================== �������� ====================
// Lua ����.lua �� _�Ƕ��㷽�򣺰Ѱ˷����������㵽�ö����Լ��ķ�������
// 4 �飺i��{1,5}��1 {2,6}��2 {3,7}��3 {4,8}��4��0 ���� d8 % 4��
// 2 �飺i��{1,5,4,8}��1�������2
static int MapBattleDir(int d8, int count)
{
    if (d8 < 0) return 0;
    if (count >= 8) return d8 % 8;
    if (count == 4) return d8 % 4;
    if (count == 2) return (d8 == 0 || d8 == 3 || d8 == 4 || d8 == 7) ? 0 : 1;
    return 0;
}

int HeroAnim::DirFor(Was* w) const
{
    (void)w;
    // ս������"ԭʼ��������"ֱ���´���Խ���� Was::SetDirection �Լ����ס�
    // ʵ�Ȿ WDF���ҷ� 2 / �з� 0 �Ĺ۸���ȷ��4 �鶯���� Lua �� d8%4 ���㷴���䱳Ӱ����
    return battleDir8 < 0 ? direction : battleDir8;
}

void HeroAnim::SetBattleDir8(int d8)
{
    battleDir8 = d8;
    for (int i = 0; i < (int)Action::Count; ++i)
        if (has[i] == 1)
            anims[i].SetDirection(d8);
}

const char* HeroAnim::ActionName(Action a)
{
    switch (a) {
    case Action::Stand:  return "stand";
    case Action::Run:    return "run";
    case Action::Walk:   return "walk";
    case Action::Guard:  return "guard";
    case Action::Attack: return "attack";
    case Action::Magic:  return "magic";
    case Action::Rush:   return "rush";
    case Action::Hit:    return "hit";
    case Action::Defend: return "defend";
    case Action::Die:    return "die";
    default:             return "stand";
    }
}

// ==================== ȱ��Դ������� ====================
// rush��guard������ս��������guard��guard��stand��die��stand
HeroAnim::Action HeroAnim::Fallback(Action a) const
{
    if (has[(int)a] == 1) return a;
    switch (a) {
    case Action::Guard:
    case Action::Attack:
    case Action::Magic:
    case Action::Rush:
    case Action::Hit:
    case Action::Defend: return has[(int)Action::Guard] == 1 ? Action::Guard : Action::Stand;
    case Action::Die:    return has[(int)Action::Stand] == 1 ? Action::Stand
                              : (has[(int)Action::Run] == 1 ? Action::Run : Action::Walk);
    // 跑/走：没有 run 的模型就用 walk（地图行走统一改成"跑"，但不能让缺 run 的
    // 怪物/NPC 变成站着滑过去）
    case Action::Run:    return has[(int)Action::Walk] == 1 ? Action::Walk : Action::Stand;
    case Action::Walk:   return has[(int)Action::Walk] == 1 ? Action::Walk
                              : (has[(int)Action::Stand] == 1 ? Action::Stand : Action::Walk);
    default:             return has[(int)Action::Stand] == 1 ? Action::Stand
                              : (has[(int)Action::Run] == 1 ? Action::Run : Action::Walk);
    }
}

// ==================== ���أ�ֻ�������ף�ս���������� ====================
bool HeroAnim::LoadFromMemory(SDL_Renderer* r, int charId, bool standOnly, uint32_t dye)
{
    mRenderer = r;
    mCharId   = charId;
    mDye      = dye;
    mPpText.clear();
    if (mDye && !PpPalette::LoadForShape(charId, mPpText))
        mPpText.clear();

    const std::vector<uint8_t>* pp = mPpText.empty() ? nullptr : &mPpText;

    if (standOnly)
    {
        // Stand-only NPCs: share one stand texture set per charId+direction.
        // 染色后的召唤兽不能走共享缓存，否则同外形不同颜色会串色。
        if (!mDye)
        if (auto shared = GetSharedStand(r, charId, direction))
        {
            sharedStand = shared;
            has[(int)Action::Stand] = 1;
            loaded  = true;
            current = Action::Stand;
            return true;
        }

        loopable[(int)Action::Stand] = true;
        loopable[(int)Action::Run]   = true;
        loopable[(int)Action::Walk]  = true;
        has[(int)Action::Stand] = LoadWasFromWdf(r, charId, "stand", anims[(int)Action::Stand], pp, mDye) ? 1 : 2;
        if (has[(int)Action::Stand] != 1)
        {
            // 少数怪没有 stand.tcp，退回 walk/run，至少还能画出来
            bool okWalk = LoadWasFromWdf(r, charId, "walk", anims[(int)Action::Walk], pp, mDye);
            bool okRun  = LoadWasFromWdf(r, charId, "run",  anims[(int)Action::Run], pp, mDye);
            if (okWalk) has[(int)Action::Walk] = 1;
            if (okRun)  has[(int)Action::Run] = 1;
            if (!okWalk && !okRun) return false;
        }
        for (int i = 0; i < (int)Action::Count; ++i)
            if (has[i] == 1) anims[i].SetDirection(direction);
        // Lua 动作.lua:68-72：stand/walk/guard 用 tcp 默认帧率（0.125s），
        //   只有 run 显式 置帧率(1/13)≈77ms —— 这里同样只在 run 上覆盖
        anims[(int)Action::Run].SetFrameTime(AnimRate::kRun);   // 动作.lua:71 置帧率(1/13)=77ms
        loaded  = true;
        current = Action::Stand;
        return true;
    }
    loopable[(int)Action::Stand] = true;
    loopable[(int)Action::Run]   = true;
    loopable[(int)Action::Walk]  = true;
    loopable[(int)Action::Guard] = true;
    bool okRun = LoadWasFromWdf(r, charId, "run", anims[(int)Action::Run], pp, mDye);
    if (okRun) has[(int)Action::Run] = 1;
    has[(int)Action::Walk]  = LoadWasFromWdf(r, charId, "walk",  anims[(int)Action::Walk], pp, mDye) ? 1 : 2;
    has[(int)Action::Stand] = LoadWasFromWdf(r, charId, "stand", anims[(int)Action::Stand], pp, mDye) ? 1 : 2;
    // 野怪没有 run.tcp（只有 walk/stand），只要有一个能站住就算加载成功
    if (!okRun && has[(int)Action::Stand] != 1) return false;
    for (int i = 0; i < (int)Action::Count; ++i)
        if (has[i] == 1) anims[i].SetDirection(direction);
    // Lua 动作.lua:68-72：stand/walk/guard 用 tcp 默认帧率（0.125s），只有 run 是 1/13≈77ms
    anims[(int)Action::Run].SetFrameTime(AnimRate::kRun);   // 动作.lua:71 置帧率(1/13)=77ms
    loaded  = true;
    current = Action::Stand;
    return true;
}

// ==================== 战斗懒加载 ====================
// 只装起手就会用到的动作；run/walk/stand 是地图行走用的，战斗里不画，直接不装。
bool HeroAnim::InitBattleLite(SDL_Renderer* r, int charId, uint32_t dye)
{
    if (!r) return false;
    mRenderer = r;
    mCharId   = charId;
    mDye      = dye;
    mPpText.clear();
    if (mDye && !PpPalette::LoadForShape(charId, mPpText))
        mPpText.clear();
    battleLite = true;

    loopable[(int)Action::Guard] = true;
    loopable[(int)Action::Stand] = true;

    // 起手必用：待战 + 普攻 + 冲上去 + 受击 + 死亡
    // （magic/defend 不预装：只有会施法的怪、真的防御过才载，省下来的是大头）
    static const Action kBase[] = { Action::Guard, Action::Attack, Action::Rush,
                                    Action::Hit,   Action::Die };
    for (Action a : kBase) LoadAction(r, mCharId, a);

    if (has[(int)Action::Guard] != 1) LoadAction(r, mCharId, Action::Stand);   // 万一没有 guard
    loaded = (has[(int)Action::Guard] == 1 || has[(int)Action::Stand] == 1);
    if (!loaded) return false;

    current = (has[(int)Action::Guard] == 1) ? Action::Guard : Action::Stand;
    Was* w = &anims[(int)current];
    w->SetDirection(DirFor(w));
    w->SetLoop(true);
    w->Play();
    return true;
}

// ==================== ��֡����ս������ ====================
// ÿ֡��һ�Σ�ÿ�μ���һ�� .tcp��ȫ���������� true
bool HeroAnim::PreloadBattleActionsStep(SDL_Renderer* r)
{
    if (battleLoaded) return true;
    static const Action list[] = {
        Action::Guard, Action::Attack, Action::Magic, Action::Rush,
        Action::Hit, Action::Defend, Action::Die
    };
    constexpr int N = (int)(sizeof(list) / sizeof(list[0]));
    if (preloadIdx < N) {
        LoadAction(r, mCharId, list[preloadIdx]);
        ++preloadIdx;
        return false;
    }
    battleLoaded = true;
    return true;
}

// һ����ȫ�����أ�loading �������ã���������
void HeroAnim::PreloadBattleActions()
{
    while (!PreloadBattleActionsStep(mRenderer)) {}
}

// ==================== �뿪ս�����ͷ�ս������ ====================
void HeroAnim::ReleaseBattleActions()
{
    if (!battleLoaded && !battleLite) return;   // 懒加载模式也要回收 attack/rush/hit/die
    // 只释放「一次性」战斗动作（攻击/施法/冲撞/受击/防御/死亡）。
    // Guard 这类 loopable 的待战动作必须保留 has 标记：
    //   Release 后如果 has[Guard] 也清 0，下次进战斗 Play(Guard) 会走进 LoadAction，
    //   从 WDF 重新解包整套待战帧 —— 二次进战斗（逃跑后立刻再遇野怪）时明显卡顿。
    for (int i = (int)Action::Guard; i < (int)Action::Count; ++i) {
        if (has[i] == 1 && !loopable[i]) {
            anims[i].Destroy();
            has[i] = 0;
        }
    }
    battleLoaded = false;
    preloadIdx   = 0;               // 重置进度，下次进战斗重新预载（已加载的动作会被 LoadAction 短路跳过）
    if (oneShot) {
        oneShot = false;
        current = Action::Stand;
        CurrentWas()->SetDirection(DirFor(CurrentWas()));
    }
}

// ==================== �����������أ��������ԣ� ====================
void HeroAnim::LoadAction(SDL_Renderer* r, int charId, Action a)
{
    if (has[(int)a]) return;    // 1=���� 2=��ȷ��û�У�������
    bool ok = LoadWasFromWdf(r, charId, ActionName(a), anims[(int)a],
                             mPpText.empty() ? nullptr : &mPpText, mDye);
    // Lua dongzuo.lua loadchar: missing action -> 'die' falls back to shape 37
    //     elseif v == 'die' then tab[v] = loadtcp(tab, path, 37, 'die')
    // Monster shapes 2095-2098 have no die.tcp, so borrow shape 0037 die.tcp.
    if (!ok && a == Action::Die) ok = LoadWasFromWdf(r, 37, "die", anims[(int)a]);
    has[(int)a] = ok ? 1 : 2;
    if (has[(int)a] == 1) anims[(int)a].SetDirection(DirFor(&anims[(int)a]));
    if (getenv("GDXY2_LOADDBG"))
        Log("[LOAD] char=%d act=%s ok=%d 方向组=%d\n", charId, ActionName(a), ok ? 1 : 0,
            has[(int)a] == 1 ? anims[(int)a].GetDirectionCount() : 0);
}

// ==================== ��ǰ������������ʵ���ף� ====================
Was* HeroAnim::CurrentWas()
{
    if (sharedStand) return sharedStand.get();
    Action a = current;
    int guard = 0;
    while (has[(int)a] != 1 && guard++ < (int)Action::Count)
        a = Fallback(a);
    return &anims[(int)a];
}

// ==================== ������� ====================
void HeroAnim::SetDirection(int d)
{
    direction = d;
    // stand-only NPC: switch to the shared animation for the requested facing.
    // Never mutate the shared Was direction, otherwise every NPC using it turns together.
    if (sharedStand)
    {
        if (auto s = GetSharedStand(mRenderer, mCharId, d))
        {
            sharedStand = s;
            return;
        }
        sharedStand.reset();
    }
    for (int i = 0; i < (int)Action::Count; ++i)
        if (has[i] == 1) anims[i].SetDirection(d);
}

int HeroAnim::GetDirection() const { return direction; }

int HeroAnim::GetDirectionCount()
{
    if (sharedStand) return sharedStand->GetDirectionCount();
    // ★ 只认「真的加载成功」的那一套：坐骑的 run.tcp 常常没有（has[Run]=2），
    //   而没加载过的 Was 的 mDirectionCount 是 1 —— 直接拿来用会让 GetDirection(..,1)
    //   把任何方向都折成 0，角色 direction 就被写成 0，站姿永远停在一组（看着像"强制左上"）。
    int c = (has[(int)Action::Run] == 1) ? anims[(int)Action::Run].GetDirectionCount() : 0;
    if (c <= 0 && has[(int)Action::Walk] == 1) c = anims[(int)Action::Walk].GetDirectionCount();
    if (c <= 0) c = CurrentWas()->GetDirectionCount();
    return c;
}

void HeroAnim::DebugCounts(const char* tag)
{
    // 地图三件套各自的方向组数（stand/walk/run），用来核对坐骑 4 方向/人物 8 方向
    Log("[CNT] %s char=%d dir=%d stand=%d walk=%d run=%d guard=%d\n",
        tag, mCharId, direction,
        has[(int)Action::Stand] == 1 ? anims[(int)Action::Stand].GetDirectionCount() : -1,
        has[(int)Action::Walk]  == 1 ? anims[(int)Action::Walk].GetDirectionCount()  : -1,
        has[(int)Action::Run]   == 1 ? anims[(int)Action::Run].GetDirectionCount()   : -1,
        has[(int)Action::Guard] == 1 ? anims[(int)Action::Guard].GetDirectionCount() : -1);
}

// ==================== ѭ��������Stand/Run/Walk/Guard�� ====================
void HeroAnim::Play(Action a)
{
    if (oneShot) return;        // һ���Զ��������в������
    if (sharedStand)            // stand-only NPC 只有站姿，不切到其它动作
    {
        current = Action::Stand;
        return;
    }
    // 诊断：站住时到底写了什么方向（GDXY2_HDIRDBG=1）
    //   dir = 记下来的八方向；折后 = 该动作按方向组数折算后真正播的组号
    const bool hdirLog = (a == Action::Stand && getenv("GDXY2_HDIRDBG"));
    // 战斗懒加载：第一次真的要播这个动作时才补载（magic/defend 等没用到就不占内存）
    if (battleLite && has[(int)a] == 0) LoadAction(mRenderer, mCharId, a);
    if (current == a) return;
    current = a;
    CurrentWas()->SetDirection(DirFor(CurrentWas()));
    if (hdirLog)
        Log("[HDIR] Stand char=%d dir8=%d 折后=%d 组=%d battleDir8=%d\n",
            mCharId, direction, CurrentWas()->GetDirection(),
            CurrentWas()->GetDirectionCount(), battleDir8);
}

// ==================== һ���Զ�����attack/magic/rush/hit/defend/die�� ====================
// backTo�������ص���ѭ��������ս���д� Guard��
void HeroAnim::PlayOnce(Action a, Action backTo)
{
    LoadAction(mRenderer, mCharId, a);
    LoadAction(mRenderer, mCharId, backTo);

    if (current == a && oneShot) return;
    prevLoop = backTo;
    oneShot  = true;
    current  = a;
    Was* w = CurrentWas();
    w->SetDirection(DirFor(w));
    // �� ��ϣ�ʵ����Ч���� + �ö����ķ�������
    Log("[ACT] %s ������=%d ʵ��=%d ��������=%d\n",
        ActionName(a), direction, w->GetDirection(), w->GetDirectionCount());
    w->SetLoop(false);
    w->Restart();
}

// �����ȶ���������ͣ��ĩ֡������ guard
void HeroAnim::PlayOnceHold(Action a)
{
    LoadAction(mRenderer, mCharId, a);
    if (current == a && oneShot && holdOneShot) return;
    prevLoop   = a;
    oneShot    = true;
    holdOneShot = true;
    current    = a;
    Was* w = CurrentWas();
    w->SetDirection(DirFor(w));
    w->SetLoop(false);
    w->Restart();
}

// ==================== ���� ====================
// ���� true ��ʾһ���Զ����ղ��꣨ս��ϵͳ���ڴ˽����˺���
bool HeroAnim::Update()
{
    Was* w = CurrentWas();
    w->Update();
    if (oneShot && w->IsFinished()) {
        oneShot = false;
        if (holdOneShot) {
            // ������ͣ��ĩ֡������Was �ڲ���ͣ�� mEndFrame��
            holdOneShot = false;
            w->SetLoop(false);
            return true;
        }
        w->SetLoop(true);
        current = prevLoop;
        CurrentWas()->SetDirection(DirFor(CurrentWas()));
        return true;
    }
    return false;
}

bool HeroAnim::IsPlayingOnce() const { return oneShot; }
bool HeroAnim::IsReady() const { return loaded; }
bool HeroAnim::IsBattleReady() const { return battleLoaded; }

// ==================== �Ƿ������������� ====================
void HeroAnim::SetIgnoreTransform(bool on)
{
    ignoreTransform = on;
    // ���ж����� Was һ����λ��֮���������صĶ���Ҳ����Щ���󣬱�־���ᶪ
    for (int i = 0; i < (int)Action::Count; ++i)
        anims[i].SetIgnoreTransform(on);
}

// ==================== ��Ⱦ ====================
void HeroAnim::Render(SDL_Renderer* r, int x, int y)
{
    Was* w = CurrentWas();
    if (w)
    {
        w->SetIgnoreTransform(ignoreTransform);   // ���ף��л�������ͬ��һ��
        w->Render(r, x, y);
    }
}

// ָ������͸���Ȼ��ƣ�alpha<255 ʱ�� Was::RenderEx����֡ SetTextureAlphaMod����
// ÿ�ζ���ʽ��ֵ��������һ֡�� alpha ���������������ϡ�
void HeroAnim::RenderAlpha(SDL_Renderer* r, int x, int y, unsigned char alpha)
{
    Was* w = CurrentWas();
    if (w)
    {
        w->SetIgnoreTransform(ignoreTransform);
        w->RenderEx(r, x, y, 1.0f, alpha);
    }
}

