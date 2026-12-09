#pragma once
// ============================================================================
//  SpeechBubble.h -- 地图（非战斗）喊话气泡
//
//  lua 口径（对象\基类\状态.lua:176 添加喊话 + 辅助\精灵_喊话.lua）：
//    · 服务端 角色\界面.lua:168-176 聊天_发送周围 —— 不在战斗时
//        self.rpc:添加喊话(self.nid, str) / self.rpn:添加喊话(self.nid, str)
//        → 客户端 通信\游戏.lua:236 RPC:添加喊话(nid, v) → __map:取对象(nid):添加喊话(v)
//      也就是说气泡是挂在"地图上的那个对象"身上的，谁在走、谁在跑，气泡就跟着谁走。
//    · 气泡外观/节奏与战斗里那套完全一致：ui/hhk.png 九宫拉伸（border 5）、
//      文本按 100 宽折行、气泡尺寸 (文本宽+10, 文本高+10)、底边贴精灵顶、
//      多条往上叠（新的贴底）、累计 >300px 的旧气泡提前淡出、9 秒后 300/秒 淡出。
//    · 这里的 height = lua 的 取高度()（动画 tcp.y）：脚底锚点到帧顶的距离。
//      由调用方在"说话那一刻"取一次（和 lua 冒泡精灵 初始化 里 self.y=对象高度 一致），
//      之后气泡跟着脚底锚点跑，不会因为逐帧 keyY 不同上下抖。
// ============================================================================

#include <SDL2/SDL.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

class RichText;
class Image;
class Was;

class SpeechBubble
{
public:
    ~SpeechBubble();          // 气泡里的 RichText 是不完整类型，析构在 .cpp 里生成
    void SetRenderer(SDL_Renderer* r) { renderer_ = r; }

    // 让 key 这个对象说一句（key 由调用方定义：英雄=1，NPC=1000+下标 …）
    //   feetX/feetY : 对象脚底锚点（世界像素坐标，和地图 sprite 的绘制点同一套）
    //   height      : lua 取高度()：脚底到帧顶
    void Say(long long key, int feetX, int feetY, int height, const std::string& markup);

    // ＧＭ 频道专用：不挂人身上，固定贴在屏幕顶部（Y=20）水平居中，
    //   背景走 assets/9368F59D.was（77x72 的红心金边气泡），同样九宫拉伸。
    void SayGm(const std::string& markup);

    // 每帧刷新脚底锚点 —— 跑动的角色/NPC 靠它跟随（气泡本身不重新排版）
    void SetFeet(long long key, int feetX, int feetY);

    void Forget(long long key);     // 对象离开视野/换图
    void Clear();
    void Update(float dt);

    // 世界像素 → 屏幕：和地图 sprite 的 sx/sy 同一套换算（sx = world - cam）
    void Draw(SDL_Renderer* r, int camX, int camY);

private:
    struct Item
    {
        std::unique_ptr<RichText> rt;
        int   w = 0, h = 0;      // 气泡尺寸 = 文本宽高 + 10
        int   hgt = 0;           // lua 取高度()（脚底 → 帧顶）
        float dt = 0.0f;         // 存活秒数（>9 开始淡出）
        float a  = 255.0f;       // 透明度
        float off = 0.0f;        // 当前"底边高出帧顶"的偏移
        float offT = 0.0f;       // 重排后的目标偏移
        float up = 0.0f;         // 上浮小数累计（60px/秒）
    };
    struct Anchor { int x = 0; int y = 0; };
    // ＧＭ 顶部气泡：屏幕固定坐标，不进 feet_/list_ 这套"挂人身上"的结构。
    //   队列显示：gm_.front() 是当前正在显示的那一条，淡出完才轮到下一条，
    //   所以不管连发多少条，屏幕上永远只有 1 个 ＧＭ 气泡。
    struct GmItem
    {
        std::unique_ptr<RichText> rt;
        int   w = 0, h = 0;      // 气泡尺寸（底图 1:1 平铺撑到这个大小）
        int   tw = 0, ty = 0;    // 文本宽 / 文本相对气泡顶边的偏移
        int   anim = -1;         // 这一条配哪只小精灵（gmAnims_ 下标，0~3）
        float dt = 0.0f;
        float a  = 255.0f;
    };
    void LoadGmBg();
    void LoadGmAnim();
    void StartGmAnim(GmItem& g);     // 给这一条随机挑一只小精灵并从第 0 帧开播
    void DrawGm(SDL_Renderer* r);
    void Layout(long long key);

    SDL_Renderer*                 renderer_ = nullptr;
    Image*                        bg_ = nullptr;   // ui/hhk.png（地图喊话，多个气泡叠着）
    Was*                          gmBg_ = nullptr; // assets/data/dbq/9368F59D.was（ＧＭ 气泡底图）
    std::vector<Was*>             gmAnims_;        // assets/data/dbq 下 4 只小精灵，随机轮换
    bool                          gmAnimTried_ = false;
    std::vector<GmItem>           gm_;             // ＧＭ 气泡队列：front 在显示，其余排队
    std::map<long long, Anchor>   feet_;
    std::map<long long, std::vector<Item>> list_;
};
