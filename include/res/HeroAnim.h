#pragma once
#include <SDL2/SDL.h>
#include <memory>
#include "Was.h"

struct HeroAnim
{
    enum class Action {
        Stand, Run, Walk,               // 平时循环动作
        Guard, Attack, Magic, Rush,     // 战斗：待战/攻击/施法/返回
        Hit, Defend, Die,               // 被击/防御/死亡
        Count
    };

    Was     anims[(int)Action::Count];
    // 站姿共享动画：地图静态 NPC / 活动怪同外形同朝向共用一份纹理，
    // 避免场上几百只同模型 NPC 各自重复载入 stand.tcp。
    std::shared_ptr<Was> sharedStand;
    uint8_t has[(int)Action::Count] = {};   // 0=未加载, 1=已加载, 2=确认无此资源
    bool    loopable[(int)Action::Count] = {};
    bool    battleLoaded = false;           // 战斗动作是否已全部就绪
    int     preloadIdx = 0;                 // 分帧加载进度

    SDL_Renderer* mRenderer = nullptr;      // 保存环境，供懒加载用
    int           mCharId   = 0;
    uint32_t      mDye      = 0;            // 0=不染色；否则传 lua 的 .pp 方案值
    std::vector<uint8_t> mPpText;           // shape/char/<外形>/00.pp 原文

    Action current  = Action::Stand;
    Action prevLoop = Action::Stand;        // 一次性动作播完后回到的循环动作
    bool   oneShot  = false;                // 是否正在播一次性动作
    int    direction = 0;
    int    battleDir8 = -1;                 // 0-7 八方向朝向（-1=不启用折算）
    bool   holdOneShot = false;             // 一次性动作播完定在末帧（死亡用）
    bool   loaded   = false;
    bool   battleLite = false;   // 战斗懒加载模式（见 InitBattleLite）
    bool   ignoreTransform = false;          // 不参与世界层缩放

    HeroAnim() = default;
    // 帧纹理是裸指针，拷贝会导致二次释放，所以禁止拷贝
    HeroAnim(const HeroAnim&)            = delete;
    HeroAnim& operator=(const HeroAnim&) = delete;

    // ==================== 动作名称 ====================
    static const char* ActionName(Action a);

    // ==================== 缺资源回落规则 ====================
    // rush→guard，其他战斗动作→guard，guard→stand，die→stand
    Action Fallback(Action a) const;

    // ==================== 加载：只载三件套，战斗动作不载 ====================
    int  CharId() const { return mCharId; }   // sound/char/<id>/<act>.wav

    // standOnly=true：地图上的静态 NPC / 活动怪只载站姿，跑/走等动作按需再载。
    // dye != 0 时按 lua 动作:置调色(shape/char/<外形>/00.pp, dye) 给所有动作换调色板。
    // 传 0 表示不染色（普通 NPC / 英雄）。
    bool LoadFromMemory(SDL_Renderer* r, int charId, bool standOnly = false, uint32_t dye = 0);

    // ==================== 分帧加载战斗动作 ====================
    // 每帧调一次，每次加载一个 .tcp；全部就绪返回 true
    bool PreloadBattleActionsStep(SDL_Renderer* r);

    // 战斗懒加载模式：只装「真会用到」的起手动作（guard/attack/rush/hit/die），
    //   不装地图才用的 run/walk/stand，也不预装 magic/defend —— 单场战斗 8 只怪时
    //   光这三套就能省几十 MB；缺的动作在第一次 Play/PlayOnce 时才补载。
    bool InitBattleLite(SDL_Renderer* r, int charId, uint32_t dye = 0);
    bool IsBattleLite() const { return battleLite; }

    // 一次性全部加载（loading 画面里用，会阻塞）
    void PreloadBattleActions();

    // ==================== 离开战斗：释放战斗动作 ====================
    void ReleaseBattleActions();

    // ==================== 单个动作加载（带防重试） ====================
    void LoadAction(SDL_Renderer* r, int charId, Action a);

    // ==================== 当前动作（带回落实兜底） ====================
    Was* CurrentWas();

    // ==================== 方向控制 ====================
    void SetDirection(int d);
    // 战斗朝向：d8 为八方向索引（0右下 1左下 2左上 3右上 4下 5左 6上 7右）
    // 每个动作按自己的方向组数折算（Lua 动画.lua _角度算方向）
    void SetBattleDir8(int d8);
    int  DirFor(Was* w) const;
    int  GetDirection() const;
    int  GetDirectionCount();
    // 诊断：打印各动作的方向组数（GDXY2_LOADDBG）
    void DebugCounts(const char* tag);

    // ==================== 循环动作（Stand/Run/Walk/Guard） ====================
    void Play(Action a);

    // ==================== 一次性动作（attack/magic/rush/hit/defend/die） ====================
    // backTo：播完后回到的循环动作（战斗中传 Guard）
    void PlayOnce(Action a, Action backTo = Action::Guard);
    // 播完停在末帧，不回 guard（Lua 动作_死亡：置模型(die) + 不设回 guard 的停止事件）
    void PlayOnceHold(Action a);

    // ==================== 更新 ====================
    // 返回 true 表示一次性动作刚播完（战斗系统可在此结算伤害）
    bool Update();

    bool IsPlayingOnce() const;
    bool IsReady() const;
    bool IsBattleReady() const;

    // ==================== 渲染 ====================
    void Render(SDL_Renderer* r, int x, int y);
    void RenderAlpha(SDL_Renderer* r, int x, int y, unsigned char alpha);   // 指定整体透明度绘制（被遮罩挡住时淡出用）
    // 悬停高亮：对当前动作帧整只精灵高亮（lua 战斗对象:置高亮）
    void RenderHighlight(SDL_Renderer* r, int x, int y, unsigned char strength = 110);
    // 悬停命中：当前帧像素透明度（lua 检查透明）；(x,y)=精灵锚点，(mx,my)=鼠标世界坐标
    bool HitTest(int x, int y, int mx, int my) const;
    // ==================== 是否参与世界层缩放 ====================
    // on=true：英雄动画保持原始尺寸，只按变换后的锚点平移（其余动画仍随地图缩放）
    void SetIgnoreTransform(bool on);
};
