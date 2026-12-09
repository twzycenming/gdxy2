#include "LoginScene.h"

#include <SDL2/SDL_ttf.h>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "WdfManager.hpp"   // 万一 WDF 已经加载过，也能兜底取图
#include "utils.hpp"        // Utf8ToGbk（数据目录里的中文文件名要用 GBK 打开）
#include "ImageRenderer.h"
#include "NoticeWindow.h"   // 中央提示弹窗（和游戏里「购买成功」同一套）
#include "ui/TextRender.h"  // 提示弹窗里的文字走统一文字层，登录阶段就得先初始化
#include "core/EquipAction.hpp"
#include "core/DatabaseInit.hpp"
#include "core/QuestStore.hpp"

// 登录阶段 WDF 还没 LoadAll（那是 ShowMapBlocks 里做的），所以素材全部从解包目录取。
// 解包 data 目录由 utils 的 ResDataRoot() 提供（见 utils.cpp 资源路径表）

// lua 角色创建里的 24 个外形（左上→右下，8 列 × 3 行；坐标照 角色创建.lua 抄）
struct ShapeEntry { int shape; int x; int y; };
static const ShapeEntry kAvatarGrid[] = {
    { 1,   21,  39 }, { 2,   21, 132 }, { 3,   21, 225 },
    { 4,   95,  39 }, { 5,   95, 132 }, { 6,   95, 225 },
    { 7,  173,  39 }, { 8,  173, 132 }, { 9,  173, 225 },
    { 10, 247,  39 }, { 11, 247, 132 }, { 12, 247, 225 },
    { 13, 325,  39 }, { 14, 325, 132 }, { 15, 325, 225 },
    { 16, 399,  39 }, { 17, 399, 132 }, { 18, 399, 225 },
    { 60, 477,  39 }, { 61, 477, 132 }, { 62, 477, 225 },
    { 63, 551,  39 }, { 64, 551, 132 }, { 65, 551, 225 },
};

// 点中头像时播的音效：lua rwlb 表里的 音效 字段，文件在 data/角色音效/<名>.wav
static const char* kAvatarSound[24] = {
    "逍遥生.wav", "剑侠客.wav", "猛壮士.wav", "俏千金.wav", "飞燕女.wav", "英女侠.wav",
    "巨魔王.wav", "夺命妖.wav", "虎头怪.wav", "狐美人.wav", "骨精灵.wav", "小蛮妖.wav",
    "神天兵.wav", "龙战将.wav", "智圣仙.wav", "舞天姬.wav", "精灵仙.wav", "玄剑娥.wav",
    "猎魂引.wav", "无涯子.wav", "祭剑魂.wav", "夜溪灵.wav", "幽梦影.wav", "墨衣行.wav",
};

// 角色创建.lua 的 rwlb（介绍按外形顺序 1..24）
static const char* kIntro[24] = {
    "逍遥生\n【种族】人【性别】男\n【武器】扇或剑\n一袭白衫一把铁扇或一柄长剑,凭此三物而走遍江湖。与一般武夫不同的是,他们在快意恩仇之余,也喜欢舞文弄墨。",
    "剑侠客\n【种族】人【性别】男\n【武器】剑或锤\n潇洒倜傥，风度不凡。或手执长剑，或手握双锤，锄强扶弱，直指世间一切不平事。儿女情，英雄意，都付笑谈中。",
    "猛壮士\n【种族】人【性别】男\n【武器】斧头或拳套\n豪迈而不拘小节，讲义气重情谊，一身肝胆，不畏强暴，是响当当的好汉。外表虽然粗犷，但内心也有着细腻的一面。",
    "俏千金\n【种族】人【性别】女\n【武器】刀或枪\n出身于富贵之家，家门显赫，却不喜欢养尊处优；向往独立，渴望自由，因此而自习得一手好刀法及枪法，令人不敢小窥。",
    "飞燕女\n【种族】人【性别】女\n【武器】钩或鞭\n从小被异人带进深山修炼武艺，爱用钩和鞭子，喜欢大自然，身轻如燕，生性自然跳脱，活泼可爱，是个天生的乐观派。",
    "英女侠\n【种族】人【性别】女\n【武器】刀或棒\n名士之女，贤淑端庄，有着一股与生俱来的浩然正气。擅使短刀或棒杖，有爱心，路见不平必拔刀相助，是个巾帼不让须眉的女侠。",
    "巨魔王\n【种族】魔【性别】男\n【武器】刀或枪\n魔族之子，以庞大的身形及天生的神力而著称。钟情的武器是大刀和枪矛，挥舞起来虎虎有声，令对手不战而退。",
    "夺命妖\n【种族】魔【性别】男\n【武器】刀或幡\n有阴间“夺命杀手”之称。不喜欢硬打硬拼，刀走偏锋，专攻对手弱点；还有独门武器招魂幡，夺命勾魂，实是厉害非常。",
    "虎头怪\n【种族】魔【性别】男\n【武器】棒或枪\n足智多谋，力量与智慧的结合体。他们并不一味地依赖于与生俱来的魔族之力，而是尽可能多地拓展自己的潜能。拿手武器是棒杖和枪矛。",
    "狐美人\n【种族】魔【性别】女\n【武器】爪或鞭\n天生对动物有着特别的感情，爱与动物为伴；驯有一妖狐，使得一手好鞭法，好胜心强，喜欢追求各种刺激和挑战。",
    "骨精灵\n【种族】魔【性别】女\n【武器】棒或剑\n由不死白骨吸取天地养分多年所化而成的妖精，对世间的许多事物都抱有一颗好奇之心。爱好和平，但受侵犯时也会以棒杖或短剑来出击自卫",
    "小蛮妖\n【种族】魔【性别】女\n【武器】钩或刀\n刁蛮任性，性格泼辣，红色头饰和带刺的护腕使之显得与众不同。擅使单刀，刀法干脆利落；还有一双对钩，挥动起来也是得心应手。",
    "神天兵\n【种族】仙【性别】男\n【武器】枪或锤\n昔日殷商守城将，一身殉国千古闻，玉帝感其刚烈，特拔擢为南天王座下天兵，性刚直，势威猛，气韵不凡。",
    "龙战将\n【种族】仙【性别】男\n【武器】棒或爪\n身经百战的天界神将，不怒自威，一支舞得出神入化的棒仗和一对无坚不摧的利爪均是挡者披靡，让不少敌人闻风丧胆。",
    "智圣仙\n【种族】仙【性别】男\n【武器】浮尘或剑\n修道多年的神仙，以一把随身携带、伤人于无形的浮尘和利剑为除敌的武器。最可怕还是他们睿智的头脑，不轻易为敌人的挑衅所动。",
    "舞天姬\n【种族】仙【性别】女\n【武器】飘带或棒\n美貌、优雅而高贵，讲究穿着和打扮。攻击时使用长棒或彩带，看似无力，但经她们的手施出时却让人不可轻视。",
    "精灵仙\n【种族】仙【性别】女\n【武器】拳套或环\n精灵调皮，爱恶作剧和开些善意的玩笑。性格好动，因圆刀的外形可爱而选择了它作为防身武器，又因孩子气而喜欢上了拳套。",
    "玄剑娥\n【种族】仙【性别】女\n【武器】枪或剑\n神将之后，自小习武，因此不像普通女仙般喜欢脂粉，而独钟于武学；尤其擅长枪矛和长剑。平时性格温和，但到了比武场则是判若两人。",
    "猎魂引\n【种族】鬼【性别】男\n【武器】枪或拳套\n一个无忧无虑的草根少年，生时打猎为生，死后依然喜欢和小动物一起生活在丛林里。",
    "无涯子\n【种族】鬼【性别】男\n【武器】幡或书\n生前是容貌俊秀，文采出众的皇子。",
    "祭剑魂\n【种族】鬼【性别】男\n【武器】刀或剑\n每一把神兵名剑都是有意识的。兵器饮血越多，这种意识就会越强烈，最后脱离剑体，化而为灵。",
    "夜溪灵\n【种族】鬼【性别】女\n【武器】灯笼或环\n幽冥地府阴阳河中水灯化成的小鬼仙。",
    "幽梦影\n【种族】鬼【性别】女\n【武器】环或飘带\n生于深宅大院，自幼受到良好的教育，才名四起，被人比作再世谢道韫。正值豆蔻年华，却被父母指婚嫁给纨绔子弟。心中另有所爱的她不愿成为政治婚姻的牺牲品，再几经反抗却无计可施之后，自尽抗婚。",
    "墨衣行\n【种族】鬼【性别】女\n【武器】鞭或勾\n生前是武艺高强，快意恩仇的江湖女子，在江湖恩怨中不幸殒命。他们漠视生死，独来独往，荡尽泉下不平事。",
};

static bool ReadFileBytes(const std::string& path, std::vector<uint8_t>& out)
{
    // Windows 上 std::ifstream 只认当前代码页，中文文件名（骰子.tcp）必须转 GBK
    std::ifstream in(Utf8ToGbk(path).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// ===================== 基础 =====================
LoginScene::LoginScene(SDL_Renderer* renderer)
{
    mRenderer = renderer;
    // 中央提示弹窗按登录页的设计分辨率 640x480 初始化（贴图/音效只加载一次，进游戏后 RunGame 会再改屏幕尺寸）
    // 文字层也在这里先初始化，否则登录阶段的提示弹窗只有底框、没有文字
    TextRender::Get().Init(mRenderer);
    NoticeWindow::Get().Init(mRenderer, 640, 480);
    if (!TTF_WasInit()) TTF_Init();

    // lua 客户端的字体在 data/font（角色创建页的 __res.F13 就是这里的 simsun.ttc 12 号）
    mLuaFontFile = ResDataPath("font/simsun.ttc");
    {
        std::ifstream probe(Utf8ToGbk(mLuaFontFile).c_str(), std::ios::binary);
        if (!probe.good()) mLuaFontFile = ResDataPath("font/sun.ttf");
    }

    mFont   = TTF_OpenFont(ResDataPathGbk("font/sun.ttf").c_str(), 16);
    mFontSm = TTF_OpenFont(ResDataPathGbk("font/sun.ttf").c_str(), 14);

    mSelBox = Sprite("gires2/login/selectrole.tca");

    BuildLoginPage();
    BuildSelectPage();
    BuildCreatePage();

    #if defined(GDXY2_ANDROID)
    // 安卓不在这里开文本输入：这会把手机输入法在启动页就顶出来（用户实测如此）。
    //   安卓走「点输入框 -> TextBox::SetFocused(true) -> SDL_StartTextInput()」。
#else
    SDL_StartTextInput();   // 桌面：名字输入要中文输入法
#endif
}

LoginScene::~LoginScene()
{
    ClearPreview();       // 预览动画的 Was 必须在 renderer 还活着时销毁
    for (auto& kv : mFontBySize) if (kv.second) TTF_CloseFont(kv.second);
    mFontBySize.clear();
    if (mBoxName) mBoxName.reset();
    if (mFontSm)  { TTF_CloseFont(mFontSm);  mFontSm = nullptr; }
    if (mFont)    { TTF_CloseFont(mFont);    mFont = nullptr; }
    mPool.clear();
    for (auto& kv : mTgaPool) if (kv.second) kv.second->Release();
    mTgaPool.clear();
    TTF_Quit();
}

// photo/*.tga 是真 TGA 位图（65x85 头像 / 大立绘），不是 WAS 精灵，走 Image 解码
Image* LoginScene::Tga(const std::string& resPath)
{
    auto it = mTgaPool.find(resPath);
    if (it != mTgaPool.end()) return it->second;

    Image* img = Image::CreateFromFile(ResDataPathGbk(resPath.c_str()).c_str());
    mTgaPool[resPath] = img;      // 可能是 nullptr，也算缓存，避免每帧重试
    return img;
}
Was* LoginScene::Sprite(const std::string& resPath)
{
    if (!mRenderer) return nullptr;
    auto it = mPool.find(resPath);
    if (it != mPool.end()) return it->second.get();

    std::vector<uint8_t> buf;
    bool ok = false;

    // ⓪ 项目自带的 assets\*.was（登录页三颗按钮）——直接按工程相对路径读
    const std::string assetPrefix = std::string(ResAssetsDir()) + "\\";
    if (resPath.size() > assetPrefix.size() &&
        resPath.compare(0, assetPrefix.size(), assetPrefix) == 0)
    {
        std::unique_ptr<Was> w(new Was());
        if (!w->Load(mRenderer, resPath.c_str())) return nullptr;
        Was* raw = w.get();
        mPool[resPath] = std::move(w);
        return raw;
    }

    // ① 解包目录（登录阶段用这个）
    std::string loose = ResDataPath(resPath.c_str());
    if (ReadFileBytes(loose, buf)) ok = true;

    // ② WDF 兜底（如果之前已经 LoadAll 过）
    if (!ok)
    {
        std::string bs = resPath;
        for (auto& ch : bs) if (ch == '/') ch = '\\';
        if (WdfManager::Instance().GetResourceByName(bs, buf) && !buf.empty()) ok = true;
    }
    if (!ok) return nullptr;

    std::unique_ptr<Was> w(new Was());
    bool loaded = false;
    if (resPath.size() > 4 && resPath.substr(resPath.size() - 4) == ".was")
        loaded = w->Load(mRenderer, loose.c_str());
    else
        loaded = w->LoadFromMemory(mRenderer, buf.data(), buf.size());
    if (!loaded) return nullptr;

    Was* raw = w.get();
    mPool[resPath] = std::move(w);
    return raw;
}

// lua 的字体对象：__res.F13 = getfont('simsun.ttc', 12)、F14 = 14、F16B = 16 粗体…
// 这里按 (字号, 粗体) 缓存，字体文件优先取 lua 客户端的 data/font/simsun.ttc
TTF_Font* LoginScene::Font(int size, bool bold)
{
    if (size <= 0) size = 12;
    int key = size * 2 + (bold ? 1 : 0);
    auto it = mFontBySize.find(key);
    if (it != mFontBySize.end()) return it->second;

    if (!TTF_WasInit()) TTF_Init();
    TTF_Font* f = TTF_OpenFont(Utf8ToGbk(mLuaFontFile).c_str(), size);
    if (!f) f = TTF_OpenFont(ResDataPathGbk("font/sun.ttf").c_str(), size);   // 兜底
    if (f && bold) TTF_SetFontStyle(f, TTF_STYLE_BOLD);

    mFontBySize[key] = f;   // 失败也缓存 nullptr，避免每帧重试打开
    Log("[FONT] %d 号%s -> %s（%d）\n", size, bold ? "粗体" : "",
        mLuaFontFile.c_str(), f ? 1 : 0);
    return f;
}

void LoginScene::Text(SDL_Renderer* r, const std::string& utf8, int x, int y,
                      SDL_Color c, bool center, TTF_Font* font)
{
    TTF_Font* f = font ? font : mFont;
    if (!f || utf8.empty()) return;
    SDL_Surface* s = TTF_RenderUTF8_Blended(f, utf8.c_str(), c);
    if (!s) return;
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, s);
    if (t)
    {
        SDL_Rect d = { center ? x - s->w / 2 : x, y, s->w, s->h };
        SDL_RenderCopy(r, t, nullptr, &d);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

// 介绍文本：按 \n 断行 + 超宽自动折行（lua 的文本框是 (243,330,266,100)）
void LoginScene::TextIn(SDL_Renderer* r, const std::string& utf8, int x, int y, int wrap,
                        SDL_Color c, TTF_Font* font, int lineH)
{
    TTF_Font* f = font ? font : mFont;
    if (!f) return;
    std::string line;
    int yy = y;
    auto flush = [&]() {
        Text(r, line, x, yy, c, false, f);
        yy += lineH;
        line.clear();
    };
    size_t i = 0;
    while (i < utf8.size())
    {
        if (yy + lineH > y + 100) break;            // 高度只给 100（lua 文本框高度）
        // 取一个 UTF-8 字符
        unsigned char ch = (unsigned char)utf8[i];
        int n = ch < 0x80 ? 1 : (ch >> 5) == 0x6 ? 2 : (ch >> 4) == 0xE ? 3 : 4;
        std::string one = utf8.substr(i, n);
        i += n;
        if (one == "\n") { flush(); continue; }
        std::string probe = line + one;
        int w = 0, h = 0;
        TTF_SizeUTF8(f, probe.c_str(), &w, &h);
        if (w > wrap && !line.empty()) { flush(); probe = one; }
        line = probe;
    }
    if (!line.empty() && yy + lineH <= y + 101) flush();
}

// 登录三页各有自己的设计分辨率：启动页沿用旧的 800x600 素材，
// 创建/选择页照 lua 客户端是 640x480；窗口多大都按比例居中缩放。
static void LoginView(SDL_Renderer* r, int lw, int lh, float* s, int* vx, int* vy)
{
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(r, &ow, &oh);
    if (ow <= 0 || oh <= 0) { ow = 800; oh = 600; }
    float k = (float)ow / (float)lw;
    float k2 = (float)oh / (float)lh;
    if (k2 < k) k = k2;
    if (k <= 0.0f) k = 1.0f;
    if (s)  *s = k;
    if (vx) *vx = (int)((ow - lw * k) * 0.5f);
    if (vy) *vy = (int)((oh - lh * k) * 0.5f);
}

// ===================== 按钮 =====================
// ===================== 启动页 =====================
// 完全照 lua 游戏开始.lua 的「初始化+显示」：素材、叠放顺序、坐标一一对应；
// 按钮表只留「进入游戏」「退出游戏」两项，坐标仍用 lua 的 (475, 85) 与 (475, 335)。
void LoginScene::BuildLoginPage()
{
    mBgFall  = Sprite("gires2/login/fall.tcp");
    mBgFore  = Sprite("gires2/login/background.tcp");
    mBgWater = Sprite("gires2/login/water.tcp");
    mBgDim   = Sprite("gires2/login/dim.tcp");
    mBgStick = Sprite("gires2/login/stick.tcp");
    mBgLight = Sprite("gires2/login/light.tcp");
    mBgLine1 = Sprite("gires2/login/line1.tcp");
    mBgLine2 = Sprite("gires2/login/line2.tcp");
    mBgLogo  = Sprite("gires2/0xE8FD733B.tcp");
    mBgLogo1 = Sprite("gires2/0xFF997CF6.tcp");

    // lua 里这四个是 播放(true) 的循环动画
    for (Was* a : { mBgFall, mBgWater, mBgDim, mBgLight })
        if (a) { a->SetLoop(true); a->Play(); }

    mLoginBtns.clear();
    mLoginBtns.resize(2);
    {
        WasButton& b = mLoginBtns[0];
        b.InitFromSprite(mRenderer, Sprite("gires2/login/btn_login.tcp"));
        b.SetPosition(475, 85);
        b.OnClick = [this]() { EnterSelectPage(); };
    }
    {
        WasButton& b = mLoginBtns[1];
        b.InitFromSprite(mRenderer, Sprite("gires2/login/btn_exit.tcp"));
        b.SetPosition(475, 335);
        b.OnClick = [this]() { mResult = LOGIN_EXIT; mFinished = true; };
    }
}

// ===================== 角色选择页 =====================
void LoginScene::BuildSelectPage()
{
    // lua：单选按钮('角色'..i, 129, 199 + i*25 - 25, 135, 16) → 第一行 y=199
    mRoleRowPos.clear();
    for (int i = 0; i < 6; ++i) mRoleRowPos.push_back({ 129, 199 + i * 25 });

    mSelectBtns.clear();
    mSelectBtns.resize(3);
    {
        WasButton& b = mSelectBtns[0];   // 创建角色
        b.InitFromSprite(mRenderer, Sprite("gires2/login/create.tca"));
        b.SetPosition(41, 398);
        b.OnClick = [this]() { EnterCreatePage(); };
    }
    {
        WasButton& b = mSelectBtns[1];   // 进入游戏
        b.InitFromSprite(mRenderer, Sprite("gires2/login/login.tca"));
        b.SetPosition(243, 398);
        b.OnClick = [this]() {
            // 自动更新期间不允许进地图：新版 exe 只能在这里替换重启，
            // 一旦进了游戏就再也没有安全点，下载完也没法重启（旧逻辑的坑）
            if (mUpdLock)
            {
                SetToast(mUpdText.empty() ? "正在更新客户端，请等待下载完成后自动重启" : mUpdText, true);
                return;
            }
            // 单机：没有角色就不能进游戏，且必须给出原因（原来是无提示静默返回）
            if (mRoles.empty())
            {
                SetToast("请先在「创建角色」里建一个角色，再进入游戏", true);
                return;
            }
            if (mSelRole < 0 || mSelRole >= (int)mRoles.size())
            {
                SetToast("请先选择一个角色", true);
                return;
            }
            mRoleId = mRoles[mSelRole].id;
            ClearPreview();          // 进入游戏前确保创建页预览动画/音效已释放
            mResult = LOGIN_ENTER_GAME;
            mFinished = true;
        };
    }
    {
        WasButton& b = mSelectBtns[2];   // 返回
        b.InitFromSprite(mRenderer, Sprite("gires2/login/cancel.tca"));
        b.SetPosition(143, 398);
        b.OnClick = [this]() { mPage = PAGE_LOGIN; };
    }
}

void LoginScene::EnterSelectPage()
{
    ClearPreview();          // 创建页的两个预览动画用完就放掉，不带到选角页
    ListRoles(mRoles, 6);
    if (mSelRole >= (int)mRoles.size()) mSelRole = (int)mRoles.size() - 1;
    if (mSelRole < 0) mSelRole = 0;
    mPage = PAGE_SELECT;

    // 选中的大立绘
    mLargeFace = nullptr;
    mLargeFaceKey.clear();
    if (!mRoles.empty())
    {
        int icon = mRoles[mSelRole].icon ? mRoles[mSelRole].icon : mRoles[mSelRole].shape;
        char p[96];
        snprintf(p, sizeof(p), "photo/facelarge/%d.tga", icon);
        mLargeFaceKey = p;
        mLargeFace = Tga(mLargeFaceKey);
    }
    mSelectBtns[0].SetEnabled((int)mRoles.size() < 6);   // 满 6 个不许再建
}

void LoginScene::RenderSelect(SDL_Renderer* r)
{
    if (Was* bg = Sprite("gires2/login/selectplayer.tcp"))
    {
        bg->SetFrame(0);
        bg->Render(r, 0, 0);
    }

    if (mLargeFace)
        ImageRenderer::Draw(r, mLargeFace, 206.0f, 78.0f, 1.0f, 0);

    // lua 角色选择.lua 的字体：
    //   种族/性别 → F15（simsun 15，选中后 '#cffffff' 纯白）
    //   等级      → F15B（simsun 14 粗体，颜色 187,165,75）
    //   角色行    → F14（simsun 14，纯白；选中行前缀 "(√)"）
    TTF_Font* f15 = Font(15)     ? Font(15)     : mFont;
    TTF_Font* f15b= Font(14,true)? Font(14,true): f15;   // lua F15B = simsun 14 + BOLD + 置颜色(187,165,75)
    TTF_Font* f14 = Font(14)     ? Font(14)     : mFontSm;
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Color lvl   = { 187, 165,  75, 255 };   // F15B 自带的置颜色(187,165,75)
    if (!mRoles.empty())
    {
        const RoleBrief& b = mRoles[mSelRole];
        static const char* kRace[5] = { "", "人", "魔", "仙", "鬼" };
        static const char* kSex[3]  = { "", "男", "女" };
        Text(r, (b.race >= 1 && b.race <= 4) ? kRace[b.race] : "人", 147, 149, white, false, f15);
        Text(r, (b.sex  >= 1 && b.sex  <= 2) ? kSex[b.sex]   : "男", 147, 122, white, false, f15);
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", b.level);
        Text(r, buf, 147, 95, lvl, false, f15b);
    }

    for (int i = 0; i < 6; ++i)
    {
        if (i >= (int)mRoles.size()) break;
        const RoleBrief& b = mRoles[i];
        std::string line = (i == mSelRole ? "(√)" : "   ") + b.name;
        // lua 两种精灵都是纯白（不是选中才变白）
        Text(r, line, mRoleRowPos[i].first, mRoleRowPos[i].second, white, false, f14);
    }

    for (auto& b : mSelectBtns) b.Render();
}

// ===================== 角色创建页 =====================
void LoginScene::BuildCreatePage()
{
    if (Was* w = Sprite("gires2/0x4B291E02.tcp")) w->SetFrame(0);

    mAvatars.clear();
    for (const auto& e : kAvatarGrid)
    {
        Avatar a;
        a.shape = e.shape;
        a.x = e.x;
        a.y = e.y;
        char p[96];
        snprintf(p, sizeof(p), "photo/facebig/%d.tga", e.shape);
        a.img = Tga(p);
        mAvatars.push_back(a);
    }

    // lua: 创建文本输入('角色名称', 351, 438, 110, 16)，字体同样走客户端 simsun
    mBoxName.reset(new TextBox(Font(16) ? Font(16) : mFont, SDL_Color{ 255, 255, 255, 255 }, 110, 16));
    if (mBoxName)
    {
        mBoxName->SetPosition(351, 438);
        mBoxName->SetMaxLength(14);
#if !defined(GDXY2_ANDROID)
        mBoxName->SetFocused(true);      // 桌面：进页面就能直接打字
#endif
        // 安卓：不能在这里抢焦点，否则 SDL_StartTextInput() 会把手机输入法
        //   在启动页/角色页就顶出来（用户实测就是这样）。安卓一律「点了才聚焦」。
    }
#if !defined(GDXY2_ANDROID)
    mNameFocus = true;
#else
    mNameFocus = false;
#endif

    mCreateBtns.clear();
    mCreateBtns.resize(4);
    {
        WasButton& b = mCreateBtns[0];   // 创建
        b.InitFromSprite(mRenderer, Sprite("gires2/login/create.tca"));
        b.SetPosition(525, 340);
        b.OnClick = [this]() { DoCreate(); };
    }
    {
        WasButton& b = mCreateBtns[1];   // 取消
        b.InitFromSprite(mRenderer, Sprite("gires2/login/cancel.tca"));
        b.SetPosition(525, 382);
        b.OnClick = [this]() { EnterSelectPage(); };
    }
    {
        WasButton& b = mCreateBtns[2];   // 离开
        b.InitFromSprite(mRenderer, Sprite("gires2/login/exit.tca"));
        b.SetPosition(525, 424);
        b.OnClick = [this]() { ClearPreview(); mPage = PAGE_LOGIN; };
    }
    {
        WasButton& b = mCreateBtns[3];   // 骰子
        b.InitFromSprite(mRenderer, Sprite("gires3/other/骰子.tcp"));
        b.SetPosition(470, 432);
        b.OnClick = [this]() {
            if (mBoxName) mBoxName->SetText(RandomRoleName());
        };
    }
}

void LoginScene::EnterCreatePage()
{
    mSelAvatar = 1;          // lua 角色创建.lua 初始 选中=1（选中框落在逍遥生，预览跑 1 / 19）
    for (auto& a : mAvatars) { a.hover = false; a.pressed = false; }
#if defined(GDXY2_ANDROID)
    // 安卓不自动聚焦：等玩家点名字框再唤输入法（否则一进页面就弹键盘）
    if (mBoxName) mBoxName->Clear();
    mNameFocus = false;
#else
    if (mBoxName) { mBoxName->Clear(); mBoxName->SetFocused(true); }
    mNameFocus = true;
#endif
    mPage = PAGE_CREATE;
    RefreshPreview();
}

// ===================== 创建页的两个小动画 =====================
// lua 角色创建.lua 的口径：
//   初始化 self.动画 = 动作{外形=1, 模型='guard'}，self.动画2 = 动作{外形=19, 模型='guard'}
//   左键弹起 → 动画 = 动作{外形 = v.外形, 模型='attack'}:置循环(true)
//               动画2 = 动作{外形 = (i>18 ? v.外形+6 : v.外形+18), 模型='attack'}:置循环(true)
//   显示 → 动画:显示(70,435)、动画2:显示(190,435)
// 这里的取舍：只按需解析「当前选中」的那一份 attack.tcp（模型='attack' 在 lua 里也只加载这一个动作），
// 换人时先释放旧纹理再解析新的，全程常驻 2 份，不会随着点 24 个头像而累积。
static const int kPrevLX = 70,  kPrevLY = 435;
static const int kPrevRX = 190, kPrevRY = 435;

void LoginScene::RefreshPreview()
{
    int sL = 1, sR = 19;
    if (mSelAvatar > 0 && mSelAvatar <= (int)mAvatars.size())
    {
        sL = mAvatars[mSelAvatar - 1].shape;
        sR = (mSelAvatar > 18) ? sL + 6 : sL + 18;
    }
    mPrevWantL = sL;
    mPrevWantR = sR;

    // 鼠标提前停在目标头像上时，mHoverL/R 已经把这一对 attack 解码好了。
    // 点击时直接接管这两份，不再同步读盘/建纹理（没有预载到才退回即时解析）。
    if (mHoverAvatar == mSelAvatar &&
        mHoverL.was && mHoverR.was &&
        mHoverL.shape == sL && mHoverR.shape == sR)
    {
        if (mPrevL.was) mPrevL.was.reset();
        if (mPrevR.was) mPrevR.was.reset();
        mPrevL.was = std::move(mHoverL.was);
        mPrevR.was = std::move(mHoverR.was);
        mPrevL.shape = sL;
        mPrevR.shape = sR;
        mHoverL.shape = 0;
        mHoverR.shape = 0;
        mHoverAvatar = 0;
        mHoverDirty = false;
        mHoverDelay = 0.0f;
        Log("[PREVIEW] 使用悬停预载 外形 %d / %d\n", sL, sR);
        return;
    }

    // lua 角色创建.lua 的「左键弹起」是立刻 new 两个 attack 动作对象，没有延迟。
    // 这里同样立即换，不再用 0.12s 去抖：去抖期间动画会停更，点一下会明显顿一下。
    LoadPreview(mPrevL, mPrevWantL);
    LoadPreview(mPrevR, mPrevWantR);
    if (mHoverAvatar == mSelAvatar) mHoverDirty = false;
}

bool LoginScene::LoadPreview(PreviewAnim& pv, int shape)
{
    if (!mRenderer || shape <= 0) return false;
    if (pv.was && pv.shape == shape) return true;   // 同一外形，直接复用，不重复解码

    if (pv.was)
    {
        Log("[PREVIEW] 释放旧包 外形 %d\n", pv.shape);
        pv.was.reset();      // 先 Destroy 旧的（SDL 纹理一起释放），峰值内存固定
    }
    pv.shape = 0;

    char rel[64];
    snprintf(rel, sizeof(rel), "shape/char/%04d/attack.tcp", shape);
    std::vector<uint8_t> buf;
    if (!ReadFileBytes(ResDataPath(rel), buf) || buf.empty())
    {
        Log("[PREVIEW] 外形 %d 的 %s 读不到\n", shape, rel);
        return false;
    }
    Uint32 t0 = SDL_GetTicks();
    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(mRenderer, buf.data(), buf.size()))
    {
        Log("[PREVIEW] 外形 %d 的 attack.tcp 解析失败（%zu 字节）\n", shape, buf.size());
        return false;
    }
    w->SetLoop(true);
    w->Play();
    pv.was = std::move(w);
    pv.shape = shape;
    Log("[PREVIEW] 已加载 外形 %d attack（%zu KB，%d 帧，%ums）\n",
        shape, buf.size() / 1024, pv.was->GetTotalFrames(), (unsigned)(SDL_GetTicks() - t0));
    return true;
}

void LoginScene::ClearPreview()
{
    bool had = (mPrevL.was || mPrevR.was || mHoverL.was || mHoverR.was);
    if (mPrevL.was) mPrevL.was.reset();
    if (mPrevR.was) mPrevR.was.reset();
    if (mHoverL.was) mHoverL.was.reset();
    if (mHoverR.was) mHoverR.was.reset();
    mPrevL.shape = 0;
    mPrevR.shape = 0;
    mHoverL.shape = 0;
    mHoverR.shape = 0;
    mHoverAvatar = 0;
    mHoverDirty = false;
    mHoverDelay = 0.0f;
    if (had) Log("[PREVIEW] 释放创建页预览动画（含悬停预载）\n");
    mAvatarSfx.Free();       // 角色音效也放掉（2MB 左右，别带出创建页）
    mAvatarSfxIdx = -1;
}

// lua 角色创建.lua：按钮:左键弹起() 里
//   if 当前音效 then 当前音效:停止() end
//   当前音效 = __res:getmusic('角色音效/%s', v.音效); 当前音效:播放()
// 同一个头像连点也是「停了再播」；换头像则换成新的那份。
void LoginScene::PlayAvatarSound(int idx)
{
    if (idx < 0 || idx >= 24) return;
    const char* file = kAvatarSound[idx];
    if (!file) return;

    if (mAvatarSfxIdx == idx && mAvatarSfx.IsLoaded())
    {
        mAvatarSfx.Stop();                     // 同一个：不重复解码，停了重播
        bool ok = mAvatarSfx.Play();
        Log("[SFX] 重播 %s -> %d\n", file, ok ? 1 : 0);
        return;
    }

    mAvatarSfx.Free();                         // 先放掉上一个，常驻只留一份
    mAvatarSfxIdx = -1;

    char rel[80];
    snprintf(rel, sizeof(rel), "角色音效/%s", file);
    std::vector<uint8_t> buf;
    if (!ReadFileBytes(ResDataPath(rel), buf) || buf.empty())
    {
        Log("[SFX] 读不到 %s\n", rel);
        return;
    }
    Uint32 t0 = SDL_GetTicks();
    bool loaded = mAvatarSfx.LoadFromMemory(buf.data(), buf.size());
    if (!loaded) loaded = mAvatarSfx.LoadFromMemory(buf.data(), buf.size());   // 偶发失败再试一次
    if (!loaded)
    {
        int freq = 0, ch = 0; Uint16 fmt = 0;
        int mixer = Mix_QuerySpec(&freq, &fmt, &ch);
        Log("[SFX] %s 解码失败（%zu KB，mixer=%d %d/%d/0x%04X）\n",
            rel, buf.size() / 1024, mixer, freq, ch, (unsigned)fmt);
        return;
    }
    mAvatarSfx.SetVolume(100);
    mAvatarSfxIdx = idx;
    bool ok = mAvatarSfx.Play();
    Log("[SFX] %s（%zu KB，解码+起播 %ums）播放=%d\n",
        rel, buf.size() / 1024, (unsigned)(SDL_GetTicks() - t0), ok ? 1 : 0);
}

void LoginScene::DoCreate()
{
    std::string name = mBoxName ? mBoxName->GetText() : std::string();
    if (name.empty())
    {
        SetToast("名字太短啦！");
        return;
    }
    if (mSelAvatar <= 0 || mSelAvatar > (int)mAvatars.size())
    {
        SetToast("请选择一个角色！");
        return;
    }
    int shape = mAvatars[mSelAvatar - 1].shape;
    std::string err;
    long long id = CreateRole(name, shape, err);
    if (id == 0)
    {
        SetToast(err.empty() ? "数据库错误" : err);
        return;
    }

    ClearPreview();                 // 建号成功：离开创建页前先释放两份预览动画和角色音效
    ListRoles(mRoles, 6);           // 重新读列表
    mSelRole = (int)mRoles.size() - 1;

    // 建号送整套装备：lua 新手剧情 进度10/11 发的 _新手装备[原形] 5 件（部位 2/4/5/6/10）
    // 这里在建号时一次性放进背包（走「物品」表 数据 blob，含 等级需求/属性要求/基本属性）
    // 送完装备再送一套战斗用药（气血药/魔法药）：入库口径与商城购买道具完全一致
    //   （ItemStore::AddNamed：可叠先并入同类行，其余按 6x4 背包空位新建）
    {
        RoleInfo ri;
        if (LoadRole(id, ri))
        {
            std::string eqErr;
            int n = EquipAction::GrantStarterSet(ri, shape, &eqErr);
            Log("[EQUIP] 建号送装 id=%lld 原形=%d 件数=%d %s\n",
                id, shape, n, eqErr.empty() ? "" : eqErr.c_str());

            std::string potErr;
            int pk = EquipAction::GrantStarterItems(ri, &potErr);
            Log("[ITEM] 建号送战斗药 id=%lld 种类=%d %s\n",
                id, pk, potErr.empty() ? "" : potErr.c_str());

            // 初始化新手任务：lua 对象\角色\角色.lua:65-71 —— 首次登录给
            //   新手剧情（任务栏可见，不可取消，详情=进度1）
            //   引导_升级检测（是否隐藏=true，任务栏不显示）
            // lua 里这段在 角色_初始化 里做（建号后第一次进游戏就触发），本工程建号就落库
            std::string questErr;
            int qn = QuestStore::GrantNewbieQuests(ri, &questErr);
            Log("[QUEST] 建号初始化新手任务 id=%lld 条数=%d %s\n",
                id, qn, questErr.empty() ? "" : questErr.c_str());
        }
        else
        {
            Log("[EQUIP] 建号送装失败：LoadRole(%lld) 读不到角色\n", id);
        }
    }

    EnterSelectPage();              // 顺便刷新大立绘/按钮状态
    SetToast("角色创建成功", false);
    mSelAvatar = 0;
    if (mBoxName) mBoxName->Clear();
}

void LoginScene::RenderCreate(SDL_Renderer* r)
{
    if (Was* bg = Sprite("gires2/0x4B291E02.tcp"))
    {
        bg->SetFrame(0);
        bg->Render(r, 0, 0);
    }

    // 两个 attack 小动画（lua 的 动画/动画2，坐标原样照抄）
    if (mPrevL.was) mPrevL.was->Render(r, kPrevLX, kPrevLY);
    if (mPrevR.was) mPrevR.was->Render(r, kPrevRX, kPrevRY);

    // 24 个头像（选中框照 lua：选中坐标就是头像坐标）
    for (size_t i = 0; i < mAvatars.size(); ++i)
    {
        Avatar& a = mAvatars[i];
        if (!a.img) continue;
        int off = a.pressed ? 1 : 0;      // lua：按下帧把同一张图画在 (1,1)，悬停不动
        ImageRenderer::Draw(r, a.img, (float)(a.x + off), (float)(a.y + off), 1.0f, 0);
        if ((int)i + 1 == mSelAvatar && mSelBox)
        {
            mSelBox->SetFrame(0);
            mSelBox->Render(r, a.x, a.y);
        }
    }

    // 介绍：lua 角色创建.lua 用 __res.F13（simsun.ttc 12 号），框 (243,330,266,100)
    TTF_Font* fIntro = Font(12);
    if (mSelAvatar > 0) TextIn(r, kIntro[mSelAvatar - 1], 243, 330, 266,
                              SDL_Color{ 235, 225, 195, 255 }, fIntro, 16);
    else                Text(r, "请选择一个角色", 243, 330,
                             SDL_Color{ 200, 195, 175, 255 }, false, fIntro);

    // 名字输入框：和聊天框同一个 TextBox，只画文本 + 光标竖线（lua 没有额外输入框描边）
    if (mBoxName)
    {
        SDL_Rect br = mBoxName->GetBounds();
        mBoxName->Draw(r, br.x, br.y);

        // 中文输入法候选窗跟随输入框（与主程序底部聊天框同一做法）
        if (mBoxName->IsFocused())
        {
            float s = 1.0f; int vx = 0, vy = 0;
            LoginView(r, 640, 480, &s, &vx, &vy);
            SDL_Rect ime{ (int)(vx + br.x * s), (int)(vy + br.y * s),
                          (int)(br.w * s), (int)(br.h * s) };
            SDL_SetTextInputRect(&ime);
        }
    }

    for (auto& b : mCreateBtns) b.Render();
}

// ===================== 提示条 =====================
void LoginScene::SetToast(const std::string& utf8, bool isError)
{
    mToast = utf8;
    mToastTtl = 3.0f;
    mToastErr = isError;
}

// 外部提示：走中央提示弹窗（和游戏里「购买成功」同一套外观 + 音效 + 2 秒自动消失）
void LoginScene::ShowToast(const std::string& utf8, bool isError)
{
    (void)isError;      // 中央弹窗自带配色，这里不再区分红/绿
    NoticeWindow::Get().Add(utf8);
}

// 自动更新锁：更新（查版本/下载/待重启）期间锁住「进入游戏」
void LoginScene::SetUpdateLock(bool locked, const std::string& utf8Text)
{
    mUpdLock = locked;
    mUpdText = utf8Text;
}

void LoginScene::RenderToast(SDL_Renderer* r, int lw, int lh)
{
    if (mToast.empty() || mToastTtl <= 0.0f || !mFont) return;
    SDL_Color tc;
    tc.r = (Uint8)(mToastErr ? 255 : 120);
    tc.g = (Uint8)(mToastErr ? 110 : 235);
    tc.b = (Uint8)(mToastErr ? 100 : 140);
    tc.a = 255;
    SDL_Surface* s = TTF_RenderUTF8_Blended(mFont, mToast.c_str(), tc);
    if (!s) return;
    SDL_Texture* t = SDL_CreateTextureFromSurface(r, s);
    if (t)
    {
        int ty = lh - 24;   // 贴底，别压住名字框(438)和按钮(424~461)
        SDL_Rect box = { (lw - s->w) / 2 - 8, ty, s->w + 16, s->h + 6 };
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 20, 18, 14, 210);
        SDL_RenderFillRect(r, &box);
        SDL_Rect d = { (lw - s->w) / 2, ty + 3, s->w, s->h };
        SDL_RenderCopy(r, t, nullptr, &d);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

// ===================== 事件/更新/渲染 =====================
void LoginScene::HandleEvent(const SDL_Event& ev0)
{
    SDL_Event e = ev0;   // 拷一份，下面把窗口坐标换算成逻辑坐标
    // 窗口坐标 -> 本页的逻辑坐标（三页设计分辨率不同）
    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN ||
        e.type == SDL_MOUSEBUTTONUP)
    {
        // lua 客户端三页的设计分辨率都是 640x480（background.tcp 640x480、line2 在 y=440）
        int lw = 640;
        int lh = 480;
        float s = 1.0f; int vx = 0, vy = 0;
        LoginView(mRenderer, lw, lh, &s, &vx, &vy);
        if (s > 0.0f)
        {
            int* px = (e.type == SDL_MOUSEMOTION) ? &e.motion.x : &e.button.x;
            int* py = (e.type == SDL_MOUSEMOTION) ? &e.motion.y : &e.button.y;
            int x = *px, y = *py;
            *px = (int)((x - vx) / s);
            *py = (int)((y - vy) / s);
        }
    }

    if (e.type == SDL_KEYDOWN && e.key.repeat == 0 && e.key.keysym.sym == SDLK_ESCAPE)
    {
        if (mPage == PAGE_CREATE) EnterSelectPage();
        else if (mPage == PAGE_SELECT) mPage = PAGE_LOGIN;
        return;
    }

    if (mPage == PAGE_LOGIN)
    {
        for (auto& b : mLoginBtns) b.HandleEvent(e);
    }
    else if (mPage == PAGE_SELECT)
    {
        for (auto& b : mSelectBtns) b.HandleEvent(e);

        // 点名字行切换选中
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            for (int i = 0; i < 6 && i < (int)mRoles.size(); ++i)
            {
                int x = mRoleRowPos[i].first, y = mRoleRowPos[i].second;
                if (e.button.x >= x && e.button.x < x + 135 &&
                    e.button.y >= y && e.button.y < y + 16)
                {
                    if (mSelRole != i) { mSelRole = i; EnterSelectPage(); }
                    break;
                }
            }
        }
    }
    else
    {
        // 头像：照 lua 角色创建.lua 的两个精灵
        //   正常 = photo/facebig/x.tga 显示在 (0,0)
        //   按下 = 同一张图 显示在 (1,1)   → 只有按住时右下移 1px，悬停不动
        // 悬停只记录 hover（lua 没有「经过」精灵，不给视觉反馈）
        if (e.type == SDL_MOUSEMOTION)
        {
            int hoverIdx = 0;
            for (size_t i = 0; i < mAvatars.size(); ++i)
            {
                Avatar& a = mAvatars[i];
                a.hover = (e.motion.x >= a.x && e.motion.x < a.x + a.w &&
                           e.motion.y >= a.y && e.motion.y < a.y + a.h);
                if (a.hover && hoverIdx == 0) hoverIdx = (int)i + 1;
            }
            // 悬停目标变了：先把鼠标停稳，再预载那一对 attack；点击不会等这个延迟。
            if (hoverIdx != mHoverAvatar)
            {
                mHoverAvatar = hoverIdx;
                mHoverDirty = (hoverIdx > 0);
                mHoverDelay = 0.06f;
            }
        }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
        {
            for (auto& a : mAvatars)
            {
                bool hit = (e.button.x >= a.x && e.button.x < a.x + a.w &&
                            e.button.y >= a.y && e.button.y < a.y + a.h);
                a.pressed = hit;
            }
        }
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            for (size_t i = 0; i < mAvatars.size(); ++i)
            {
                Avatar& a = mAvatars[i];
                bool hit = (e.button.x >= a.x && e.button.x < a.x + a.w &&
                            e.button.y >= a.y && e.button.y < a.y + a.h);
                if (hit)
                {
                    if (mSelAvatar != (int)i + 1)
                    {
                        mSelAvatar = (int)i + 1;
                        RefreshPreview();      // 换外形：立即换动画（悬停已预载则直接接管）
                    }
                    PlayAvatarSound((int)i);   // lua：每次左键弹起都「停止上一首 → 播新的」
                }
            }
            for (auto& a : mAvatars) a.pressed = false;   // 弹起后全部复位
        }

        // 名字输入框：和商城/拆分/聊天同一个 TextBox。
        // 点击输入框 → 聚焦并把鼠标事件交给 TextBox 定位光标；点别处 → 失焦（不再常驻吃键）
        if (mBoxName)
        {
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
            {
                SDL_Rect br = mBoxName->GetBounds();
                const bool inBox = (e.button.x >= br.x && e.button.x < br.x + br.w &&
                                    e.button.y >= br.y && e.button.y < br.y + br.h);
                mNameFocus = inBox;
                mBoxName->SetFocused(inBox);
                if (inBox)
                {
                    mBoxName->HandleEvent(e);     // 光标定位（响应缩放后的逻辑坐标）
#if defined(GDXY2_ANDROID)
                    // 每次点输入框都重新唤一次软键盘：用户可能按返回键把键盘收掉了，
                    // 而 SetFocused(true) 在已聚焦时是直接 return 的，不会再去唤起。
                    SDL_StartTextInput();
                    SDL_Rect ir = mBoxName->GetBounds();
                    SDL_SetTextInputRect(&ir);
                    Log("[IME] 点击名字框 -> StartTextInput, shown=%d\n", (int)SDL_IsTextInputShown());
#endif
                    return;
                }
            }
        }
        // 回车 = 创建
        if (e.type == SDL_KEYDOWN && e.key.repeat == 0 &&
            (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER))
        {
            DoCreate();
            return;
        }

        if (mBoxName && mNameFocus) mBoxName->HandleEvent(e);
        for (auto& b : mCreateBtns) b.HandleEvent(e);
    }
}

void LoginScene::Update()
{
    const float dt = 1.0f / 60.0f;
    if (mToastTtl > 0.0f) mToastTtl -= dt;
    NoticeWindow::Get().Update(dt);   // 中央提示（2 秒自动消失）

#if defined(GDXY2_ANDROID)
    // 离开创建页（取消/离开/建号成功）统一收键盘：SetFocused(false) 里会 SDL_StopTextInput
    if (mPage != PAGE_CREATE && mNameFocus)
    {
        mNameFocus = false;
        if (mBoxName) mBoxName->SetFocused(false);
    }
#endif

    if (mPage == PAGE_LOGIN)
    {
        // 启动页 4 个循环动画（lua 更新里同样是 瀑布/溪水/光影/黄光影）
        if (mBgFall)  mBgFall->Update();
        if (mBgWater) mBgWater->Update();
        if (mBgDim)   mBgDim->Update();
        if (mBgLight) mBgLight->Update();
        return;
    }

    if (mPage == PAGE_CREATE)
    {
        if (mBoxName) mBoxName->Update(dt);

        // 鼠标停在某个头像上时，提前把那一对 attack 解码好；点击时直接接管。
        if (mHoverDirty)
        {
            if (mHoverDelay > 0.0f) mHoverDelay -= dt;
            else
            {
                mHoverDirty = false;
                if (mHoverAvatar > 0 && mHoverAvatar != mSelAvatar &&
                    mHoverAvatar <= (int)mAvatars.size())
                {
                    int hL = mAvatars[mHoverAvatar - 1].shape;
                    int hR = (mHoverAvatar > 18) ? hL + 6 : hL + 18;
                    LoadPreview(mHoverL, hL);
                    LoadPreview(mHoverR, hR);
                }
            }
        }

        // 预览动画直接推进；换人已在 RefreshPreview() 里立即完成，不再等去抖。
        if (mPrevL.was) mPrevL.was->Update();
        if (mPrevR.was) mPrevR.was->Update();
    }
}

void LoginScene::Render()
{
    SDL_SetRenderDrawColor(mRenderer, 0, 0, 0, 255);
    SDL_RenderClear(mRenderer);

    int lw = 640;   // lua 启动页素材就是 640x480（background.tcp 640x480、line2 y=440）
    int lh = 480;
    float s = 1.0f; int vx = 0, vy = 0;
    LoginView(mRenderer, lw, lh, &s, &vx, &vy);
    SDL_Rect vp = { vx, vy, (int)(lw * s), (int)(lh * s) };
    SDL_RenderSetViewport(mRenderer, &vp);
    SDL_RenderSetScale(mRenderer, s, s);

    if (mPage == PAGE_LOGIN)
    {
        // lua 游戏开始:显示() 的叠放顺序，一个都不能换
        if (mBgFall)  mBgFall->Render (mRenderer, 342, 203);
        if (mBgFore)  mBgFore->Render (mRenderer, 0, 0);
        if (mBgWater) mBgWater->Render(mRenderer, 426, 401);
        if (mBgDim)   mBgDim->Render  (mRenderer, 362, 183);   // lua: 342+20, 203-20
        if (mBgStick) mBgStick->Render(mRenderer, 51, 215);
        if (mBgLight) mBgLight->Render(mRenderer, 144, 43);
        if (mBgLine1) mBgLine1->Render(mRenderer, 0, 0);
        if (mBgLine2) mBgLine2->Render(mRenderer, 0, 440);
        if (mBgLogo)  mBgLogo->Render (mRenderer, 22, 17);
        if (mBgLogo1) mBgLogo1->Render(mRenderer, 475, 385);
        for (auto& b : mLoginBtns) b.Render();
    }
    else if (mPage == PAGE_SELECT)
    {
        RenderSelect(mRenderer);
    }
    else
    {
        RenderCreate(mRenderer);
    }
    // 顶部常驻提示：只要有一行文案就画，不再要求 locked。
    //   原来绑 mUpdLock 是为了「更新期间禁止进游戏」的场景，但资源增量更新
    //   不该把玩家堵在登录页（网络慢时等于开不了游戏），现在改成：
    //   锁只管「能不能点进入游戏」，文案独立显示进度。
    if (!mUpdText.empty())
    {
        SDL_Color uc = { 255, 210, 90, 255 };
        Text(mRenderer, mUpdText, 320, 10, uc, true, Font(14, true));
    }
    RenderToast(mRenderer, lw, lh);
    NoticeWindow::Get().Render();     // 中央提示弹窗压在最上层（和游戏里同一套画法）

    SDL_RenderSetViewport(mRenderer, nullptr);
    SDL_RenderSetScale(mRenderer, 1.0f, 1.0f);
}

bool LoginScene::IsFinished() const { return mFinished; }
LoginResult LoginScene::GetResult() const { return mResult; }

const char* LoginScene::PageName() const
{
    switch (mPage)
    {
    case PAGE_LOGIN:  return "启动页";
    case PAGE_SELECT: return "角色选择页";
    case PAGE_CREATE: return "角色创建页";
    default:          return "?";
    }
}

std::string LoginScene::DebugState() const
{
    std::string s = std::string("[界面] ") + PageName();
    char buf[128];
    auto dumpBtn = [&](const char* tag, const std::vector<WasButton>& v) {
        for (size_t i = 0; i < v.size(); ++i)
        {
            const SDL_Rect& rc = v[i].GetRect();
            snprintf(buf, sizeof(buf), " %s%zu=(%d,%d %dx%d%s)", tag, i + 1,
                     rc.x, rc.y, rc.w, rc.h, v[i].IsEnabled() ? "" : " 禁用");
            s += buf;
        }
    };
    if (mPage == PAGE_LOGIN)       dumpBtn("按钮", mLoginBtns);
    else if (mPage == PAGE_SELECT)
    {
        dumpBtn("按钮", mSelectBtns);
        snprintf(buf, sizeof(buf), " 选中=%d/%d", mSelRole + 1, (int)mRoles.size());
        s += buf;
    }
    else
    {
        dumpBtn("按钮", mCreateBtns);
        int loaded = 0;
        for (const auto& a : mAvatars) if (a.img) ++loaded;
        snprintf(buf, sizeof(buf), " 头像已载=%d/24 选中外形=%d 名字=\"%s\" 焦点=%d",
                 loaded, mSelAvatar, mBoxName ? mBoxName->GetText().c_str() : "", (int)mNameFocus);
        s += buf;
        snprintf(buf, sizeof(buf), " 预览=%d/%d 帧=%d/%d",
                 mPrevL.shape, mPrevR.shape,
                 mPrevL.was ? mPrevL.was->GetCurrentFrame() : -1,
                 mPrevR.was ? mPrevR.was->GetCurrentFrame() : -1);
        s += buf;
        {
            int pressedIdx = 0;
            for (size_t i = 0; i < mAvatars.size(); ++i)
                if (mAvatars[i].pressed) { pressedIdx = (int)i + 1; break; }
            snprintf(buf, sizeof(buf), " 按下=%d", pressedIdx);   // 0 = 没按住
            s += buf;
            snprintf(buf, sizeof(buf), " 音效=%d/%d", mAvatarSfxIdx, mAvatarSfx.IsLoaded() ? 1 : 0);
            s += buf;
        }
    }
    if (!mToast.empty() && mToastTtl > 0.0f) s += " 提示=\"" + mToast + "\"";
    return s;
}

