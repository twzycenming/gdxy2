// ============================================================================
//  TeamFollow.cpp  --  共享折线 + 每节独立弧长进度（实现见头文件开头的口径说明）
// ============================================================================

#include "core/TeamFollow.hpp"

#include <algorithm>
#include <cmath>

namespace TeamFollow
{

// ================================ Trail ================================

void Trail::Clear()
{
    pts_.clear();
}

void Trail::Push(float x, float y, float minSeg)
{
    if (pts_.empty()) { pts_.push_back({ x, y }); return; }
    const float bx = pts_.back().first, by = pts_.back().second;
    const float dx = x - bx, dy = y - by;
    if (dx * dx + dy * dy >= minSeg * minSeg)
        pts_.push_back({ x, y });
}

float Trail::TotalLength(float headX, float headY) const
{
    if (pts_.empty()) return 0.0f;
    float len = 0.0f;
    for (size_t i = 1; i < pts_.size(); ++i)
    {
        const float dx = pts_[i].first - pts_[i - 1].first;
        const float dy = pts_[i].second - pts_[i - 1].second;
        len += std::sqrt(dx * dx + dy * dy);
    }
    const float dx = headX - pts_.back().first;
    const float dy = headY - pts_.back().second;
    len += std::sqrt(dx * dx + dy * dy);
    return len;
}

bool Trail::PointAt(float arc, float headX, float headY, float& outX, float& outY) const
{
    if (pts_.empty()) { outX = headX; outY = headY; return false; }
    if (arc <= 0.0f) { outX = pts_[0].first; outY = pts_[0].second; return true; }

    float cx = pts_[0].first, cy = pts_[0].second;
    float cum = 0.0f;
    for (size_t i = 1; i < pts_.size(); ++i)
    {
        const float ax = pts_[i].first, ay = pts_[i].second;
        const float dx = ax - cx, dy = ay - cy;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len > 1e-4f && cum + len >= arc)
        {
            const float t = (arc - cum) / len;
            outX = cx + dx * t; outY = cy + dy * t;
            return true;
        }
        cum += len; cx = ax; cy = ay;
    }
    // 最后一段：队尾采样点 → 队长当前位置
    const float dx = headX - cx, dy = headY - cy;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len > 1e-4f && cum + len >= arc)
    {
        const float t = (arc - cum) / len;
        outX = cx + dx * t; outY = cy + dy * t;
        return true;
    }
    outX = headX; outY = headY;
    return false;
}

bool Trail::Project(float headX, float headY, float x, float y,
                    float& outArc, float& outDist) const
{
    if (pts_.empty()) { outArc = 0.0f; outDist = 0.0f; return false; }

    float cum = 0.0f, bestD2 = 1e18f, bestArc = 0.0f;
    float cx = pts_[0].first, cy = pts_[0].second;

    auto probe = [&](float ax, float ay) {
        const float dx = ax - cx, dy = ay - cy;
        const float len2 = dx * dx + dy * dy;
        const float len = std::sqrt(len2);
        float t = 0.0f;
        if (len2 > 1e-6f) t = ((x - cx) * dx + (y - cy) * dy) / len2;
        t = std::max(0.0f, std::min(1.0f, t));
        const float px = cx + dx * t, py = cy + dy * t;
        const float d2 = (x - px) * (x - px) + (y - py) * (y - py);
        if (d2 < bestD2) { bestD2 = d2; bestArc = cum + len * t; }
        cum += len; cx = ax; cy = ay;
    };

    for (size_t i = 1; i < pts_.size(); ++i)
        probe(pts_[i].first, pts_[i].second);
    probe(headX, headY);

    outArc  = bestArc;
    outDist = std::sqrt(bestD2);
    return true;
}

float Trail::Trim(float headX, float headY, float keepLen)
{
    if (pts_.size() < 2) return 0.0f;
    float dropped = 0.0f;
    while (pts_.size() >= 2)
    {
        if (TotalLength(headX, headY) <= keepLen) break;
        const float dx = pts_[1].first - pts_[0].first;
        const float dy = pts_[1].second - pts_[0].second;
        dropped += std::sqrt(dx * dx + dy * dy);
        pts_.erase(pts_.begin());
    }
    return dropped;
}

// ================================ Follower ================================

bool Follower::Update(const Trail& trail, float headX, float headY, bool leaderMoving,
                      float lag, float lagMin, float dt,
                      float speedFollow, float speedRun,
                      float& px, float& py, float& mx, float& my, const char*& mode,
                      float& outArc, float& outDist, float& outQx, float& outQy,
                      float& outDirX, float& outDirY, bool& outMoving,
                      const ClearCheck& clearCheck)
{
    mx = my = 0.0f;
    mode = "站住";
    const float SNAP_TOL = 30.0f;      // 垂距小于它就算"已经踩在折线上"
    const float DIR_PROBE = 8.0f;      // 切线基准长度（像素）：比一帧位移大得多，方向才不抖
    // 收拢下限必须按节号递增（调用方给 teamSlot × 最小间距），否则全队收到同一个值 → 叠在一起
    const float MIN_LAG = (lagMin > 1.0f && lagMin <= lag) ? lagMin : (lag > 1.0f ? lag * 0.4f : 0.0f);

    // ---- 朝向采样：给一个可靠的单位向量（朝向永远只由这里写）----
    float dX = 0.0f, dY = 0.0f;        // 本帧新采到的朝向（0,0 = 本帧没走、沿用旧值）
    auto probeDir = [&](float fromX, float fromY) {
        const float l = std::sqrt(fromX * fromX + fromY * fromY);
        if (l > 0.05f) { dX = fromX / l; dY = fromY / l; }
    };

    const float total = trail.TotalLength(headX, headY);
    float projArc = 0.0f, dist = 0.0f;
    const bool hasProj = trail.Project(headX, headY, px, py, projArc, dist);
    outArc = projArc;
    outDist = dist;

    // ---- 落后量的收放：队长在走 = 满额；队长停下 = 每帧把欠的那段还一点，收拢到 MIN_LAG ----
    //   对应 §4.3-3「停下再跑，队伍一格格收拢、间距变小」（原作是时间延迟，队友会继续走完自己那段）
    //   收拢下限按"节号 × 最小间距"给（MIN_LAG），只缩间距、绝不缩到 0 —— 缩到 0 就是全队叠在一起。
    if (leaderMoving)
    {
        // 队长重新起步：不瞬间恢复满额（那会让目标位置一帧后退一大截、整队定住不动），
        // 而是按自身走速把落后量慢慢涨回去 —— 视觉上就是每节依次延迟起步（§4.3 按 Lorder 延迟）
        if (lagNow < MIN_LAG) lagNow = MIN_LAG;
        if (lagNow < lag)
        {
            lagNow += speedFollow * dt;
            if (lagNow > lag) lagNow = lag;
        }
        else if (lagNow > lag) lagNow = lag;
    }
    else
    {
        if (lagNow <= 0.0f || lagNow > lag) lagNow = lag;      // 刚停下：从满额开始收
        lagNow -= speedFollow * dt;
        if (lagNow < MIN_LAG) lagNow = MIN_LAG;
    }

    // ---- 收尾：统一写"朝向 / 是否在走 + 余温"----
    //  outMoving 带 0.15s 余温：队长在走 → 一直是走；队长刚停、队友还在收拢（走走停停）
    //  也不会 Run/Stand 逐帧互切（那就是"动画闪"的第二个来源）。
    auto finish = [&](bool ret) -> bool {
        if (dX != 0.0f || dY != 0.0f)
        {
            // ① 航向低通：把折线在顶点处的方向毛刺（±20° 抖动）抹掉
            if (!hasFace) { hdgX = dX; hdgY = dY; }
            else
            {
                hdgX = hdgX * 0.75f + dX * 0.25f;
                hdgY = hdgY * 0.75f + dY * 0.25f;
                const float l = std::sqrt(hdgX * hdgX + hdgY * hdgY);
                if (l > 0.05f) { hdgX /= l; hdgY /= l; }
            }
            // ② 迟滞：与当前面向相差不到 30° 就不转 —— 否则压在 22.5° 分界线上会 5↔2 狂跳
            if (!hasFace) { dirX = hdgX; dirY = hdgY; hasFace = true; }
            else
            {
                const float faceA = std::atan2(dirY, dirX);
                const float hdgA  = std::atan2(hdgY, hdgX);
                float diff = hdgA - faceA;
                while (diff >  3.14159265f) diff -= 6.28318531f;
                while (diff < -3.14159265f) diff += 6.28318531f;
                if (std::fabs(diff) > 0.5235988f) { dirX = hdgX; dirY = hdgY; }   // 30°
            }
        }
        outDirX = dirX; outDirY = dirY;
        // ★ 不能用 leaderMoving 单独判"在走"：队长在走、而本节已经站到自己的队形位置
        //   （arc > target 的"站住"分支）时，本节位置一帧都不动，以前这里照样刷新余温，
        //   于是人物站着却一直播跑步动作（实测就是"卡在屏幕边缘原地跑"）。
        //   只有本帧真的有位移、或采到了朝向，才算在走。
        if ((mx * mx + my * my) > 0.25f || (dX != 0.0f || dY != 0.0f))
            runHold = 0.15f;
        else
        {
            runHold -= dt;
            if (runHold < 0.0f) runHold = 0.0f;
        }
        outMoving = (runHold > 0.0f);
        return ret;
    };

    // ---- 并队（还没踩到折线上）----
    if (!onTrail)
    {
        const bool trailReady = (hasProj && total >= lag + 6.0f);

        // 队形点：轨迹够长 → 折线上"离队长 lag"处；轨迹不够长 → 队长身后 lag。
        //   后者必须有：队长在跟随态下要求英雄在 96px 内才起步（UpdateNpc），
        //   队员若站着等轨迹成型，就成了"队长等人、人等轨迹"的死锁。
        float qx = headX, qy = headY;
        const float dLeader = std::sqrt((headX - px) * (headX - px) + (headY - py) * (headY - py));
        if (trailReady)
        {
            trail.PointAt(total - lag, headX, headY, qx, qy);
        }
        else if (dLeader > lag + 2.0f)
        {
            qx = headX + (px - headX) / dLeader * lag;
            qy = headY + (py - headY) / dLeader * lag;
        }
        else
        {
            qx = px; qy = py;                    // 已经比队形位置更近：原地等它走开
        }
        outQx = qx; outQy = qy;
        mode = "并队";

        // 已经踩上折线且轨迹够长：直接入队，用投影弧长当起点
        if (trailReady && dist <= SNAP_TOL)
        {
            onTrail = true;
            arc = projArc;
            return finish(true);
        }

        const float dx = qx - px, dy = qy - py;
        const float d  = std::sqrt(dx * dx + dy * dy);
        if (d <= 2.0f)
        {
            onTrail = true;
            arc = (total > lag) ? (total - lag) : 0.0f;
            return finish(true);
        }
        probeDir(dx, dy);                        // 并队时的朝向 = 冲向队形点
        if (!clearCheck(px, py, qx, qy)) return finish(false);   // 挡墙：交调用方 A* 到 (qx,qy)
        const float step = speedRun * dt;
        if (d <= step)
        {
            mx = dx; my = dy;
            px = qx; py = qy;
            onTrail = true;
            arc = (total > lag) ? (total - lag) : 0.0f;
        }
        else
        {
            mx = dx / d * step; my = dy / d * step;
            px += mx; py += my;
        }
        return finish(true);
    }

    // ---- 蛇形推进：绝对弧长单调向前，目标 = 总长 - 应落后量 ----
    const float target = total - lagNow;
    if (arc > target + 0.5f)
    {
        // 已经比自己的队形位置更靠前（队长刚起步/刚停下收拢过）：站住等它把距离拉回来，绝不后退
        mode = "站住";
        outArc = arc; outDist = 0.0f;
        return finish(true);
    }
    const float lack = target - arc;
    if (lack <= 0.5f)
    {
        mode = "站住";
        outArc = arc; outDist = 0.0f;
        return finish(true);
    }

    // 同速推进 → 站位稳定；落后多才提速追（最多跑到跑速）
    float speed = speedFollow;
    if (lack > 36.0f) speed = std::min(speedRun, speedFollow + lack * 1.2f);
    float adv = speed * dt;
    if (adv > lack) adv = lack;
    arc += adv;

    float nx = px, ny = py;
    trail.PointAt(arc, headX, headY, nx, ny);
    mx = nx - px; my = ny - py;
    // 位移异常（换图/被瞬移/弧长被裁到身后）：退出队形，下一帧重新并队，避免一帧跨几十像素
    if (mx * mx + my * my > 60.0f * 60.0f)
    {
        onTrail = false;
        arc = 0.0f;
        mx = my = 0.0f;
        mode = "并队";
        return finish(true);
    }
    px = nx; py = ny;

    // 朝向 = 折线在本节前方的切线（arc → arc+DIR_PROBE）。不要用 mx/my：
    //   一帧位移可能只有零点几像素，符号一抖"左/右、上/下"就互闪（shifted 版本的实测闪屏）。
    {
        float probe = arc + DIR_PROBE;
        if (probe >= total) probe = total - 0.5f;
        if (probe <= arc) probe = arc;
        float ax = nx, ay = ny;
        if (probe > arc) trail.PointAt(probe, headX, headY, ax, ay);
        probeDir(ax - nx, ay - ny);
        if (dX == 0.0f && dY == 0.0f)               // 切线退化（折线到头）：朝队长方向
            probeDir(headX - nx, headY - ny);
        if (dX == 0.0f && dY == 0.0f)               // 还不行就用本帧位移兑底
            probeDir(mx, my);
    }

    mode = "跟随";
    outArc = arc;
    outDist = 0.0f;
    return finish(true);
}

} // namespace TeamFollow
