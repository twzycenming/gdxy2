#include "Astar.hpp"
#include <cmath>
#include <cstring>
#include <fstream>
#include <algorithm>
#include <queue>
#include <limits>

namespace astar_ns {

namespace {
inline bool InRange(int x, int y, uint32_t W, uint32_t H) {
    return x >= 0 && y >= 0 && (uint32_t)x < W && (uint32_t)y < H;
}
} // anon

uint32_t Astar::dist(PointI a, PointI b) const {
    uint32_t dx = (uint32_t)std::abs(a.x - b.x);
    uint32_t dy = (uint32_t)std::abs(a.y - b.y);
    uint32_t mx = std::max(dx, dy);
    uint32_t mn = std::min(dx, dy);
    return mx * 10u + mn * 4u;
}

bool Astar::Create(uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return false;
    m_W = w; m_H = h;
    m_Data.assign((size_t)w * h, PASSABLE);
    m_Nodes.assign((size_t)w * h, Node{});
    m_Start = m_Goal = {-1, -1};
    m_Found = false;
    return true;
}

bool Astar::Create(uint32_t w, uint32_t h, const uint8_t* data, size_t len) {
    if (!Create(w, h)) return false;
    if (!data || len != (size_t)w * h) return false;
    std::memcpy(m_Data.data(), data, len);
    return true;
}

bool Astar::LoadFromFile(const char* path) {
    std::ifstream f(path, std::ios::in | std::ios::binary);
    if (!f) return false;
    uint32_t w = 0, h = 0;
    f.read(reinterpret_cast<char*>(&w), sizeof(w));
    f.read(reinterpret_cast<char*>(&h), sizeof(h));
    if (!f || w == 0 || h == 0) return false;
    std::vector<uint8_t> buf((size_t)w * h);
    f.read(reinterpret_cast<char*>(buf.data()), (std::streamsize)buf.size());
    if (!f) return false;
    return Create(w, h, buf.data(), buf.size());
}

void Astar::Destroy() {
    m_Data.clear(); m_Nodes.clear();
    m_W = m_H = 0;
    m_Start = m_Goal = {-1, -1};
    m_Found = false;
}

bool Astar::CheckPoint(int x, int y) const {
    if (!InRange(x, y, m_W, m_H)) return false;
    return m_Data[(size_t)y * m_W + x] == PASSABLE;
}

void Astar::SetPoint(int x, int y, bool passable) {
    if (!InRange(x, y, m_W, m_H)) return;
    m_Data[(size_t)y * m_W + x] = passable ? PASSABLE : BLOCKED;
}

bool Astar::FillMap(const uint8_t* mask, size_t len, bool nonzeroIsBlocked) {
    if (!mask || len != (size_t)m_W * m_H) return false;
    for (size_t i = 0; i < len; ++i)
        m_Data[i] = (mask[i] != 0) == nonzeroIsBlocked ? BLOCKED : PASSABLE;
    return true;
}

bool Astar::Find(PointI start, PointI goal) {
    m_Found = false;
    m_Start = start; m_Goal = goal;

    if (!InRange(start.x, start.y, m_W, m_H) ||
        !InRange(goal.x,  goal.y,  m_W, m_H)) return false;

    std::fill(m_Nodes.begin(), m_Nodes.end(), Node{});
    if (m_Data[(size_t)start.y * m_W + start.x] == BLOCKED) return false;
    if (goal.x == start.x && goal.y == start.y) { m_Found = true; return true; }
    if (m_Data[(size_t)goal.y * m_W + goal.x] == BLOCKED) return false;

    auto idxOf = [&](int x, int y) { return (size_t)y * m_W + x; };
    struct OpenItem { uint32_t f; size_t idx; };
    struct Cmp { bool operator()(const OpenItem& a, const OpenItem& b) const { return a.f > b.f; } };
    std::priority_queue<OpenItem, std::vector<OpenItem>, Cmp> open;

    Node& startNode = m_Nodes[idxOf(start.x, start.y)];
    startNode.state = STATE_PENDING;
    startNode.g = 0;
    startNode.h = dist(start, goal);
    startNode.f = startNode.g + startNode.h;
    open.push({startNode.f, idxOf(start.x, start.y)});

    const int dx[8] = { -1, -1,  0,  1,  1,  1,  0, -1 };
    const int dy[8] = {  0, -1, -1, -1,  0,  1,  1,  1 };

    while (!open.empty()) {
        OpenItem cur = open.top(); open.pop();
        size_t ci = cur.idx;

        Node& c = m_Nodes[ci];
        if (c.state == STATE_CLOSED) continue;
        c.state = STATE_CLOSED;

        int cx = (int)(ci % m_W);
        int cy = (int)(ci / m_W);

        for (int k = 0; k < 8; ++k) {
            int nx = cx + dx[k];
            int ny = cy + dy[k];
            if (!InRange(nx, ny, m_W, m_H)) continue;

            size_t ni = idxOf(nx, ny);
            if (m_Data[ni] == BLOCKED) continue;
            if (dx[k] != 0 && dy[k] != 0) {
                if (m_Data[idxOf(cx + dx[k], cy)] == BLOCKED ||
                    m_Data[idxOf(cx, cy + dy[k])] == BLOCKED)
                    continue;
            }

            if (nx == goal.x && ny == goal.y) {
                m_Nodes[ni].parent = {cx, cy};
                m_Found = true;
                open = {};
                break;
            }

            uint32_t stepCost = (dx[k] != 0 && dy[k] != 0) ? 14u : 10u;
            uint32_t ng = m_Nodes[ci].g + stepCost;

            Node& nn = m_Nodes[ni];
            if (nn.state == STATE_UNKNOWN) {
                nn.state  = STATE_PENDING;
                nn.g      = ng;
                nn.h      = dist({nx, ny}, goal);
                nn.f      = nn.g + nn.h;
                nn.parent = {cx, cy};
                open.push({nn.f, ni});
            } else if (nn.state == STATE_PENDING && ng < nn.g) {
                nn.g      = ng;
                nn.f      = nn.g + nn.h;
                nn.parent = {cx, cy};
                open.push({nn.f, ni});
            }
        }
        if (m_Found) break;
    }
    return m_Found;
}

std::vector<PointI> Astar::GetPath() const {
    std::vector<PointI> path;
    if (!m_Found) return path;

    auto idxOf = [&](int x, int y) { return (size_t)y * m_W + x; };
    PointI cur = m_Goal;
    int guard = 0;
    const int MAX_ITER = (int)(m_W * m_H) + 8;

    while (guard++ < MAX_ITER) {
        if (!InRange(cur.x, cur.y, m_W, m_H)) break;
        path.push_back(cur);
        if (cur.x == m_Start.x && cur.y == m_Start.y) break;
        cur = m_Nodes[idxOf(cur.x, cur.y)].parent;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

std::vector<PointF> Astar::GetPathWorld(float tileW, float tileH) const {
    std::vector<PointF> wp;
    for (const PointI& c : GetPath())
        wp.push_back({ (float)c.x * tileW + tileW * 0.5f,(float)c.y * tileH + tileH * 0.5f });
    return wp;
}

} // namespace astar_ns
