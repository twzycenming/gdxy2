#ifndef WAS_H
#define WAS_H

#include <vector>
#include <memory>
#include <stdint.h>
#include <string>
#include <SDL2/SDL.h>

struct WasFrame
{
    SDL_Texture* tex = nullptr;
    int width = 0;
    int height = 0;
    int keyX = 0;            // 帧头 key（Lua 的 tex.x，直接当锚点用）
    int keyY = 0;            // 帧头 key（Lua 的 tex.y）
    int contentBottom = 0;   // 画面内容最低一行（alpha>8，ContentBottom 锚点/调试框用）
    int contentTop = 0;      // 画面内容最高一行
    int contentLeft = 0;     // 画面内容最左列
    int contentRight = 0;    // 画面内容最右列
    int baseRow = 0;         // 实心主体（alpha>=96 最宽带）的下沿 = 环/脚的地面接触行（ContentBase 锚点）
    int baseX = 0;           // 实心主体（同上带内）的 alpha 加权水平中心（ContentBase 锚点 X）
    std::vector<int> rowAlpha;  // 每行 alpha>16 的像素数（调试输出用）
    std::vector<uint8_t> alphaBits;  // 1bit/像素：alpha>16 视为不透明，鼠标悬停命中用
};

#pragma pack(push,1)
struct WAS_HEADER
{
    uint16_t Flag;
    uint16_t HLen;
    uint16_t Group;
    uint16_t Frame;
    uint16_t Width;
    uint16_t Height;
    int16_t  Key_X;
    int16_t  Key_Y;
};
#pragma pack(pop)

class Was
{
public:
    // 一套共享纹理：同一份 .tcp（同外形+同动作+同调色）在场上可能有几十个实例
    //   （战斗同形怪、每个目标各一份的 BUFF 特效），纹理只留一份，播放状态各归各的。
    // 谁都不用了（weak 缓存只剩空壳）就跟着最后一个 Was 一起销毁。
    struct TextureSet
    {
        std::vector<SDL_Texture*> texs;
        ~TextureSet();
    };

    int GetTotalFrames() const;
    const WasFrame* GetFrame(int index) const;
    void Play();
    void Pause();
    void Stop();
    bool IsPlaying() const;
    bool IsFinished() const;
    void SetLoop(bool loop);
    void SetFrame(int frame);
    int GetWidth() const;
    int GetHeight() const;
    int GetDirectionFrame() const;
    // 已建纹理的像素总量（每个帧纹理 w*h*4 字节），排查战斗显存/内存用
    long long TextureBytes() const;
    void RenderEx(SDL_Renderer* renderer,int x,int y,float scale,Uint8 alpha);
    // 悬停高亮：把当前帧整只精灵叠一层加色白光（lua 动画:置高亮 的整段动画高亮）
    void RenderHighlight(SDL_Renderer* renderer,int x,int y,Uint8 strength = 110);

    // 鼠标命中：anchorX/anchorY 为精灵本帧锚点，mouseX/mouseY 为世界层鼠标点；
    // 按当前帧实际绘制矩形 + 像素透明度判定（对应 lua 的 检查透明）
    bool HitTest(int anchorX, int anchorY, int mouseX, int mouseY, float scale = 1.0f) const;
    void Restart();
    static bool ExportAllWSA(SDL_Renderer* renderer,const char* wasFile);//导出动画帧

public:

    Was();
    ~Was();

public:

    bool Load(SDL_Renderer* renderer,const char* filename);
    // ppText/dye 用于 lua 动作:置调色(.pp) 的染色：解码前先改写 tcp 自带调色板。
    // ppText 为空或 dye=0 时保持原行为。
    bool LoadFromMemory(SDL_Renderer* renderer, const uint8_t* data, size_t size,
                        const std::vector<uint8_t>* ppText = nullptr, uint32_t dye = 0);
    void Destroy();

public:

    void Update();               // 兼容旧调用点：内部按 SDL 时钟算 dt
    void Update(float dt);       // 和 Lua 一样由外部喂 dt（秒）
    void Render(SDL_Renderer* renderer,int x,int y);

public:

    void SetDirection(int dir);
    int GetDirection() const;
    int GetDirectionCount() const;
    int GetFrameCount() const;
    int GetCurrentFrame() const;

public:

    void SetFrameTime(uint32_t ms);
    uint32_t GetFrameTime() const { return mFrameTime; }

    // ==================== 动画级（tcp 文件头）尺寸 / 关键点 ====================
    // Lua 法术.lua:63-65 用 `self.动画.资源`（= tcp 表头，不是某一帧）算全屏居中：
    //     local w, h = tcp.width // 2, tcp.height // 2
    //     self.动画:置中心(-tcp.x + w - x, -tcp.y + h - y)
    // GGE 动画:置坐标（动画.lua:130）是 x = x - 中心，逐帧精灵再按帧内 key 定位，
    // 合起来等价于「把 tcp 文件头那张 width×height 的画布中心钉在 (x,y)，
    // 每帧按 (表头key - 帧key) 摆进画布」。所以这里要把表头值暴露出来。
    int GetAnimWidth()  const { return mHeadW; }
    int GetAnimHeight() const { return mHeadH; }
    int GetHeaderKeyX() const { return mHeadKeyX; }
    int GetHeaderKeyY() const { return mHeadKeyY; }
    // 调试标签（GDXY2_FXRATE 时 SetFrameTime 会打 [FXRATE] 标签 帧数 ms）
    void SetTag(const char* t) { mTag = t ? t : ""; }
    const char* GetTag() const { return mTag.c_str(); }

    // ==================== 锚点模式 ====================
    // Lua 侧的规则：多方向素材按"帧内 key"定位；单方向（特效类）锚点在左上角。
    // 本引擎历史实现统一用了逐帧 key，导致单方向特效的 y 跟着帧高上下跳。
    enum class Anchor
    {
        FrameKey,       // 逐帧 key（多方向角色动作，默认）
        TopLeft,        // 贴图左上角固定（左上/右上在垂直方向等价）
        FrameBottom,    // 贴图左下角固定（逐帧高度不同时等价于左下角对齐）
        FrameBottomKey, // 底边对齐 + 横向按逐帧 key 对齐（表情：文字行内用，横向不抖）
        FrameCenter,    // 贴图中心固定
        ContentBottom,  // 画面内容底边对齐（含微弱拖尾，拖尾一动照样跳）
        ContentBase,    // 实心主体下沿对齐（环/脚的地面接触线，推荐：贴地特效用这个）
    };
    void SetAnchor(Anchor a);
    Anchor GetAnchor() const;

    // 单方向素材（地面光圈/传送圈这类特效）：全帧"内容底边相对 key"的最大偏移。
    // 配 Anchor::ContentBottom + SetAnchorOffset(0, 这个值) 用，
    // 效果和旧版"内容底边对齐"落点完全一致，但不搬像素、不裁画面。
    int GetContentBottomRef() const { return mContentBottomRef; }

    // 像素级微调：在锚点算出来的位置上再平移 (dx, dy)，dy 为负=向上
    void SetAnchorOffset(int dx, int dy);
    void GetAnchorOffset(int* dx, int* dy) const;

    // 调试：画出每帧的帧边框（绿）、画面内容框（黄）、锚点十字（品红边线用青色）
    void SetDebugBox(bool on);
    bool IsDebugBox() const;

    // 当前帧在屏幕上的实际绘制矩形（与 DrawFrame 完全同一套锚点算法）。
    // 鼠标点选必须用它，不能用「以脚底为中心 ±半宽半高」，否则头顶点不到。
    bool GetDrawRectAt(int x, int y, float scale, SDL_Rect* out) const;

    // 是否忽略世界层变换（GT::Set 的缩放/旋转）：忽略时尺寸保持原始，只按变换后的锚点平移
    void SetIgnoreTransform(bool on);
    bool IsIgnoreTransform() const;

private:

    bool Tick(float dtMs);       // 播放：acc += dt; while(acc>=帧间隔) 前进一帧（cptmain 同款）
    void UpdateFrameRange();
    void ResolveAnchor(const WasFrame& frame, int* ax, int* ay) const;
    void DrawFrame(SDL_Renderer* renderer, int x, int y, float scale, Uint8 alpha);
    void DrawDebugBox(SDL_Renderer* renderer, const SDL_Rect* dst, const WasFrame* frame, int ax, int ay);

private:

    SDL_Renderer* mRenderer;
    std::vector<WasFrame> mFrames;
    int mDirectionCount;
    int mFrameCount;
    int mDirection;
    int mStartFrame;
    int mEndFrame;
    int mCurrentFrame;
    uint32_t mFrameTime;
    uint32_t mLastTick;
    uint64_t mLastPerf = 0;      // Update() 无参版：PerformanceCounter 上一拍（微秒精度）
    uint64_t mTraceLastUs = 0;   // GDXY2_ANIMTRACE：上次换帧时刻，用来验证换帧间隔
    float    mAccum = 0.0f;      // Lua 的 _dt_：累积不足一帧的时间
    std::string mTag;            // 调试标签（GDXY2_FXRATE 日志用）
    bool mPlaying;
    bool mLoop;
    bool mFinished;
    Anchor mAnchor;
    int mAnchorOffX;
    int mAnchorOffY;
    int mContentBottomRef = 0;
    int mHeadW = 0;          // tcp 表头 width（Lua 动画.资源.width）
    int mHeadH = 0;          // tcp 表头 height
    int mHeadKeyX = 0;       // tcp 表头 Key_X（Lua 动画.资源.x）
    int mHeadKeyY = 0;       // tcp 表头 Key_Y
    bool mDebugBox;
    bool mIgnoreTransform;
    std::shared_ptr<TextureSet> mTexSet;   // 非空时 mFrames[i].tex 指向它的 texs[i]
};

#endif