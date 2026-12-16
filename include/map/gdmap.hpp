#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include "gdxy2.hpp"
#include <SDL2/SDL.h>

class GDMap
{
public:
    struct MaskInfo
    {
        int32_t  id = 0;
        uint32_t offset = 0;
        uint32_t size = 0;
        int32_t  x = 0, y = 0;
        uint32_t width = 0, height = 0;
        // 每 10 像素一列的排序点（世界 Y），对齐 lua 地图/遮罩.lua 的 pos / 排序点：
        //   取该列第一个 alpha==1 的像素行（没有则退回遮罩底边 m.y+height）。
        std::vector<int32_t> sortYs;
        bool sortReady = false;
    };
    struct BlockInfo
    {
        std::vector<int> ownMasks;
        uint32_t jpegOffset = 0;
        uint32_t jpegSize = 0;
        bool     hasJpeg = false;
        bool     isPng = false;     // lua 新版地图的块图是 PNG（tag "GNP\0"），老图是 JPEG（tag "GEPJ"）
        uint8_t  cells[12 * 16];
        bool     hasCells = false;
    };
    static const int BLOCK_WIDTH  = 320;
    static const int BLOCK_HEIGHT = 240;
    std::string path;
    std::string flag;
    int32_t  width = 0;
    int32_t  height = 0;
    int32_t  rowNum = 0;
    int32_t  colNum = 0;
    int32_t  blockNum = 0;
    int32_t  cellRowNum = 0;
    int32_t  cellColNum = 0;
    std::vector<uint32_t> blockOffset;
    std::vector<MaskInfo> masks;
    std::vector<BlockInfo> blocks;
    GDMap() = default;
    void init(const std::string& mapPath, SDL_Renderer* renderer);
    SDL_Texture* getMap(int i);
    SDL_Texture* getMask(int i);
    // 遮罩在 worldX 这一列的排序点（世界 Y）：目标脚底 Y < 它 → 目标在遮罩「后面」，遮罩要画在目标之上
    int GetMaskSortYWorld(int i, int worldX);
    // 【语义】本函数名字带 has_point，实际含义是「该格有 CELL 标记 = 障碍/不可走」。
    //   .map 里的 CELL 段是反转存储：0 = 可走，非 0 = 障碍（对齐 lua 地图.lua 的 _uncell：
    //   读到的字节 == 0 才置 CELL[h][w] = true 视为可走）。RebuildObstacle 也是拿它当
    //   Astar 的 BLOCKED(1) 用。所以要挑「站得住」的格，条件必须是 !astar_has_point(id)。
    bool astar_has_point(int id) const;
    bool astar_is_point_disabled(int id) const;
    // 该格是否被遮罩（树冠/石头/房子贴图）盖住 —— 只是看得见与否，
    // 和上面的「能不能走」是两件事；摆 NPC/刷怪时用它避开视觉上被挡的位置
    bool IsCellObscured(int gx, int gy) const;
    void Preload(int centerRow, int centerCol);
    SDL_Texture* GetBlock(int row, int col);
    void Cleanup(int centerRow, int centerCol);
    // 按当前相机真实可见区域清理：地图块只保留视口覆盖到的块，
    // 遮罩只保留与视口矩形相交的纹理，其余立即销毁。
    void CleanupView(int viewX, int viewY, int winW, int winH, int margin);
    // 窗口尺寸突变时先把新视口内所有块/遮罩补齐，避免放大窗口后出现黑块。
    void EnsureVisible(int viewX, int viewY, int winW, int winH, int margin);
    // 跑动方向上的“下一块”预热队列：每帧最多解码 1 块，最多缓存 6 块。
    // 只预取即将进入视野的块，不预取整图；停止移动或转向后会自动丢弃。
    void PrefetchStep(int viewX, int viewY, int winW, int winH, int margin);

    ~GDMap();
    void DumpState() const;
    void AddPoint(int id);            // 标记某格可走
    void RemovePoint(int id);         // 标记某格为障碍
    void SetPointEnabled(int id, bool walkable);  // 统一设置接口

private:
    GDXY2 gdxy2;
    SDL_Renderer* renderer = nullptr;
    std::vector<uint8_t> jpegHead;
    // 遮罩前景合成用：块图解码后的 RGB 像素（320×240×3），最多缓存 16 块
    struct BlockRgb { std::vector<uint8_t> px; int w = 0; int h = 0; };
    std::unordered_map<int, BlockRgb> blockRgbCache;
    std::vector<int> blockRgbOrder;
    const BlockRgb* GetBlockRgb(int index);
    bool DecodeBlockRgb(int index, BlockRgb& out);
    std::unordered_map<int, SDL_Texture*> mapCache;
    std::unordered_map<int, SDL_Texture*> maskCache;
    struct PrefetchEntry {
        int index = -1;
        SDL_Texture* tex = nullptr;
    };
    std::vector<PrefetchEntry> prefetchQueue;
    int lastPrefetchViewX = -1;
    int lastPrefetchViewY = -1;
    SDL_Texture* LoadMapTexture(int i);
    std::unordered_set<int> astarPoints;
    std::unordered_set<int> dynamicRemoved;   // 记录动态移除的原始可走点
    // 老地图（XPAM）遮罩去重表：每张地图单独一份，换图/重进不能串
    std::unordered_map<int64_t, int> oldMaskSeen;
    void travel(FILE* file);
    void readOldMask(FILE* file, uint32_t offset, int blockIndex, uint32_t size);
    void readCell(FILE* file, uint32_t offset, int blockIndex, uint32_t size);
    uint32_t readU32(FILE* file);
    std::vector<uint8_t> readBytes(FILE* file, uint32_t offset, uint32_t size);
};