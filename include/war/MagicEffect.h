#pragma once
// ============================================================================
//  MagicEffect.h  --  技能特效播放层（纯 C++，无 Lua）
//
//  对照 Lua 客户端（战斗/动作/法术.lua）：
//
//    单/多目标（技能.全屏 == nil）：
//        self.动画:播放():置帧率(1 / 20)
//        for i, v in pairs(self.目标) do
//            self.动画:显示(v.x, v.y)        -- 同一份动画，在【每个目标】各画一次
//        end
//      => 一个 Was，多个绘制点（不是每个目标一份动画）
//
//    全屏（技能.全屏 = 0/1/2）：
//        local x, y = 战场层:取全屏位置(技能.全屏)   -- 0=(400,300) 1=(235,320) 2=(595,345)
//        local tcp = self.动画.资源                  -- 注意是 tcp【表头】，不是当前帧
//        self.动画:置中心(-tcp.x + w - x, -tcp.y + h - y)
//        显示(0, 0)                                  -- 只画一份，居中在 (x,y)
//
//  GGE 动画.lua:105-135 的实际算法：
//        显示(x,y) → 置坐标(x - 置中心, y - 置中心) → 逐帧精灵按【帧内 key】再偏一次
//      把 法术.lua 的 置中心 代入后等价于：
//        top-left = (x,y) - 表头(width//2, height//2) + (表头key - 帧key)
//      也就是「表头那张 width×height 的画布中心钉在 (x,y)，每帧按 key 差摆进画布」。
//      所以逐帧 w/h、逐帧 key 都【不能】拿来做锚点，否则 5 法这种逐帧尺寸从
//      259x85 长到 640x479 的素材会一帧一跳（FrameCenter 的老毛病）。
//      1~4 法逐目标播，Lua 不置中心 = 纯帧内 key ←→ Anchor::FrameKey，本来就是对的。
//
//  资源实测（2026-11-11 / 2026-11-14）：
//    · WDF 里特效的名字不带 "magic\" 前缀，直接是 "0801.tca"（4 位补零）
//    · .tca 与 .tcp 同结构（WAS_HEADER），可被 Was 直接加载
//    · 帧率 1/20（50ms），非循环，播完即结束
//    · 单目标特效锚点用逐帧 key（Anchor::FrameKey），与 Lua 的 显示(x,y) 一致
//    · 全屏特效逐帧尺寸变化极大（0805：259x85 → 640x479），必须按 tcp 表头画布定位
//
//  并发：Lua 的 战场层:添加技能 是【列表】，多份动画可同时播；
//        这里 pool_ 里同 id 可以并存多份 Was，各自独立播放（互不抢帧）。
// ============================================================================

#include <SDL2/SDL.h>
#include <memory>
#include <vector>

#include "Was.h"

class MagicEffect
{
public:
    void SetRenderer(SDL_Renderer* r) { renderer_ = r; }
    void SetScale(float s) { scale_ = (s > 0.1f) ? s : 1.0f; }
    float Scale() const { return scale_; }

    // 逐目标：同一份动画在 spots 里的每个坐标各画一次
    // （x,y 是目标脚下坐标，即单位 sprite 的锚点；已 vanish 的点请勿传）
    bool Start(int id, const std::vector<SDL_Point>& spots);
    bool Start(int id, int x, int y);                 // 单目标便捷入口
    // 全屏（捕捉.lua 那种"置中心(-x-50,-y)"）：帧内 key 钉在 (cx,cy)
    bool StartCentered(int id, int cx, int cy);
    // 法术全屏（法术.lua:60-66）：tcp 表头画布的中心钉在 (cx,cy)，逐帧按 key 差摆位。
    // scale：素材画布是给 640x480 战场画的，窗口不是 640 宽时按 screenW/640 等比放大，
    //        否则 800x600 下这块 640x479 的画布比拉伸后的背景小一圈。
    bool StartCanvasCentered(int id, int cx, int cy, float scale = 1.0f);

    void Clear();
    // 离开战斗：释放 pool_ 里已建好的特效纹理（下一场按需重载）
    void ReleaseCache();
    void Update();
    void Draw(SDL_Renderer* r);

    bool Busy() const { return !active_.empty(); }
    int  ActiveCount() const { return (int)active_.size(); }
    int  CurrentId() const { return active_.empty() ? 0 : active_.front().e->id; }

    // 调试用（取最先生效的那一份）
    int  FrameIndex() const;
    int  FrameTotal() const;

private:
    struct Entry
    {
        int  id    = 0;
        int  state = 0;                 // 0=未载 1=可用 2=确认无资源
        bool full  = false;             // 用的是 magic/fullscreen/<id>.tca 那份（1705 专用大图）
        bool inUse = false;             // 正在播（同一 id 可并存多份）
        std::unique_ptr<Was> was;
    };

    struct Instance
    {
        Entry*                  e = nullptr;
        std::vector<SDL_Point>  spots;
        bool                    centered = false;
        float                   sc = 1.0f;
    };

    Entry* Acquire(int id, bool wantFull);   // 找一份空闲的；没有就新载一份
    Entry* Load(int id, bool wantFull);

private:
    SDL_Renderer* renderer_ = nullptr;
    std::vector<std::unique_ptr<Entry>> pool_;
    std::vector<Instance> active_;
    float scale_ = 1.0f;
};
