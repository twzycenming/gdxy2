#pragma once
// ============================================================================
//  ActionPlayer.h  --  turns a 回合数据 action list into HeroAnim playback.
//
//  It owns no SDL textures: the caller binds a HeroAnim* per battle position and
//  feeds it screen anchors each frame, then renders at anchor + offset.  That
//  keeps the pixmap/资源 side exactly where it is today (HeroAnim / Was /
//  AnimFactory) and leaves this file about timing only.
//
//   物攻  -> 冲上去(MoveIn) + Attack 一次性动作
//   物伤  -> 命中帧：目标 Hit + 伤害数字 + 扣血(onDamage) ，随后攻击者归位
//   法术  -> Magic 一次性动作
//   法伤  -> 命中帧：目标 Hit + 数字 + 扣血
//   死亡  -> Die 一次性动作 + onDeath
// ============================================================================

#include "BattleTypes.h"
#include "HeroAnim.h"
#include "MagicEffect.h"

#include <memory>
#include <functional>
#include <string>
#include <utility>
#include <vector>

class RichText;
class Image;

class ActionPlayer
{
public:
    // ---- 战斗喊话气泡（lua 对象\基类\状态.lua:176 添加喊话 + 辅助\精灵_喊话.lua）----
    //   文本：富文本，按 100 宽折行（lua GGE.文本(100, 200)）
    //   气泡：ui/hhk.png 九宫拉伸 (文本宽+10, 文本高+10)，边框 5（资源.lua 的 p1..p4=5）
    //   锚点：气泡【底边】贴精灵顶（lua 取高度() = 当前动作帧高，和血条同一基准）
    //   叠加：新的一条贴底，旧的往上排；累计超过 300px 的旧气泡开始淡出
    //   消失：存在 9 秒后按 300/秒 淡出，alpha 归零后移除
    void AddShout(int pos, const std::string& markup);
    void DrawShouts(SDL_Renderer* r);

    ~ActionPlayer();   // 气泡里的 RichText 是不完整类型，析构必须在 .cpp 里生成
    struct FloatText
    {
        int    pos   = 0;
        int    x     = 0;      // 生成时的屏幕锚点（Lua 数字钉在 self.xy，不跟着人跑）
        int    y     = 0;
        double value = 0;
        int    tag   = 0;      // 0 普通, 1 致命, 2 狂暴, -1 躲避
        float  life  = 0;
        float  maxLife = 3.0f;   // Lua _数字:更新 从起始点飘到 y>=180 才移除（约 1.6~1.8s）
    };

    void Reset();

    // 解绑所有单位精灵（重新编队前必须调用）：
    //   battleEnemies / summonActors 里是 unique_ptr，重新编队会把上一场的 HeroAnim 释放，
    //   而这里存的是裸指针 —— 不解绑就会访问已释放对象（0xC0000005 崩溃 / 看起来像卡死）。
    void ClearActors();

    // 阵亡标记：Lua 物攻.lua 末尾 if not 自己.是否死亡 then 跑回位置，死者不回位、也不换站立帧
    bool IsDead(int pos) const { return (pos >= 0 && pos < 31) && dead_[pos]; }

    void Bind(int pos, HeroAnim* anim);
    void SetHome(int pos, int x, int y);

    // 冲上去后停在离目标 attackGap 像素处（Lua 取攻击坐标 的 (距离 or 50)）
    void SetAttackGap(float px) { attackGap_ = (px > 4.0f) ? px : 4.0f; }

    // 战斗朝向：我方(1-10) / 敌方(11-20) 各一套
    void SetFacing(int allyDir, int enemyDir);

    // 技能特效：需要 renderer 才能懒加载 magic\\%04d.tca
    void SetRenderer(SDL_Renderer* r) { renderer_ = r; fx_.SetRenderer(r); }
    void SetEffectScale(float s) { fx_.SetScale(s); }
    // lua 法术.lua：全屏法术开关=false 时，五法改用 特效+10001 的逐目标版。
    void SetFullscreenMagic(bool on) { fullscreenMagic_ = on; }
    void DrawEffects(SDL_Renderer* r);        // 特效 + 常驻状态特效
    bool EffectBusy() const { return fx_.Busy(); }

    // 播放一批动作；sink 用于"命中帧才真正扣血"
    void Play(const std::vector<Action>& acts, IBattleSink* sink);

    // 战斗文字回调：每个动作轮到播放时把"谁对谁做了什么"（如「假人1 施放 催眠咒」）
    // 交给左下的聊天面板（main 里接 ChatBox::AddBattle）。空指针 = 不播报。
    void SetSayHandler(std::function<void(const std::string&)> f) { onSay_ = std::move(f); }
    void Update(float dt);

    bool Busy() const { return !steps_.empty(); }

    HeroAnim* Sprite(int pos);
    void DrawSprite(SDL_Renderer* r, int pos);
    // P5：按脚底 y 深度排序（小 y 先画），正在出手的攻击方最后画，避免攻击动作被目标挡住
    void DrawSpritesSorted(SDL_Renderer* r);
    // 深度顺序 + 单个战位绘制（底盘BUFF + 精灵）：给"名字要跟着自己那只一起排序"用
    void GetDrawOrder(std::vector<int>& out) const { BuildOrder(out); }
    // highlight=true 时在精灵画完后再整只高亮（lua 战斗对象:置高亮 的悬停效果）
    void DrawUnit(SDL_Renderer* r, int pos, bool highlight = false)
    {
        DrawBuffFx(r, pos, true);
        DrawSprite(r, pos);
        if (highlight)
        {
            HeroAnim* sp = Sprite(pos);
            if (sp) sp->RenderHighlight(r, home_[pos].x + (int)ox_[pos],
                                       home_[pos].y + (int)oy_[pos]);
        }
    }
    // 鼠标悬停命中：从最前排（最后绘制）往前找，按当前帧像素透明度判定
    //   对应 lua 战斗对象:消息事件 的 检查透明；返回战位，0=没命中
    int HitUnit(int x, int y) const;
    // 取精灵当前帧在屏幕上的几何（给头顶血条/蓝条定位用）
    //   cx         : 精灵水平中心
    //   top        : 帧矩形顶部 y
    //   contentTop : 帧内首个可见像素行（相对帧顶）
    bool SpriteBounds(int pos, int* cx, int* top, int* contentTop);
    // 自检用：当前帧原始尺寸与锚点（核对"宽度/缩放"问题）
    bool FrameInfo(int pos, int* w, int* h, int* kx, int* ky);
    int  HomeX(int pos) const { return (pos >= 0 && pos < 31) ? home_[pos].x : 0; }
    int  HomeY(int pos) const { return (pos >= 0 && pos < 31) ? home_[pos].y : 0; }
    int  OffsetX(int pos) const { return (pos >= 0 && pos < 31) ? (int)ox_[pos] : 0; }
    int  OffsetY(int pos) const { return (pos >= 0 && pos < 31) ? (int)oy_[pos] : 0; }

    const std::vector<FloatText>& Texts() const { return texts_; }

    // Lua 战斗状态:添加BUFF(id) -> effect/%04d.tca 常驻循环挂在目标身上
    //   状态层次（BUFF库）== 1 的 53 条画在【人物下面】（_downani），其余画在上面（_topani）
    struct BuffFx
    {
        int pos = 0;
        int id  = 0;
        bool under = false;           // true = 底层（跟随本人精灵之前绘制）
        std::unique_ptr<Was> was;
    };
    struct BuffAnim { int id = 0; std::vector<uint8_t> bytes; };   // 只缓存字节，每个目标各new一份 Was（Lua 每个对象各有一份动画）
    std::vector<BuffFx>   buffFx_;
    std::vector<BuffAnim> buffPool_;               // 按 id 缓存字节（同一状态多人各自一份播放实例）
    Was* GetBuffAnim(int id);
    void AddBuffFx(int pos, int id);
    void RemoveBuffFx(int pos, int id);
    void DrawBuffFx(SDL_Renderer* r, int pos, bool under);   // 按层次画某个位置的 BUFF

    // 全屏特效要按"屏幕中心 + 取全屏位置 的偏移"落点，所以播放器要知道窗口尺寸
    void SetScreenSize(int w, int h) { screenW_ = w; screenH_ = h; }

    // Lua 战斗状态:添加动画('add_hp' / 'add_mp') —— addon/<名字>.tca，1/20，顶层一次性
    bool PlayAddon(int pos, const char* name);   // 返回 true=动画确实播起来了（lua: if r then 动画音效）
#ifdef GDXY2_ENABLE_DEBUG_HOOKS
    // 自检用：直接挂一条 BUFF 循环特效（核对 effect/<id>.tca 素材来源）
    void DbgAddBuffFx(int pos, int id) { AddBuffFx(pos, id); }
    // 自检用：全量核对「解包 vs WDF」同名 effect/<id>.tca 是否同一份素材
    void DbgScanBuffFx();
#endif

private:
    enum StepKind { kWait = 0, kMoveIn, kMoveOut, kMovePair, kPlay, kPlayFinish, kHit, kDie, kRevive, kAddon, kMagic, kBuffAdd, kBuffDel, kShout, kSay };

    struct Step
    {
        StepKind          kind   = kWait;
        int               pos    = 0;
        int               target = 0;
        double            value  = 0;
        int               tag    = 0;
        float             t      = 0;
        float             dur    = 0;
        bool              started = false;
        bool              stuckLogged = false;   // 自检：GDXY2_STEPLOG 下这一步卡住只打印一次
        bool              magic  = false;
        bool              dodge  = false;
        bool              mp      = false;  // 蓝伤（扣魔法）：只出蓝色数字，不扣气血
        bool              dead   = false;   // 这一击打死目标：不播 hit，直接进 die
        bool              noAnim = false;   // 气血/魔法：只出数字，不播受击动作与音效
        int               fx     = 0;       // Lua 数据.特效：1=add_hp/add_mp 2=add_hpmp 0=不带特效
        float             until  = 1.0f;   // kPlay 播到该进度就出队（Lua: 0.7 掉血）
        int               effectId = 0;    // kPlay 用法术时：技能特效编号（0=不放）
        int               sfxId    = 0;    // kPlay 技能音效编号（Lua __res:技能音效(技能.特效)；
                                          // 0 = 与 effectId 相同；五法开关关时特效变 10505 音效仍是 0505）
        int               buffId   = 0;    // kBuffAdd/kBuffDel：BUFF 状态 id（Lua 添加BUFF 的 id）
        int               fullscreen = -1; // >=0 = 全屏特效档位（SkillFullscreen 的返回值）
        std::vector<int>  targets;         // 法术的全部目标位置（逐目标画特效）
        int               frameMs = 0;     // 本次动作的帧间隔（Lua 各 动作.lua 的 置帧率；0=不改）
        float             fromX  = 0.0f;   // kMoveIn 起始偏移（连击第二段起接着站，不回弹）
        float             fromY  = 0.0f;
        // ---- 冲刺 / 后撤（Lua 控制:动作_快速移动 + self.移动速度 = px/秒）----
        float             speed  = 1000.0f;// 移动速度：攻击方 1000、保护者 500（物攻.lua:23/28）
        float             gap    = -1.0f;   // 取攻击坐标的距离：默认 attackGap_，保护 25（物攻.lua:24）
        // ---- kMovePair：两个人同时走（Lua 保护是"攻击方和保护者一起 动作_快速移动"）----
        int               pos2   = 0;       // 第二个人（保护者）
        float             speed2 = 500.0f;
        float             gap2   = 25.0f;
        bool              pairHome = false; // true = 两人一起跑回各自战斗坐标（物攻.lua:134-139）
        float             fullX1 = 0.0f, fullY1 = 0.0f;   // kMovePair 里第一个人的终点偏移
        float             from2X = 0.0f, from2Y = 0.0f, full2X = 0.0f, full2Y = 0.0f;
        // ---- kPlay 起手同时触发的一次受击（物攻.lua:62-69 保护:播放战斗(目标.保护)）----
        int               sidePos = 0;      // >0 = 攻击动作一开始就让这个人播物伤
        double            sideValue = 0;
        int               sideTag = 0;
        bool              sideDefend = false;
        bool              sideDead = false;
        bool              sideVanish = false;
        bool              defend = false;  // 物伤.lua:37 —— 这一击被防御，播 动作_防御 而不是 动作_受击
        bool              vanish = false;  // 物伤.lua:60 —— 死后 2 秒从场上消失（自己.是否删除）
        HeroAnim::Action  anim   = HeroAnim::Action::Attack;
        std::string       text;            // kShout：喊话气泡的富文本（lua 回合数据 喊话 动作的内容）
    };

    // Lua 战斗数据:取攻击坐标 = 沿"自己→目标"方向，停在距目标 gap 像素处
    void AttackOffset(int from, int to, float& fx, float& fy, float gap = -1.0f) const;

    // 一次物伤结算（Lua 物伤.lua 的"出数字 + 受击/防御 + 死亡"三件事），
    // kHit 与"保护者抢位时的物伤"共用同一条路径。
    void ApplyHit(int pos, double value, int tag, bool defend, bool dead, bool vanish,
                  bool magic, int frameMs, bool dieNow);

    // 与 Lua 战场层 table.sort 相同的深度顺序（按 xy.y 升序，同 y 用位置号稳定）
    void BuildOrder(std::vector<int>& out) const;

    void Pop() { if (!steps_.empty()) steps_.erase(steps_.begin()); }

private:
    std::vector<Step>      steps_;
    IBattleSink*           sink_ = nullptr;
    std::function<void(const std::string&)> onSay_;   // 战斗文字 → 聊天面板
    bool dead_[31] = { false };
    std::vector<FloatText> texts_;

    // ---- 战斗喊话气泡（lua 辅助\精灵_喊话.lua 冒泡精灵 / 喊话精灵）----
    struct ShoutBubble
    {
        std::unique_ptr<RichText> rt;
        int   w  = 0, h = 0;    // 气泡尺寸 = 文本宽高 + 10
        float dt = 0.0f;        // 存活秒数（>9 开始淡出）
        float a  = 255.0f;      // 透明度（300/秒 递减）
        float off = 0.0f;       // 当前"底边高出精灵顶"的偏移（像素）
        float offT = 0.0f;      // 目标偏移（叠放出新气泡时重排）
        float up = 0.0f;        // 上浮小数累计（60px/秒）
    };
    std::vector<ShoutBubble> shouts_[31];
    Image* shoutBg_ = nullptr;   // ui/hhk.png（9 秒淡出共用一张）
    void UpdateShouts(float dt);
    void LayoutShouts(int pos);  // 按 lua 喊话精灵:添加 的重排规则算 offT
    HeroAnim*              anim_[31] = {};
    // 头顶血条/蓝条的竖向基准：每个位置只在首次取一次（站立帧），
    // 动画逐帧 keyY 不同，若每帧重算会上下跳
    int  barBaseTop_[31] = {};
    bool barBaseSet_[31] = {};
    SDL_Point              home_[31] = {};
    float                  ox_[31] = {};
    float                  oy_[31] = {};
    float                  fullX_[31] = {};   // 冲位向量（记下，归位时不受目标消失影响）
    float                  fullY_[31] = {};
    int                    lastAtk_ = 0;
    int                    lastTgt_ = 0;   // 连击：同一条物攻链的目标
    float                  attackGap_ = 50.0f;
    bool                   fullscreenMagic_ = true;   // __设置.全屏法术开关 ~= false
    // 消失倒计时：Lua 物伤.lua / 法伤.lua 死亡时 自己.是否删除 = os.time()+2，
    // 2 秒后从场上摘掉（0 = 没有待消失的单位）
    float                  hideT_[31] = {};
    SDL_Renderer*          renderer_ = nullptr;
    MagicEffect            fx_;
    int                    allyDir_  = 0;
    int                    enemyDir_ = 0;

    // ---- addon 顶层动画（add_hp / add_mp / defense …, Lua 战斗状态:添加动画）----
    //   一个名字下挂多条实例（对应 lua 每次 getani → tcp:取动画(1) 的新对象），
    //   这样两只单位同时播同一条 addon 时互不抢进度（各 1 倍速）。
    struct AddonFx { int pos = 0; std::string name; Was* was = nullptr; float t = 0.0f; };
    std::vector<AddonFx>   addonActive_;
    std::vector<std::pair<std::string, std::vector<std::unique_ptr<Was>>>> addonPool_;
    std::vector<std::string> addonMissing_;      // 解包不到的 addon 名字（别反复重试）
    Was*  LoadAddonInst(const char* name);       // 造一条新实例
    Was*  AcquireAddon(const char* name);        // 挑一条空闲实例（lua: 新动画对象）
    void  DrawAddons(SDL_Renderer* r);   // 需要时才由 DrawEffects 一并调

    int screenW_ = 1280;
    int screenH_ = 720;
};
