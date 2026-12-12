#ifndef WAS_BUTTON_H
#define WAS_BUTTON_H

#include <SDL2/SDL.h>
#include <vector>
#include <string>
#include <functional>
#include "Was.h"
#include "TextRender.h"


class WasButton
{
    
public:

    enum State
    {
        NORMAL   = 0,
        HOVER    = 1,
        PRESSED  = 2,
        DISABLED = 3
    };

public:
    WasButton();
    WasButton(SDL_Renderer* renderer,const char* wasFile,const char* text = NULL,bool scalable = false);
    bool Init(SDL_Renderer* renderer,const char* wasFile,const char* text = NULL,bool scalable = false);
    ~WasButton() = default;
    void SetPosition(int x,int y);
    void SetSize(int w,int h);
    void SetEnabled(bool value);
    bool IsEnabled() const;
    bool IsHovered() const;
    bool HandleEvent(const SDL_Event& e);//解决点击按钮时，地图也跟着移动的bug
    // ---- 2026-11 新增：让外部精灵池 / headless 注入 / 战斗菜单都能复用同一套按钮 ----
    bool InitFromSprite(SDL_Renderer* renderer, Was* sprite);   // 外部精灵：不接管所有权
    bool InitFromTexture(SDL_Renderer* renderer, SDL_Texture* tex, int w, int h); // 单张贴图（不接管所有权）
    bool HandleEventAt(const SDL_Event& e, int mx, int my);      // 用传入坐标判命中（不再读全局鼠标）
    void SetBounds(int x, int y, int w, int h);                  // 直接定矩形（不看 scalable）
    const SDL_Rect& GetRect() const { return mRect; }
    int  FrameIndex() const { return GetFrameIndex(); }   // 自测用：当前该画第几帧
    int  StateValue() const { return (int)mState; }        // 自测用：0常态 1悬停 2按下 3禁用
    void Update();
    void Render();
    bool HitTest(int mx,int my) const;

    // iOS 双击关窗判定用：最近 withinMs 内被按下的按钮是否盖住了这个点
    //   （点在按钮上的"双击"不能当成"双击空白"）
    static bool PressedAt(int mx, int my, Uint32 withinMs = 600);

    // ---- 2026-11 新增：把各窗口自己写的「拉伸贴图 + 文字 + 选中态」按钮并入同一控件 ----
    // 绘制矩形与命中矩形分离：标签按钮命中区固定 70x41，绘制区按选中态 41/32 高
    void SetDrawRect(int x, int y, int w, int h);
    void ClearDrawRect();                                   // 回到与 mRect 相同
    void SetStretch(bool on, int border = 8);               // 九宫拉伸到绘制矩形（边框像素）
    void SetText(const std::string& utf8, int size = 14,
                 const SDL_Color& color = SDL_Color{240, 230, 190, 255},
                 bool bold = false, TextAlign align = TextAlign::Center);
    void SetText(const std::string& utf8, const TextStyle& style);
    void ClearText();
    void SetSelected(bool value);                           // 标签/单选按钮的持续选中态
    bool IsSelected() const { return mSelected; }
    // 显式指定各状态画第几帧；-1 = 沿用旧自动映射（3 帧=常态/按下/悬停，2 帧=常态/悬停）
    void SetFrameForState(int normal, int hover = -1, int pressed = -1,
                          int selected = -1, int disabled = -1);
    void SetVisible(bool value) { mVisible = value; }
    bool IsVisible() const { return mVisible; }

public:

    std::function<void()> OnClick;
    std::function<void()> OnPress;
    std::function<void()> OnRelease;
    std::function<void()> OnHold;
    std::function<void()> OnEnter;
    std::function<void()> OnLeave;

private:

    int GetFrameIndex() const;
    const WasFrame* CurrentFrame(int* frameIndex = nullptr) const;

private:

    SDL_Renderer* mRenderer;
    Was mAnim;
    SDL_Rect mRect;
    SDL_Rect mDrawRect;
    bool mHasDrawRect;
    bool mStretch;
    int  mStretchBorder;
    std::string mText;
    TextStyle mTextStyle;
    bool mHasText;
    bool mVisible;
    bool mSelected;
    int  mFrameNormal;
    int  mFrameHover;
    int  mFramePressed;
    int  mFrameSelected;
    int  mFrameDisabled;
    State mState;
    bool mScalable;
    bool mEnabled;
    bool mPressed;
    bool mHover;
    uint32_t mLastHoldTick;
    Was* mExt;              // InitFromSprite 传进来的精灵（nullptr 时用自带的 mAnim）
    SDL_Texture* mTex;      // InitFromTexture 的单张贴图（不接管所有权）
    bool mTexMode;
    int  mTexW;
    int  mTexH;
};

#endif