#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Scene.h"
#include "Was.h"
#include "TextBox.h"
#include "Image.h"
#include "WasButton.h"
#include "AudioTrack.h"     // 点中头像播 lua 的 角色音效/<名>.wav
#include "DatabaseInit.hpp"

enum LoginResult
{
    LOGIN_NONE,
    LOGIN_ENTER_GAME,
    LOGIN_EXIT
};

// 单机版登录流程（照 lua 客户端 界面/登录 三页搬）：
//   启动页 → 角色选择页 → 角色创建页
// 没有账号/密码/注册：角色全部来自本地 sqlite（data/game.db），建角色直接写库。
class LoginScene : public Scene
{
public:
    LoginScene(SDL_Renderer* renderer);
    ~LoginScene();

    virtual void HandleEvent(const SDL_Event& e) override;
    virtual void Update() override;
    virtual void Render() override;
    virtual bool IsFinished() const override;

    LoginResult GetResult() const;
    long long   GetRoleId() const { return mRoleId; }

    // 外部提示（比如"该角色已经在线"）：走和游戏里「购买成功」同一套中央提示弹窗
    //   （NoticeWindow，透明框底图 + 界面音效 + 2 秒自动消失），不弹模态框
    //   （多开外壳里 SDL_ShowSimpleMessageBox 会被子窗口 owner 卡住，曾卡死过）。
    void ShowToast(const std::string& utf8, bool isError = true);

    // 客户端自动更新锁：更新检查/下载期间禁止进入游戏，
    // 必须在登录页等下载完成，由安全点自动替换重启。
    //   locked=true 时「进入游戏」只弹提示、不放行；同时顶部显示一行进度文案。
    void SetUpdateLock(bool locked, const std::string& utf8Text);

    // 调试/自测用：当前页名 + 各按钮矩形 + 选中状态（headless 用例靠它校准点击坐标）
    const char* PageName() const;
    std::string DebugState() const;

private:

    enum Page { PAGE_LOGIN, PAGE_SELECT, PAGE_CREATE };

    struct Avatar
    {
        int  shape = 0;
        int  x = 0, y = 0, w = 65, h = 85;
        Image* img = nullptr;   // photo/facebig/%d.tga 是真 TGA（不是 WAS 精灵）
        bool hover = false;     // lua 没有「经过」精灵，保留只为鼠标形状/调试
        bool pressed = false;   // lua 按下帧：同一张图画在 (1,1)，即右下移 1px
    };

    // ---- 资源（登录阶段 WDF 还没加载，全部走解包目录）----
    Was*   Sprite(const std::string& resPath);      // .tcp/.tca 精灵
    Image* Tga(const std::string& resPath);         // photo/*.tga 位图
    // lua 客户端的字体：data/font/simsun.ttc（F13=12、F14=14、F16B=16 粗体都出自它），
    // 按 字号+粗体 缓存，取不到就退回 assets/data/font/sun.ttf
    TTF_Font* Font(int size, bool bold = false);
    void Text(SDL_Renderer* r, const std::string& utf8, int x, int y,
              SDL_Color c, bool center = false, TTF_Font* font = nullptr);
    void TextIn(SDL_Renderer* r, const std::string& utf8, int x, int y, int wrap,
                SDL_Color c, TTF_Font* font = nullptr, int lineH = 18);

    void BuildLoginPage();
    void BuildSelectPage();
    void BuildCreatePage();

    void EnterSelectPage();
    void EnterCreatePage();
    void DoCreate();
    void SetToast(const std::string& utf8, bool isError = true);

    void RenderLogin(SDL_Renderer* r);
    void RenderSelect(SDL_Renderer* r);
    void RenderCreate(SDL_Renderer* r);
    void RenderToast(SDL_Renderer* r, int lw, int lh);

private:

    SDL_Renderer* mRenderer = nullptr;
    Page          mPage = PAGE_LOGIN;
    LoginResult   mResult = LOGIN_NONE;
    bool          mFinished = false;
    long long     mRoleId = 0;

    TTF_Font* mFont = nullptr;      // 16 号（正文/按钮）
    TTF_Font* mFontSm = nullptr;    // 14 号（角色列表）
    std::string mLuaFontFile;       // data/font/simsun.ttc（lua 引擎用的就是这套字体）
    std::map<int, TTF_Font*> mFontBySize;   // key = size*2 + (bold?1:0)

    std::map<std::string, std::unique_ptr<Was>> mPool;
    std::map<std::string, Image*>               mTgaPool;

    // ---- 启动页 ----
    // lua 游戏开始.lua：背景不是一张整图，而是 10 层 tcp 按坐标叠出来
    // （瀑布/前景/溪水/光影/金箍棒/黄光影/line1/line2/logo/logo1），
    // 其中 fall/water/dim/light 是循环动画。全部来自精灵池 mPool，不在这里持有所有权。
    Was* mBgFall  = nullptr;   // gires2/login/fall.tcp      (342,203) 动画
    Was* mBgFore  = nullptr;   // gires2/login/background.tcp (0,0)
    Was* mBgWater = nullptr;   // gires2/login/water.tcp     (426,401) 动画
    Was* mBgDim   = nullptr;   // gires2/login/dim.tcp       (362,183) 动画
    Was* mBgStick = nullptr;   // gires2/login/stick.tcp     (51,215)
    Was* mBgLight = nullptr;   // gires2/login/light.tcp     (144,43) 动画
    Was* mBgLine1 = nullptr;   // gires2/login/line1.tcp     (0,0)
    Was* mBgLine2 = nullptr;   // gires2/login/line2.tcp     (0,440)
    Was* mBgLogo  = nullptr;   // gires2/0xE8FD733B.tcp      (22,17)
    Was* mBgLogo1 = nullptr;   // gires2/0xFF997CF6.tcp      (475,385)
    std::vector<WasButton> mLoginBtns;   // 只有「进入游戏」「退出游戏」两个（lua 的 475,85 / 475,335）

    // ---- 角色选择页 ----
    std::vector<RoleBrief> mRoles;
    int          mSelRole = 0;
    Image*       mLargeFace = nullptr;      // photo/facelarge/%d.tga
    std::string  mLargeFaceKey;
    std::vector<WasButton> mSelectBtns;
    std::vector<std::pair<int, int>> mRoleRowPos;   // 6 行名字的位置

    // ---- 角色创建页 ----
    // 两个 attack 循环小动画（照 lua 角色创建.lua：显示(70,435) / 显示(190,435)）
    // 只保留「当前选中」这一对；换人就先 Destroy 旧的再解析新的，峰值内存固定 2 份。
    struct PreviewAnim
    {
        std::unique_ptr<Was> was;
        int shape = 0;      // 已加载的外形号，0 = 还没加载
    };
    PreviewAnim  mPrevL, mPrevR;
    int          mPrevWantL = 1;            // 目标外形（左：选中的外形）
    int          mPrevWantR = 19;           // 目标外形（右：+18，鬼族 i>18 时 +6）
    // 鼠标悬停预载：鼠标停在哪张头像上，就先把那对 attack 解码好；
    // 左键弹起时直接接管，点击本身不再同步读盘/建纹理。
    PreviewAnim  mHoverL, mHoverR;
    int          mHoverAvatar = 0;          // 1..24，0 = 没有悬停目标
    bool         mHoverDirty = false;       // 悬停目标变了，等鼠标停稳再解码
    float        mHoverDelay = 0.0f;        // 悬停去抖（秒），只影响预载，不影响点击
    void RefreshPreview();                  // 按 mSelAvatar 算目标外形，立即换动画（对齐 lua，无去抖）
    bool LoadPreview(PreviewAnim& pv, int shape);
    void ClearPreview();                    // 离开创建页/进入游戏前释放纹理
    // 点中头像的音效：lua 每点一次都「当前音效:停止() → 播放 角色音效/<名>.wav」
    // 常驻只留一份（单个 wav 1.4~2.6MB，24 个全缓存要 40MB+）
    AudioTrack   mAvatarSfx;
    int          mAvatarSfxIdx = -1;        // 当前装着第几个头像的音效（0..23）
    void PlayAvatarSound(int idx);
    std::vector<Avatar> mAvatars;
    int          mSelAvatar = 0;            // 0 表示没选
    Was*         mSelBox = nullptr;         // gires2/login/selectrole.tca
    std::vector<WasButton> mCreateBtns;
    std::unique_ptr<TextBox> mBoxName;
    bool         mNameFocus = true;

    // ---- 提示条 ----
    std::string mToast;
    float       mToastTtl = 0.0f;
    bool        mToastErr = true;

    // ---- 自动更新锁（更新期间禁止进游戏）----
    bool        mUpdLock = false;
    std::string mUpdText;
};
