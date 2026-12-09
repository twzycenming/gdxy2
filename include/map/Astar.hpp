#pragma once
#include <cstdint>
#include <vector>
#include <queue>

namespace astar_ns {

struct Point  { int x, y; };
using PointI  = Point;

struct PointF { float x, y; };

enum : uint8_t {
    PASSABLE = 0,
    BLOCKED  = 1
};

enum : uint8_t {
    STATE_UNKNOWN = 0,
    STATE_PENDING = 1,
    STATE_CLOSED  = 2
};

struct Node {
    uint8_t  state  = STATE_UNKNOWN;
    uint32_t g      = 0;
    uint32_t h      = 0;
    uint32_t f      = 0;
    PointI   parent{-1, -1};
};

class Astar {
public:
    Astar() = default;
    bool Create(uint32_t w, uint32_t h);
    bool Create(uint32_t w, uint32_t h, const uint8_t* data, size_t len);
    bool LoadFromFile(const char* path);
    void Destroy();
    bool  CheckPoint(int x, int y) const;
    void  SetPoint(int x, int y, bool passable);
    bool  FillMap(const uint8_t* mask, size_t len, bool nonzeroIsBlocked = true);
    bool Find(PointI start, PointI goal);
    std::vector<PointI> GetPath() const;
    std::vector<PointF> GetPathWorld(float tileW, float tileH) const;

private:
    uint32_t dist(PointI a, PointI b) const;

    uint32_t m_W = 0, m_H = 0;
    std::vector<uint8_t> m_Data;
    std::vector<Node>    m_Nodes;

    PointI m_Start{-1,-1};
    PointI m_Goal {-1,-1};
    bool   m_Found = false;
};

} // namespace astar_ns
