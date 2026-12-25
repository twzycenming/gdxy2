#define _USE_MATH_DEFINES
// 地图工具实现：由 main.cpp 原样搬出（B1 拆分）
// 红线：函数体、判空顺序、日志文本、回退顺序全部与搬出前一致，仅去掉了 static 链接属性。

#include "core/MapUtil.hpp"

#include <stdio.h>
#include <cmath>
#include <windows.h>

#include "utils.hpp"     // Log / ResDataPathGbk

// 地图文件是否存在（只看文件系统，不解析内容）
bool MapFileExists(const char* mapFile)
{
    if (!mapFile) return false;
    DWORD attr = GetFileAttributesA(mapFile);
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

// 地图文件按 lua 的地图编号取：
//   照 lua-Client\资源\旧资源\资源.lua:206-213 的查找顺序 ——
//   先 newscene\<id>.map（新版地图），再 scene\<id>.map（老版地图）。
// 找不到就返回空串（!= "没这张图"），调用方自己决定回退到哪张图。
// 早期 assets\ 里那几张自制副本不再参与：它们不是 lua 原版，块数据残缺会画成黑屏。
std::string MapPathById(int id)
{
    char rel[64];
    snprintf(rel, sizeof(rel), "newscene\\%d.map", id);
    std::string p = ResDataPathGbk(rel);
    if (MapFileExists(p.c_str())) return p;
    snprintf(rel, sizeof(rel), "scene\\%d.map", id);
    p = ResDataPathGbk(rel);
    if (MapFileExists(p.c_str())) return p;

    // lua 资源:getmap 口径（资源/资源.lua:196-208）：
    //   5 位图号（重复地图，如 11074 服装店）和 6 位长号（101349 灵兽村）
    //   在客户端场景文件里都按 id % 10000 的 4 位短号存放（11074→1074、101349→1349）。
    //   直接按原号找不到时才回退，避免误伤确实存在同名文件的图。
    if (id > 10000)
    {
        const int shortId = id % 10000;
        if (id > 100000)
        {
            snprintf(rel, sizeof(rel), "newscene\\%d.map", shortId);
            p = ResDataPathGbk(rel);
            if (MapFileExists(p.c_str())) return p;
        }
        snprintf(rel, sizeof(rel), "scene\\%d.map", shortId);
        p = ResDataPathGbk(rel);
        if (MapFileExists(p.c_str())) return p;
    }
    return std::string();
}

// 逻辑地图号（跳转表/地图名/NPC/音乐使用的编号）与场景文件短号分离：
//   - 5 位重复地图（11013/11015/11022/11043/11074…）保留完整号，用来区分
//     与 4 位原图共用同一张 .map 的不同室内场景；
//   - 6 位 10xxxx 是 lua 长号，本工程沿用既有约定折成后 4 位（101300→1300）。
int NormalizeLogicMapId(int id)
{
    if (id >= 100000 && id < 110000) return id - 100000;
    return id;
}

// 从地图文件路径里取图号（...\scene\1208.map -> 1208），
// 用来按 lua 的 mid 建该图的 NPC 列表。
int MapIdFromPath(const std::string& p)
{
    size_t s = p.find_last_of("\\/");
    std::string f = (s == std::string::npos) ? p : p.substr(s + 1);
    int id = 0;
    for (size_t i = 0; i < f.size(); ++i) {
        char c = f[i];
        if (c >= '0' && c <= '9') id = id * 10 + (c - '0');
        else break;
    }
    return id;
}

// 地图热切换逻辑，保证原子性和内存安全
bool SwitchMap(SDL_Renderer* renderer, const char* mapFile,
               std::unique_ptr<GDMap>& map, int& viewX, int& viewY)
{
    if (!MapFileExists(mapFile)) {
        // 缺 .map 资源的地图（万寿山/孔庙等只有 .cell）静默不跳转，不打印报错
        return false;
    }
    std::unique_ptr<GDMap> next = std::make_unique<GDMap>();
    next->init(mapFile, renderer);
    if (next->blockNum <= 0 || next->width <= 0 || next->height <= 0) {
        return false;       // 加载异常同样静默失败，绝不崩
    }
    map = std::move(next);
    viewX = 0; viewY = 0;
    return true;
}

int GetDirection(float dx, float dy, int numDirs)
{
    if (dx == 0.0f && dy == 0.0f) return 4;
    float angle = atan2f(dy, dx) * 180.0f / (float)M_PI;
    if (angle < 0.0f) angle += 360.0f;
    if (numDirs == 4) {
        int sector = (int)((angle + 45.0f) / 90.0f) % 4;
        static const int dirMap4[4] = {4, 1, 2, 3};
        return dirMap4[sector];
    } else {
        int sector = (int)((angle + 22.5f) / 45.0f) % 8;
        static const int dirMap8[8] = {7, 0, 4, 1, 5, 2, 6, 3};
        return dirMap8[sector];
    }
}

SDL_Point LerpPoint(const SDL_Point& a, const SDL_Point& b, float t)
{
    return { (int)std::lround(a.x + (b.x - a.x) * t),
             (int)std::lround(a.y + (b.y - a.y) * t) };
}

SDL_Texture* CreateMapSnapshot(SDL_Renderer* renderer, int w, int h,
                               std::function<void()> renderFunc)
{
    // 过场特效用：把"切图前的画面"烤进一张离屏纹理。
    //   安卓/iOS 都是在固定画布（canvas）里画，调用时渲染目标 = 画布纹理，
    //   所以下面必须"存旧目标 → 切到快照 → 画 → 还回去"，漏一步整帧就画到后缓冲上。
    //   格式跟固定画布对齐用 ARGB8888（FixedCanvas 用的就是它，真机上确认能当渲染目标）。
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_TARGET, w, h);
    if (!tex)
    {
        // 打出来：真机上如果这张离屏纹理建不出来，过场就会"完全没效果"（静默失败）
        fprintf(stderr, "[SNAP] 建 %dx%d 离屏纹理失败：%s\n", w, h, SDL_GetError());
        Log("[SNAP] 建 %dx%d 离屏纹理失败：%s\n", w, h, SDL_GetError());
        return nullptr;
    }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    // 记住调用前的渲染目标（安卓固定画布模式下它不是 nullptr），画完要还回去，
    // 否则这一帧剩下的内容会画到后缓冲上，绕开 800x600 画布。
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    if (SDL_SetRenderTarget(renderer, tex) != 0 || SDL_GetRenderTarget(renderer) != tex)
    {
        // 切不到离屏纹理：这一刀画到画布上会把当前画面弄脏，所以直接放弃本帧快照
        Log("[SNAP] 设离屏渲染目标失败（不做过场）：%s\n", SDL_GetError());
        SDL_SetRenderTarget(renderer, prevTarget);
        SDL_DestroyTexture(tex);
        return nullptr;
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    renderFunc();

    //------------------------------------------------------------------
    // 把快照的 alpha 补成 255（只补 alpha，不动 RGB）。
    //   地图块是 RGB24 纹理，真机 GLES2 采样出来的 alpha 是 0，画进 RGBA 目标后
    //   地图块那块 alpha 全是 0；快照再按 BLEND 画到画布上 → 地图块整片透明，
    //   只剩 NPC 精灵 —— 真机现象就是"过场里只有 NPC 在动，没有地图块"。
    //   做法：ADD 混合下填一层 (0,0,0,255)：RGB 加 0 不变，alpha 加 255 直接顶满。
    //   （PC 的 DX/GL 后端 RGB24 的 alpha 本来就是 255，这一步在那边是空转。）
    //------------------------------------------------------------------
    {
        SDL_BlendMode oldBlend = SDL_BLENDMODE_NONE;
        SDL_GetRenderDrawBlendMode(renderer, &oldBlend);
        Uint8 or_ = 0, og = 0, ob = 0, oa = 0;
        SDL_GetRenderDrawColor(renderer, &or_, &og, &ob, &oa);

        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        const SDL_Rect full = { 0, 0, w, h };
        SDL_RenderFillRect(renderer, &full);

        SDL_SetRenderDrawBlendMode(renderer, oldBlend);
        SDL_SetRenderDrawColor(renderer, or_, og, ob, oa);
    }

    // 自检：确认快照里真的有内容（全黑就是"切图前画面没画进去"，过场会变成黑屏而不是特效）
    if (getenv("GDXY2_SNAPCHECK2"))
    {
        Uint32 px = 0;
        const SDL_Rect one = { w / 2, h / 2, 1, 1 };
        if (SDL_RenderReadPixels(renderer, &one, SDL_PIXELFORMAT_ARGB8888, &px, 4) == 0)
            Log("[SNAP] 快照 %dx%d 中心 ARGB=%08X\n", w, h, (unsigned)px);
    }
    SDL_SetRenderTarget(renderer, prevTarget);
    return tex;
}
