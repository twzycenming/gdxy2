#pragma once
// ============================================================================
//  TeamFollow.hpp  --  组队跟随（蛇形）：共享折线 + 每节独立弧长进度
//
//  原作口径（assets\组队跟随逻辑实现\镜头与组队跟随逻辑分析.md §4）：
//    · 队长一次寻路，全队共用同一条折线（tracks）；队友不重新寻路；
//    · 队友 = "队长折线砍掉前 off 段的切片"，off = Lorder × 每节间距；
//    · 每一节各自按自己的 speed 沿自己的切片推进 —— 于是出现三个蛇形特征：
//        ① 拐弯踩队长的折线，不从内侧抄近路；
//        ② 队长折返时，队友要先把旧段走完才折返（三角形绕行），不会瞬间掉头；
//        ③ 队长停下后，队友继续把自己欠的那段走完 → 队伍一格格收拢、间距变小。
//
//  本作的"队长"是自主游荡的模拟玩家（每到一个路点就重算 A*，没有"一次点击的整条 tracks"）。
//  对应做法：把队长实际走过的折线逐帧采成轨迹（面包屑），
//  每一节保存"自己在折线上走了多远"的绝对弧长 arc（单调递增、绝不回退），
//  目标弧长 = 轨迹总长 - 应落后量；位置永远由 arc 在折线上取点。
//  这样既等价于"共享 tracks 的切片"，又天然满足上面三条，且不会在折返处算错/瞬移。
//
//  为什么不能用"每帧把位置投影回折线再取落后点"：
//    队长折返后折线自身重叠，同一个点会对应两个弧长（去程/回程），
//    投影结果会在两者之间跳，队员就会一帧向前一帧向后，正是"路径很乱"的来源。
// ============================================================================

#include <functional>
#include <utility>
#include <vector>

namespace TeamFollow
{

// 视线检测（挡墙回调）：并队时用来决定"直走"还是"交回去寻路"。由调用方传（地图/格子数据都在调用方手里）
using ClearCheck = std::function<bool(float x0, float y0, float x1, float y1)>;

// 队长走过的一条折线：pts_ 从旧到新；"队长当前位置"不存点里，由调用方每帧把实时坐标传进来当折线头。
class Trail
{
public:
    void   Clear();
    bool   Empty() const { return pts_.empty(); }
    size_t Size()  const { return pts_.size(); }

    // 压采样点：与上一个采样点间距 >= minSeg 才压（抽稀，避免折线过密）
    void   Push(float x, float y, float minSeg = 3.0f);

    // 折线总长（队首 → … → 队长当前位置）
    float  TotalLength(float headX, float headY) const;

    // 从队首量 arc 像素处的点（arc<=0 = 队首；超过总长 = 队长当前位置）
    bool   PointAt(float arc, float headX, float headY, float& outX, float& outY) const;

    // 把一个点投影到折线：返回从队首量的弧长，outDist = 到折线的垂距
    bool   Project(float headX, float headY, float x, float y, float& outArc, float& outDist) const;

    // 丢队首（轨迹太长时）。返回丢掉的长度 —— 各节的绝对弧长要同步减掉这么多
    float  Trim(float headX, float headY, float keepLen);

private:
    std::vector<std::pair<float, float>> pts_;
};

// 队伍里的一节（跟随者的跟随状态）。英雄和一起来的假人各持有一个。
struct Follower
{
    float arc    = 0.0f;     // 已沿折线走到的绝对弧长（从折线队首量；只增不减）
    float lagNow = 0.0f;     // 当前应落后量：队长走起来 = 满额，队长停下会慢慢收拢
    bool  onTrail = false;   // 是否已并入折线（false = 还在并队）

    // ---- 朝向/动作的稳定化状态（解决"队友跑起来脸朝左朝右狂闪"）----
    //   朝向不能拿"每帧位移"算：本节速度 ≈ 队长速度，一帧只走 0.5~2.5px，
    //   再叠上"跟随/站住"逐帧切换，位移向量符号会来回抖，方向就一帧一个样。
    //   做法：取折线在本节前方的切线当"候选航向" → 航向做低通（去抖）→ 与当前面向比较，
    //   偏差超过 30° 才真的转过去（8 方向量化本来就是 45° 一格，30° 迟滞足够）。
    float dirX   = 0.0f;     // 面向（单位向量；0,0 = 还没定过）
    float dirY   = 0.0f;
    float hdgX   = 0.0f;     // 低通后的实际航向（判断"是不是真的转够了"用）
    float hdgY   = 0.0f;
    bool  hasFace = false;
    float runHold = 0.0f;    // "看起来在走"的余温：走动后保留 0.15s，避免 Run/Stand 逐帧互切闪屏

    void Reset() { arc = 0.0f; lagNow = 0.0f; onTrail = false; dirX = 0.0f; dirY = 0.0f;
                   hdgX = 0.0f; hdgY = 0.0f; hasFace = false; runHold = 0.0f; }
    void ShiftArc(float dropped) { arc -= dropped; if (arc < 0.0f) arc = 0.0f; }

    // 每帧驱动这一节。
    //   leaderMoving : 队长这一帧有没有真的在走（停下时用来收拢队形）
    //   lag          : 本节应落后量（= 节号 × 每节间距）
    //   lagMin       : 收拢下限（= 节号 × 最小间距）。队长停下时 lagNow 从 lag 收到 lagMin 就停，
    //                  绝不收到 0 —— 否则全队一起叠到队长身上（实测过，#2~#5 坐标完全相同）
    //   返回 false   : 并队时视线被墙挡住，调用方用 A* 走到 (outQx,outQy) 再接着走
    //   输出 mx/my   : 本帧实际位移；mode = 跟随/并队/站住；outArc/outDist 供日志核对
    //   输出 outDirX/outDirY : 本节的朝向（单位向量，已做稳定化；0,0 = 无）
    //   输出 outMoving       : 这一帧是否应播"跑"（带 0.15s 余温，不再 Run/Stand 互闪）
    bool Update(const Trail& trail, float headX, float headY, bool leaderMoving,
                float lag, float lagMin, float dt,
                float speedFollow, float speedRun,
                float& px, float& py, float& mx, float& my, const char*& mode,
                float& outArc, float& outDist, float& outQx, float& outQy,
                float& outDirX, float& outDirY, bool& outMoving,
                const ClearCheck& clearCheck);
};

}
