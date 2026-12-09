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

    // lua 服务端的大地图编号（101349/101529…）在客户端场景文件里按后 4 位存放
    //   （101349→1349、101529→1529）；直接按原号找不到时才回退，避免误伤 11015 这类真号
    if (id >= 100000)
    {
        const int shortId = id % 10000;
        snprintf(rel, sizeof(rel), "newscene\\%d.map", shortId);
        p = ResDataPathGbk(rel);
        if (MapFileExists(p.c_str())) return p;
        snprintf(rel, sizeof(rel), "scene\\%d.map", shortId);
        p = ResDataPathGbk(rel);
        if (MapFileExists(p.c_str())) return p;
    }
    return std::string();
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
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                         SDL_TEXTUREACCESS_TARGET, w, h);
    if (!tex)
        return nullptr;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    // 记住调用前的渲染目标（安卓固定画布模式下它不是 nullptr），画完要还回去，
    // 否则这一帧剩下的内容会画到后缓冲上，绕开 800x600 画布。
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, tex);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    renderFunc();
    SDL_SetRenderTarget(renderer, prevTarget);
    return tex;
}
