#pragma once
// ============================================================================
//  MapAnim.h -- 地图特效层（瀑布/水面波光/火焰/海浪/云/水潭）
//
//  对齐 lua:
//    game/Canvas.lua   ctor: mapanim = MapAnim.new(self, mapid)
//    game/MapAnim.lua  ctor: C_LoadCanvasAnim(canvas, "misc/aninfo/%04d.dat")
//                          逐条 { 类型, x, y } → MapAnimInfo[类型] = "mapani/xxx.tcp"
//                          每个特效装成动画对象，curframe 按 frametime 循环
//                      Draw: nx = vx - intviewportx; ny = vy - intviewporty
//                          出屏跳过；C_DrawImageVolume 按帧头 key 贴图
//
//  资源口径（本工程）：
//    assets/data/misc/aninfo/<地图号>.dat   'SM' + u16 记录数 + N×{u16 类型, i16 x, i16 y}
//    assets/data/mapani/<特效名>.tcp        单方向 SP 动画，帧率 1/8（AnimRate::kDefault）
// ============================================================================
#include <SDL2/SDL.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

class Was;

namespace MapAnim
{
// lua MapAnim.lua 的 MapAnimInfo 常量表：下标即 aninfo 记录里的类型号
//   0 cloud  1 water  2 fire  3 sea1  4 sea2
//   5 fall1  6 fall2  7 fall3 8 fire1 9 pool
constexpr int kTypeCount = 10;
const char* EffectFile(int type);   // 类型号 → "mapani/xxx.tcp"；越界返回 nullptr

// 一条坐标记录（aninfo 的 6 字节条目）
struct Spot
{
    unsigned char type = 0;
    int x = 0;   // 地图像素坐标（左上 0,0，和 .map 头同一坐标系；y 允许负值）
    int y = 0;
};

class Layer
{
public:
    Layer() = default;
    ~Layer();
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

    // 进入地图时调用：读 aninfo，建好本图用到的动画对象；没有 aninfo 就清空
    bool Load(SDL_Renderer* renderer, int mapId);
    void Clear();

    // 每帧推进一次（lua: 每个特效 timecnt += g_DeltaTime，按 frametime 循环）
    void Update(float dt);

    // 地图层绘制（在背景瓦片之后、角色/NPC 之前）
    void Draw(SDL_Renderer* renderer, int viewX, int viewY);

    // 逐点绘制（供 main 把每个摆点当精灵插进 Y 排序列表，和遮罩/角色一起排序）
    int  SpotX(int i) const { return (i >= 0 && i < (int)spots_.size()) ? spots_[i].x : 0; }
    int  SpotY(int i) const { return (i >= 0 && i < (int)spots_.size()) ? spots_[i].y : 0; }
    void DrawSpot(SDL_Renderer* renderer, int i, int viewX, int viewY);

    bool Active() const { return !spots_.empty(); }
    int  SpotCount() const { return (int)spots_.size(); }
    int  MapId() const { return mapId_; }
    int  TypeCount() const { return (int)wasByType_.size(); }
    const std::string& DataFile() const { return dataFile_; }

private:
    int mapId_ = -1;
    std::string dataFile_;
    std::vector<Spot> spots_;
    std::map<int, std::unique_ptr<Was>> wasByType_;
};
}   // namespace MapAnim
