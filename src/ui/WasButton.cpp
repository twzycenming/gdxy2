#include "WasButton.h"
#include "UiDraw.h"

// 最近一次被按下的按钮矩形：iOS 上"双击空白关窗"要能区分"点在按钮上"和"点在空白"
static SDL_Rect sLastPressRect = { 0, 0, 0, 0 };
static Uint32   sLastPressTick = 0;

bool WasButton::PressedAt(int mx, int my, Uint32 withinMs)
{
    if (!sLastPressTick)
        return false;
    if (SDL_GetTicks() - sLastPressTick > withinMs)
        return false;
    return mx >= sLastPressRect.x && mx < sLastPressRect.x + sLastPressRect.w &&
           my >= sLastPressRect.y && my < sLastPressRect.y + sLastPressRect.h;
}

WasButton::WasButton(SDL_Renderer* renderer,const char* wasFile,const char* text,bool scalable)
{
    Init(renderer,wasFile,text,scalable);
}

WasButton::WasButton()
{
    mRenderer = nullptr;
    mRect.x = 0;
    mRect.y = 0;
    mRect.w = 0;
    mRect.h = 0;
    mDrawRect = mRect;
    mHasDrawRect = false;
    mStretch = false;
    mStretchBorder = 8;
    mHasText = false;
    mVisible = true;
    mSelected = false;
    mFrameNormal = -1;
    mFrameHover = -1;
    mFramePressed = -1;
    mFrameSelected = -1;
    mFrameDisabled = -1;
    mEnabled = true;
    mPressed = false;
    mHover = false;
    mState = NORMAL;
    mScalable = false;
    mLastHoldTick = 0;
    mExt = nullptr;
    mTex = nullptr;
    mTexMode = false;
    mTexW = 0;
    mTexH = 0;
}

bool WasButton::Init(SDL_Renderer* renderer,const char* wasFile,const char* text,bool scalable)
{
    mRenderer = renderer;
    if(text)
    {
        mText = text;
    }
    else
    {
        mText.clear();
    }
    mScalable = scalable;
    mEnabled = true;
    mPressed = false;
    mHover = false;
    mState = NORMAL;
    mLastHoldTick = SDL_GetTicks();
    mRect.x = 0;
    mRect.y = 0;
    mHasDrawRect = false;
    mStretch = false;
    mHasText = false;
    mSelected = false;
    mVisible = true;
    mFrameNormal = mFrameHover = mFramePressed = mFrameSelected = mFrameDisabled = -1;
    mExt = nullptr;
    mTex = nullptr;
    mTexMode = false;
    mTexW = mTexH = 0;
    if(!mAnim.Load(renderer,wasFile))
        return false;
    const WasFrame* first =mAnim.GetFrame(0);
    if(first)
    {
        mRect.w = first->width;
        mRect.h = first->height;
    }
    else
    {
        mRect.w = 0;
        mRect.h = 0;
    }
    return true;
}

bool WasButton::InitFromSprite(SDL_Renderer* renderer,Was* sprite)
{
    mRenderer = renderer;
    mExt = sprite;
    mText.clear();
    mEnabled = true;
    mPressed = false;
    mHover = false;
    mState = NORMAL;
    mLastHoldTick = SDL_GetTicks();
    mHasDrawRect = false;
    mStretch = false;
    mHasText = false;
    mSelected = false;
    mVisible = true;
    mFrameNormal = mFrameHover = mFramePressed = mFrameSelected = mFrameDisabled = -1;
    mTex = nullptr;
    mTexMode = false;
    mTexW = mTexH = 0;
    if(!sprite)
    {
        mRect.x = mRect.y = 0;
        mRect.w = mRect.h = 0;
        return false;
    }
    mRect.x = 0;
    mRect.y = 0;
    mRect.w = sprite->GetWidth();
    mRect.h = sprite->GetHeight();
    mTex = nullptr;
    mTexMode = false;
    return true;
}

bool WasButton::InitFromTexture(SDL_Renderer* renderer,SDL_Texture* tex,int w,int h)
{
    mRenderer = renderer;
    mExt = nullptr;
    mTex = tex;
    mTexMode = tex != nullptr;
    mTexW = w;
    mTexH = h;
    mText.clear();
    mEnabled = true;
    mPressed = false;
    mHover = false;
    mState = NORMAL;
    mLastHoldTick = SDL_GetTicks();
    mHasDrawRect = false;
    mStretch = false;
    mHasText = false;
    mSelected = false;
    mVisible = true;
    mFrameNormal = mFrameHover = mFramePressed = mFrameSelected = mFrameDisabled = -1;
    mRect.x = 0;
    mRect.y = 0;
    mRect.w = w;
    mRect.h = h;
    return mTexMode;
}

void WasButton::SetBounds(int x,int y,int w,int h)
{
    mRect.x = x;
    mRect.y = y;
    mRect.w = w;
    mRect.h = h;
}

void WasButton::SetDrawRect(int x,int y,int w,int h)
{
    mDrawRect.x = x;
    mDrawRect.y = y;
    mDrawRect.w = w;
    mDrawRect.h = h;
    mHasDrawRect = true;
}

void WasButton::ClearDrawRect()
{
    mHasDrawRect = false;
}

void WasButton::SetStretch(bool on,int border)
{
    mStretch = on;
    mStretchBorder = border;
}

void WasButton::SetText(const std::string& utf8,int size,const SDL_Color& color,bool bold,TextAlign align)
{
    TextStyle st;
    st.size = size;
    st.bold = bold;
    st.color = color;
    st.align = align;
    st.shadow = true;
    SetText(utf8,st);
}

void WasButton::SetText(const std::string& utf8,const TextStyle& style)
{
    mText = utf8;
    mTextStyle = style;
    mHasText = !utf8.empty();
}

void WasButton::ClearText()
{
    mText.clear();
    mHasText = false;
}

void WasButton::SetSelected(bool value)
{
    if(mSelected == value)
        return;
    mSelected = value;
    if(mSelected && !mPressed && mEnabled)
        mState = NORMAL;     // 选中不改按下/悬停，只影响取帧
}

void WasButton::SetFrameForState(int normal,int hover,int pressed,int selected,int disabled)
{
    mFrameNormal = normal;
    mFrameHover = hover;
    mFramePressed = pressed;
    mFrameSelected = selected;
    mFrameDisabled = disabled;
}

void WasButton::SetPosition(int x,int y)
{
    mRect.x = x;
    mRect.y = y;
}

void WasButton::SetSize(int w,int h)
{
    if(!mScalable)
        return;
    mRect.w = w;
    mRect.h = h;
}

void WasButton::SetEnabled(bool value)
{
    // 状态没变就别动：战斗菜单每帧 Layout 都会调它，之前会把悬停/按下状态抹成常态
    if(mEnabled == value)
        return;
    mEnabled = value;
    mPressed = false;
    mState = value ? NORMAL : DISABLED;
}

bool WasButton::IsEnabled() const
{
    return mEnabled;
}

bool WasButton::IsHovered() const {
    return mHover;
}

bool WasButton::HitTest(int mx,int my) const
{
    return
    (
        mx >= mRect.x &&
        mx <  mRect.x + mRect.w &&
        my >= mRect.y &&
        my <  mRect.y + mRect.h
    );
}

int WasButton::GetFrameIndex() const
{
    if(mTexMode)
        return 0;
    int count = mExt ? mExt->GetFrameCount() : mAnim.GetTotalFrames();
    if(count <= 0)
        return -1;

    // 显式帧映射优先（标签/单选这类需要「常态 + 选中」两帧的按钮）
    int wanted = -1;
    if(!mEnabled && mFrameDisabled >= 0)
        wanted = mFrameDisabled;
    else if(mState == PRESSED && mFramePressed >= 0)
        wanted = mFramePressed;
    else if(mState == HOVER && mFrameHover >= 0)
        wanted = mFrameHover;
    else if(mSelected && mFrameSelected >= 0)
        wanted = mFrameSelected;
    else if(mFrameNormal >= 0)
        wanted = mFrameNormal;
    if(wanted >= 0)
        return wanted < count ? wanted : count - 1;

    if(count == 1)
    {
        return 0;
    }
    // 帧序对齐 lua 客户端（界面/自定义.lua「设置按钮精灵」）：
    //   tcp 3 帧 = 1 常态 / 2 按下 / 3 经过（悬停）；lua 是 1 基，这里换 0 基 → 常态0 按下1 悬停2
    //   以前这里写成了 悬停1 / 按下2，悬停与按下的图正好互换（“悬停像被点了一下、按下反而没变化”）
    if(count == 2)
    {
        // lua 里 2 帧只用于“选中按钮”：第 2 帧是经过/选中态，按下没有独立帧
        return (mState == HOVER || mSelected) ? 1 : 0;
    }
    switch(mState)
    {
    case PRESSED:
        return 1;
    case HOVER:
        return 2;
    case DISABLED:
        return 0;   // lua 的禁止态是「常态帧做灰度」，不是第 4 帧
    default:
        return mSelected ? 2 : 0;
    }
}

const WasFrame* WasButton::CurrentFrame(int* frameIndex) const
{
    if(mTexMode)
    {
        if(frameIndex) *frameIndex = 0;
        return nullptr;
    }
    int frame = GetFrameIndex();
    if(frameIndex)
        *frameIndex = frame;
    if(frame < 0)
        return nullptr;
    return mExt ? mExt->GetFrame(frame) : mAnim.GetFrame(frame);
}

bool WasButton::HandleEvent(const SDL_Event& e)
{
    int mx = 0;
    int my = 0;
    switch(e.type)
    {
    case SDL_MOUSEMOTION:      mx = e.motion.x; my = e.motion.y; break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:    mx = e.button.x; my = e.button.y; break;
    case SDL_MOUSEWHEEL:       return false;
    default:                   return false;
    }
    return HandleEventAt(e,mx,my);
}

bool WasButton::HandleEventAt(const SDL_Event& e,int mx,int my)
{
    bool inside =HitTest(mx,my);
    switch(e.type)
    {
    case SDL_MOUSEMOTION:
        if(!mEnabled)
            return false;
        if(inside)
        {
            if(!mHover)
            {
                mHover=true;
                if(OnEnter)
                {
                    OnEnter();
                }
            }
            if(!mPressed)
            {
                mState=HOVER;
            }
        }
        else
        {
            if(mHover)
            {
                mHover=false;
                if(OnLeave)
                {
                    OnLeave();
                }
            }
            if(!mPressed)
            {
                mState=NORMAL;
            }
        }
        return false;
    case SDL_MOUSEBUTTONDOWN:
        if (!mEnabled || e.button.button != SDL_BUTTON_LEFT || !inside)
            return false;
        mPressed = true;
        mState = PRESSED;
        mLastHoldTick =SDL_GetTicks();
        sLastPressRect = mRect;               // iOS 双击关窗用：登记"这一点是按钮"
        sLastPressTick = mLastHoldTick;
        if (OnPress) OnPress();
        return true;
    case SDL_MOUSEBUTTONUP:
    {
        if (e.button.button != SDL_BUTTON_LEFT)
            return false;
        bool clicked = mPressed && inside;
        if (mPressed && OnRelease)
            OnRelease();
        mPressed = false;
        if (mEnabled)
            mState = inside ? HOVER : NORMAL;
        if (clicked && OnClick)
            OnClick();
        return clicked;
    }
    default:
        break;
    }
    return false;
}

void WasButton::Update()
{
    if(!mEnabled)
        return;
    if(!mPressed)
        return;
    uint32_t now =SDL_GetTicks();
    if(now - mLastHoldTick >= 50)
    {
        mLastHoldTick = now;
        if(OnHold)
        {
            OnHold();
        }
    }
}

void WasButton::Render()
{
    if(!mVisible)
        return;

    SDL_Rect dst = mHasDrawRect ? mDrawRect : mRect;

    if(mTexMode)
    {
        if(!mTex)
            return;
        if(!mEnabled)
            SDL_SetTextureColorMod(mTex,128,128,128);
        else
            SDL_SetTextureColorMod(mTex,255,255,255);
        if(mStretch && mStretchBorder > 0)
            UiDraw::NineSlice(mRenderer,mTex,mTexW,mTexH,dst.x,dst.y,dst.w,dst.h,mStretchBorder);
        else
            SDL_RenderCopy(mRenderer,mTex,NULL,&dst);
        if(mHasText)
            TextRender::Get().DrawIn(mText,dst,mTextStyle);
        return;
    }

    int frame = -1;
    const WasFrame* wf = CurrentFrame(&frame);
    if(!wf)
        return;

    // 外部精灵沿用旧路径（Was::Render 会套 GT 地图变换 + key 锚点），窗口按钮不要锚点
    if(mExt && !mStretch)
    {
        mExt->SetFrame(frame);
        if(!mEnabled)
            mExt->RenderEx(mRenderer,mRect.x,mRect.y,1.0f,120);   // 禁用：半透明（lua 是常态帧灰度）
        else
            mExt->Render(mRenderer,mRect.x,mRect.y);
        if(mHasText)
            TextRender::Get().DrawIn(mText,dst,mTextStyle);
        return;
    }

    SDL_Texture* tex = wf->tex;
    if(!tex)
        return;
    // 禁用一律用「常态帧 + 灰度」：lua 的禁止精灵 = 取图像(1):到灰度()，跟帧数无关
    if(!mEnabled)
        SDL_SetTextureColorMod(tex,128,128,128);
    else
        SDL_SetTextureColorMod(tex,255,255,255);

    if(mStretch && mStretchBorder > 0)
        UiDraw::NineSlice(mRenderer,tex,wf->width,wf->height,
                          dst.x,dst.y,dst.w,dst.h,mStretchBorder);
    else
        SDL_RenderCopy(mRenderer,tex,NULL,&dst);

    if(mHasText)
        TextRender::Get().DrawIn(mText,dst,mTextStyle);
}