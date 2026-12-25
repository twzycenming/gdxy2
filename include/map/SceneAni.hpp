#pragma once
// ============================================================================
//  SceneAni.hpp -- 新格式地图的动态装饰层（鱼/蝴蝶/水波/瀑布/花草/灯笼/光效）
//
//  旧地图：坐标在 misc/aninfo/<mapId>.dat，动画在 mapani/*.tcp，由 core/MapAnim 负责。
//  新地图：坐标在 script.npk 的 data\scene_ani\*.py（已离线导出 scene_ani.bin），
//          动画是 res2d\resource\ani\<组>\<名>.dds（DXT1/DXT5 图集）+ 同名 .plist（帧矩形）。
//
//  数据链路（全部只读，不动用户已有文件）：
//    assets\data\npk\scene_ani_*.bin        'SAI1' + u32 count + N×(mapId, y, x, key[16], len, path)
//    assets\data\npk\resource.npk / resource_1.npk  图集与 plist 直接从包里取（不解包到磁盘）
//
//  资源名解析：表里的 path 是逻辑名（如 "dong_wu/ya_zi_stand6"），包内实际文件名多一个
//  变体后缀（"ya_zi_stand6" / "…0" / "…_0"），按 base → base+"0" → base+"_0" 依次试，
//  排除 night/_low，仍多义取最短名。1995 表 181 个资源实测 178 个精确命中，
//  剩下 3 个是 "2532/stand" 这种角色引用（不走图集，跳过）。
//
//  绘制口径：与旧 MapAnim 完全一致 —— 屏幕坐标 = 地图像素坐标 - (viewX, viewY)，
//  在背景瓦片之后、角色/NPC 之前画；按 y 升序（后排先画）。
// ============================================================================
#include <SDL2/SDL.h>

#include <string>
#include <unordered_map>
#include <vector>

#include "res/PlistAtlas.h"

namespace SceneAni
{
struct Instance
{
    int y = 0;              // 主图像素坐标（左上原点）
    int x = 0;
    std::string path;       // 包内实际名（组\名，不带扩展名）
    std::string logic;      // 表里的逻辑名（用来取 .ruc 参考点）
    // 原版表里有 randomframe/speed 字段：同一张图的几十个实例不会同步闪烁。
    // 这里用坐标哈希给每个实例一个固定起始帧偏移（重启后不闪变，但彼此错开）。
    unsigned char phase = 0;
    int no = 0;             // 序号（1 起）：只统计通过过滤的实例，与导出的核对表一致
    // 该实例在加载的 scene_ani_*.bin 里的记录下标（-1 = 调试注入/不可保存）——Alt+S 落表按它回写
    int rec = -1;
    // 表里的"真·原值"：从 scene_ani_v3_full493.bin.orig 读回，用来算累计偏移。
    // 不能拿当前 bin 的值当原值 —— bin 里已经写过标定值，那样 dx/dy 会越算越小，看不出真实改动。
    int baseY = 0, baseX = 0;
    bool hasBase = false;
};

class Layer
{
public:
    Layer() = default;
    ~Layer();
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

    // 进入地图时调用；没有该地图的实例就清空（不算错误）
    bool Load(SDL_Renderer* renderer, int mapId);
    void Clear();

    void Update(float dt);                                     // 推进播放时间
    void Draw(SDL_Renderer* renderer, int viewX, int viewY);   // 瓦片之后、角色之前（整层一次画完）

    // ── 参与 Y 排序的逐条绘制 ──────────────────────────────────────────────
    //   main 把每条实例当精灵插进渲染列表（和遮罩/角色/NPC 一起按 y 排序），
    //   这样"该压在遮罩上面的"就能压在遮罩上面，而不是被所有遮罩无条件压住。
    //   用法：每帧先 BeginFrame()，然后对要画的实例逐个 DrawOne()。
    void BeginFrame(SDL_Renderer* renderer, int viewX, int viewY);
    void DrawOne(SDL_Renderer* renderer, int idx, int viewX, int viewY);
    void DrawCalibBorder(SDL_Renderer* renderer);   // 微调模式：整屏品红边
    const Instance* At(int idx) const
    { return (idx >= 0 && idx < (int)insts_.size()) ? &insts_[idx] : nullptr; }

    // 地图像素尺寸：给 0 表示不裁剪。数据里有少量 (x,y) 落在图外（可能是脏值或天空层），
    // 设了尺寸后 Draw 会跳过这些点，避免特效飘在地图外的空白处。
    void SetMapSize(int w, int h) { mapW_ = w; mapH_ = h; }

    bool Active() const { return !insts_.empty(); }
    int  SpotCount() const { return (int)insts_.size(); }
    int  MapId() const { return mapId_; }
    // 给每个实例画白框 + 编号，用来跟导出的核对表对号。
    //   F12 GM 面板「地图特效调试」复选框直接读写这个开关（原空格键已取消）。
    void ToggleIndexOverlay();
    void SetIndexOverlay(bool on) { indexOverlay_ = on; }
    bool IndexOverlay() const { return indexOverlay_; }

    // ── 手动微调（与 GM 面板「动画边框」「传送点边框」同一套逻辑）────────────
    //   F12 GM 面板「地图特效调试」复选框开/关编辑模式（开启时选中的那条画品红框 + 锚点十字）
    //   左键点选装饰特效并按住拖动到任意位置（跟手，像素坐标，夹在本地图范围内）
    //   右键取消选中；Alt+S 把选中条目的坐标写回 scene_ani_*.bin 配置表原文件
    //   （原 F1 开关 / 方向键 ±1±10 / \ 落表 已全部删除）
    void SetCalib(bool on);                 // 进入/退出编辑模式（进入时自动选屏幕内离中心最近的一条）
    bool Calib() const { return calib_; }
    void ClearSelection() { sel_ = -1; }
    const Instance* Selected() const
    { return (sel_ >= 0 && sel_ < (int)insts_.size()) ? &insts_[sel_] : nullptr; }
    // 鼠标点选：屏幕坐标落在哪条实例的贴图框里就选它（返回 true 表示选中了）
    bool PickAt(int sx, int sy);
    void MoveSelectedTo(int x, int y);      // 拖动：直接把选中实例挪到 (x, y)（地图像素）
    bool SaveCalib(std::string* err);       // Alt+S：把选中实例坐标写回 dataFile_ 指向的 bin
    // 当前选中条目的一句话状态（日志/自检用）
    std::string SelStatus() const;
    int  AtlasCount() const { return (int)atlases_.size(); }
    int  MissingCount() const { return missing_; }
    const std::string& DataFile() const { return dataFile_; }

private:
    struct KeyPt
    {
        int x = 0, y = 0;      // 参考点：相对 sourceSize 左上角（顶边向下为正）
        bool valid = false;
    };

    struct AtlasTex
    {
        SDL_Texture* tex = nullptr;
        std::vector< ::Atlas::Frame > frames;
        std::vector<KeyPt> keys;   // 与 frames 一一对应（按 index 序）
        bool failed = false;
        // 整个动画的"源画布"尺寸：取所有帧 sourceSize 的最大值。逐帧 sourceSize 会因为
        // 裁剪差 1~4px，用它算锚点会让「蝴蝶/花草」这类每帧大小不同的图逐帧平移 = 抖动。
        int baseW = 0;
        int baseH = 0;
    };

    AtlasTex* GetAtlas(SDL_Renderer* renderer, const std::string& realPath,
                       const std::string& logicalPath);

    int mapId_ = -1;
    std::string dataFile_;
    std::vector<Instance> insts_;
    std::unordered_map<std::string, AtlasTex> atlases_;
    int missing_ = 0;
    int pending_ = 0;
    int filtered_ = 0;       // 被 NATIVE/SKIPSUF 过滤掉的实例数
    float time_ = 0.0f;

    // 对齐口径（用 GDXY2_SCENEANI_ANCHOR 切）：表里的 (x,y) 当成图的哪个点
    //   0 = 中心 center（cocos Sprite 默认 anchor 0.5/0.5，与旧图 MapAnim 的
    //       "帧头 key 当中心" 口径一致）—— 默认
    //   1 = 底部 bottom（脚点）
    //   2 = 顶部 top
    int anchorY_ = 0;
    bool mark_ = false;      // GDXY2_SCENEANI_MARK=1：画锚点十字 + 帧矩形，用于核对坐标
    bool indexOverlay_ = false;   // F12 GM「地图特效调试」复选框：白框 + 编号
    int mapW_ = 0, mapH_ = 0;   // 地图像素尺寸（0 = 不裁剪）

    // 微调模式
    bool calib_ = false;
    int  sel_ = 0;              // 选中实例在 insts_ 里的下标
    std::vector<int> origX_, origY_;   // 载入时的原始坐标（用来算累计偏移）
    // 上一帧画出来的实例框：微调模式用鼠标点选时做命中测试
    struct Hit { int idx; SDL_Rect r; };
    std::vector<Hit> hits_;
    int lastViewX_ = 0, lastViewY_ = 0, scrW_ = 0, scrH_ = 0;
};

// ── 离线索引（F12 面板"地图下拉框"用）：只读装饰表，不要求先进入该地图 ──────
// 列出表里所有地图号 + 该图的装饰条数，按地图号升序
void ListMaps(std::vector<std::pair<int, int>>& out);
// 取某张图的第一条装饰（像素坐标 + 资源名），用来把角色直接送到有特效的位置
bool FirstInstance(int mapId, int* px, int* py, std::string* name);
}   // namespace SceneAni
