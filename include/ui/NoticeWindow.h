#pragma once
// ============================================================================
//  NoticeWindow.h -- 屏幕中央的"系统提示"弹窗（对齐 lua 界面\窗口\界面\提示窗口.lua）
//
//  lua 口径：
//    提示窗口 = GUI:创建弹出控件('提示窗口', 引擎.宽度2 - 160, 引擎.高度2, 320, 引擎.高度)
//    提示列表:添加内容(str)
//      · 文本 300 宽（15,20），按内容自动换行，宽不足 290 按 290 算
//      · 底 = 取拉伸精灵_宽高('gires4/经典红木/元件按钮/透明框_2.tcp', w+30, h+40)
//      · 控件 时间 = os.time() + 2 → 2 秒后自动删除（提示列表:更新 里比对时间）
//      · 提示列表:居中() → 整列竖直居中，窗口 320 宽水平居中
//    窗口层:提示窗口(s) 还会：__res:界面音效('sound/addon/sysmsg.wav')
//    RPC:提示窗口(...) = 窗口层:提示窗口(...) + 界面层:添加聊天(...)  → 弹窗 + 聊天框都有
// ============================================================================

#include <SDL2/SDL.h>
#include <memory>
#include <string>
#include <vector>

class RichText;
class Was;
class AudioTrack;

class NoticeWindow
{
public:
    static NoticeWindow& Get();

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetScreenSize(int w, int h);   // 窗口尺寸变化 → 重新居中排布

    // 添一条提示（lua 提示列表:添加内容 + 界面音效）；seconds 默认 2 秒自动关闭
    void Add(const std::string& markup, float seconds = 2.0f);

    void Update(float dt);
    void Render();

    // 左键点中某条 → 删掉那条（提示列表:左键弹起）；右键 → 全清（提示列表:右键弹起）
    bool HandleEvent(const SDL_Event& e);

    bool Visible() const { return !items_.empty(); }
    void Clear();
    int  Count() const { return (int)items_.size(); }

private:
    NoticeWindow() = default;

    struct Item
    {
        std::string            text;
        std::unique_ptr<RichText> rt;
        Uint32                 expireAt = 0;  // 到点消失（lua: 时间 = os.time() + 2，按墙钟算）
        int                    w = 0;        // 底框宽（lua: w + 30）
        int                    h = 0;        // 底框高（lua: h + 40）
        int                    x = 0, y = 0; // 本帧画的位置
    };

    void Layout();          // 居中排布（lua 提示列表:居中）
    void PlaySound();       // lua __res:界面音效('sound/addon/sysmsg.wav')

    SDL_Renderer*            renderer_ = nullptr;
    int                      screenW_ = 800;
    int                      screenH_ = 600;
    bool                     ready_ = false;
    Was*                     frame_ = nullptr;       // 透明框_2.tcp（九宫拉伸）
    AudioTrack*              sfx_ = nullptr;         // sysmsg.wav
    std::vector<Item>        items_;
};
