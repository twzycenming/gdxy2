#include "gdmap.hpp"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include "stb_image.h"      // 新版地图块图是 PNG，stb_image 的实现体在 main.cpp（STB_IMAGE_IMPLEMENTATION）

#if defined(GDXY2_ANDROID) || defined(GDXY2_IOS) || !defined(_WIN32)
#include <sys/types.h>

#define _fseeki64(stream, offset, origin) \
    fseeko((stream), (off_t)(offset), (origin))

#define _ftelli64(stream) \
    ftello((stream))
#endif

uint32_t GDMap::readU32(FILE* file)
{
    uint8_t b[4] = {0,0,0,0};
    fread(b, 1, 4, file);
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
           ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

std::vector<uint8_t> GDMap::readBytes(FILE* file, uint32_t offset, uint32_t size)
{
    if (!file) return {};            // 空句柄直接返回，别把 NULL 塞给 _fseeki64
    std::vector<uint8_t> buf(size);
    if (_fseeki64(file, offset, SEEK_SET) != 0) return {};
    if (fread(buf.data(), 1, size, file) != size) return {};
    return buf;
}

void GDMap::init(const std::string& mapPath, SDL_Renderer* ren)
{
    renderer = ren;
    path = mapPath;
    oldMaskSeen.clear();

    FILE* file = fopen(mapPath.c_str(), "rb");
    if (!file) return;

    char flagBuf[5] = {0};
    fread(flagBuf, 1, 4, file);
    flag = flagBuf;

    width  = (int32_t)readU32(file);
    height = (int32_t)readU32(file);
    rowNum   = (int32_t)ceil(height / (double)BLOCK_HEIGHT);
    colNum   = (int32_t)ceil(width  / (double)BLOCK_WIDTH);
    blockNum = rowNum * colNum;

    cellRowNum = height / 20;
    if (cellRowNum % 12 != 0) cellRowNum += 12 - cellRowNum % 12;
    cellColNum = width / 20;
    if (cellColNum % 16 != 0) cellColNum += 16 - cellColNum % 16;

    blockOffset.resize(blockNum);
    blocks.resize(blockNum);
    for (int i = 0; i < blockNum; i++)
        blockOffset[i] = readU32(file);
    readU32(file);

    if (flag == "0.1M") {
        uint32_t maskNum = readU32(file);
        std::vector<uint32_t> maskOffset(maskNum);
        for (uint32_t i = 0; i < maskNum; i++)
            maskOffset[i] = readU32(file);

        masks.resize(maskNum);
        for (uint32_t i = 0; i < maskNum; i++) {
            uint32_t offset = maskOffset[i];
            _fseeki64(file, offset, SEEK_SET);
            MaskInfo& m = masks[i];
            m.id = (int32_t)i;
            m.offset = offset + 20;
            m.x      = (int32_t)readU32(file);
            m.y      = (int32_t)readU32(file);
            m.width  = readU32(file);
            m.height = readU32(file);
            m.size   = readU32(file);

            int maskRowStart = std::max(m.y / BLOCK_HEIGHT, 0);
            int maskRowEnd   = std::min((m.y + (int)m.height) / BLOCK_HEIGHT, rowNum - 1);
            int maskColStart = std::max(m.x / BLOCK_WIDTH, 0);
            int maskColEnd   = std::min((m.x + (int)m.width) / BLOCK_WIDTH, colNum - 1);
            for (int x = maskRowStart; x <= maskRowEnd; x++)
                for (int y = maskColStart; y <= maskColEnd; y++) {
                    int index = x * colNum + y;
                    if (index >= 0 && index < blockNum)
                        blocks[index].ownMasks.push_back((int)i);
                }
        }
    }
    else if (flag == "XPAM") {
        char flag2[5] = {0};
        fread(flag2, 1, 4, file);
        uint32_t size = readU32(file);
        if (strcmp(flag2, "HGPJ") == 0) {
            jpegHead.resize(size);
            fread(jpegHead.data(), 1, size, file);
        }
    }

    travel(file);
    fclose(file);
}

void GDMap::travel(FILE* file)
{
    // 取文件总长，作为最后一个块的边界
    _fseeki64(file, 0, SEEK_END);
    long long fileSize = _ftelli64(file);

    for (int i = 0; i < blockNum; i++) {
        uint32_t blockEnd = (i + 1 < blockNum) ? blockOffset[i + 1] : (uint32_t)fileSize;
        uint32_t offset = blockOffset[i];
        if (offset + 4 > blockEnd) continue;
        _fseeki64(file, offset, SEEK_SET);
        uint32_t eatNum = readU32(file);
        offset += 4;
        if (flag == "0.1M") {
            offset += eatNum * 4;
        }

        // 从块头一直扫到块尾，不认识的 tag 按 size 跳过，而不是直接结束。
        // XPAM 旧格式的块顺序是 GEPJ -> [KSAM] -> KOLB -> LLEC -> GIRB，
        // 原来遇到 KOLB（BLOCK 的反转名）就 break，导致后面的 LLEC 被整段漏读，1003.map 因此没有任何障碍格。
        while (offset + 8 <= blockEnd) {
            _fseeki64(file, offset, SEEK_SET);
            char tag[5] = {0};
            if (fread(tag, 1, 4, file) != 4) break;
            uint32_t size = readU32(file);
            std::string t(tag);

            // tag 必须是 4 个字母/数字，否则说明已走到块尾的填充字节
            // 例外：新版地图的块图 tag 是 "GNP\0"（第 4 字节是 0，std::string 到这里只剩 3 个字符）
            bool pngTag = (strncmp(tag, "GNP", 3) == 0);
            bool tagOk = (t.size() == 4) || pngTag;
            for (size_t k = 0; tagOk && k < t.size(); k++) {
                char c = t[k];
                if (pngTag && k == 3) continue;
                if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
                    tagOk = false;
            }
            if (!tagOk || size > (uint32_t)(blockEnd - offset - 8)) break;

            if (t == "GEPJ" || t == "2GPJ") {
                blocks[i].jpegOffset = offset + 8;
                blocks[i].jpegSize = size;
                blocks[i].hasJpeg = true;
            }
            else if (pngTag) {
                // 新版地图（如 1001 长安、1236 洛阳）：块图是 PNG，不是 JPEG
                blocks[i].jpegOffset = offset + 8;
                blocks[i].jpegSize = size;
                blocks[i].hasJpeg = true;
                blocks[i].isPng = true;
            }
            else if (t == "KSAM" || t == "2SAM") {
                readOldMask(file, offset + 8, i, size);
            }
            else if (t == "LLEC") {
                readCell(file, offset + 8, i, size);
            }
            // 其余 tag（GIRB / BLOK / KOLB / 2SAM 等）只占位，不解析
            offset += 8 + size;
        }
    }
}

void GDMap::readOldMask(FILE* file, uint32_t offset, int blockIndex, uint32_t size)
{
    _fseeki64(file, offset, SEEK_SET);
    MaskInfo m;
    m.id = 0;
    m.offset = offset + 16;

    int row = blockIndex / colNum;
    int col = blockIndex % colNum;

    m.x = (int32_t)readU32(file);
    m.x = col * 320 + m.x;
    m.y = (int32_t)readU32(file);
    m.y = row * 240 + m.y;
    m.width  = readU32(file);
    m.height = readU32(file);
    m.size = size - 16;
    // 去重：按「本张地图」去重。原来这里是函数内 static，生命周期等同进程，
    // 换图后仍保留上一张图的坐标：再回到同一张老图时所有 key 都命中旧表 →
    // 一个遮罩都不 push，masks 为空 → 整张图没有遮罩；进另一张老图时新 id 又从
    // 旧表大小开始编号，超过 masks.size() → getMask 越界返回空。改为 GDMap 成员，
    // key 也用完整的 64 位 x/y，避免 x*1000+y 在大地图上撞车。
    int64_t key = ((int64_t)(uint32_t)m.x << 32) | (uint32_t)m.y;
    auto it = oldMaskSeen.find(key);
    if (it == oldMaskSeen.end()) {
        int id = (int)masks.size();
        oldMaskSeen[key] = id;
        m.id = id;
        masks.push_back(m);
        blocks[blockIndex].ownMasks.push_back(id);
    }
    else {
        blocks[blockIndex].ownMasks.push_back(it->second);
    }
}

void GDMap::readCell(FILE* file, uint32_t offset, int blockIndex, uint32_t size)
{
    int row = blockIndex / colNum;
    int col = blockIndex % colNum;
    std::vector<uint8_t> cell = readBytes(file, offset, size);

    BlockInfo& blk = blocks[blockIndex];
    memset(blk.cells, 0, sizeof(blk.cells));
    int i = 0, j = 0;
    // 一块固定 12 行 x 16 列 = 192 字节；只取前 192 字节，防止 size 异常时越界写 blk.cells
    for (size_t n = 0; n < cell.size() && i < 12; n++) {
        uint8_t c = cell[n];
        int ii = row * 12 + i;
        int jj = col * 16 + j;
        int id = ii * 1000 + jj;
        blk.cells[i * 16 + j] = c;
        if (c != 0)
            astarPoints.insert(id);
        j++;
        if (j >= 16) { j = 0; i++; }
    }
    blk.hasCells = true;
}


void GDMap::AddPoint(int id)
{
    dynamicRemoved.erase(id);
    astarPoints.insert(id);
}

void GDMap::RemovePoint(int id)
{
    // ?????????????????
    if (astarPoints.count(id))
        dynamicRemoved.insert(id);
    astarPoints.erase(id);
}

void GDMap::SetPointEnabled(int id, bool walkable)
{
    // astarPoints 里存的是「障碍/不可走」的格（对齐 .map 的 CELL：0 可走、非 0 障碍），
    // 所以「设为可走」是从障碍集里移除，「设为不可走」是加进去 —— 原实现反了
    if (walkable) RemovePoint(id);
    else          AddPoint(id);
}

bool GDMap::astar_has_point(int id) const
{
    return astarPoints.count(id) > 0;
}

bool GDMap::astar_is_point_disabled(int id) const
{
    return astarPoints.count(id) == 0;
}

// 遮罩 x/y 是世界像素（顶部原点，block 行列也是从顶部算），所以格(gx,gy)的中心像素
// 落在某个遮罩矩形里 → 这一格在画面上是被树/石头/房子盖住的
bool GDMap::IsCellObscured(int gx, int gy) const
{
    const int px = gx * 20 + 10;
    const int py = gy * 20 + 10;
    for (const MaskInfo& m : masks)
    {
        if (px >= m.x && px < m.x + (int)m.width &&
            py >= m.y && py < m.y + (int)m.height)
            return true;
    }
    return false;
}

SDL_Texture* GDMap::getMap(int i)
{
    if (i < 0 || i >= (int)blockOffset.size()) return nullptr;
    auto it = mapCache.find(i);
    if (it != mapCache.end()) return it->second;

    // 如果这一块已被前一帧预热过，直接接管，不再重复解码。
    for (auto pit = prefetchQueue.begin(); pit != prefetchQueue.end(); ++pit) {
        if (pit->index == i && pit->tex) {
            SDL_Texture* tex = pit->tex;
            mapCache[i] = tex;
            prefetchQueue.erase(pit);
            return tex;
        }
    }

    SDL_Texture* tex = LoadMapTexture(i);
    if (tex) mapCache[i] = tex;
    return tex;
}

SDL_Texture* GDMap::LoadMapTexture(int i)
{
    const BlockInfo& blk = blocks[i];
    if (!blk.hasJpeg) return nullptr;

    // ---- 新版地图：块图是 PNG（tag "GNP\0"，数据头 89 50 4E 47）----
    if (blk.isPng) {
        FILE* file = fopen(path.c_str(), "rb");
        if (!file) return nullptr;
        std::vector<uint8_t> data = readBytes(file, blk.jpegOffset, blk.jpegSize);
        fclose(file);
        if (data.empty()) return nullptr;
        int w = 0, h = 0, ch = 0;
        // 块图固定 320×240，但按实际尺寸建纹理更稳；统一转成 RGB24
        unsigned char* px = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &ch, 3);
        if (!px || w <= 0 || h <= 0) {
            if (px) stbi_image_free(px);
            return nullptr;
        }
        SDL_Texture* tex = SDL_CreateTexture(renderer,
            SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, w, h);
        SDL_UpdateTexture(tex, nullptr, px, w * 3);
        stbi_image_free(px);
        return tex;
    }

    std::vector<uint8_t> jpeg;
    {
        FILE* file = fopen(path.c_str(), "rb");
        if (!file) return nullptr;
        jpeg = readBytes(file, blk.jpegOffset, blk.jpegSize);
        fclose(file);
    }
    if (jpeg.empty()) return nullptr;
    std::vector<uint8_t> pba;
    if (flag == "XPAM") {
        std::vector<uint8_t> temp(jpegHead);
        jpeg.push_back(0xFF);
        jpeg.push_back(0xD9);
        temp.insert(temp.end(), jpeg.begin(), jpeg.end());
        pba = gdxy2.read_mapx(temp, true);
    }
    else {
        std::vector<uint8_t> repaired = gdxy2.repair_jpeg(jpeg);
        pba = gdxy2.read_mapx(repaired, false);
    }
    if (pba.empty()) return nullptr;

    SDL_Texture* tex = SDL_CreateTexture(renderer,
        SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, 320, 240);
    SDL_UpdateTexture(tex, nullptr, pba.data(), 320 * 3);
    return tex;
}

SDL_Texture* GDMap::getMask(int i)
{
    if (i < 0 || i >= (int)masks.size()) return nullptr;

    auto it = maskCache.find(i);
    if (it != maskCache.end()) return it->second;

    const MaskInfo& m = masks[i];
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return nullptr;
    std::vector<uint8_t> maskBuffer = readBytes(file, m.offset, m.size);
    fclose(file);

    std::vector<uint8_t> pba = gdxy2.read_mask(maskBuffer, m.width, m.height);
    if (pba.empty()) return nullptr;

    //------------------------------------------------------------------
    // 遮罩不是黑剪影：
    //   lua 的 地图/遮罩.lua:显示 是把遮罩精灵原样画在角色之后，那个精灵是
    //   「遮罩矩形覆盖到的地图像素」按 mask 的 alpha 位抠出来的前景块
    //   （所以石头/栏杆能严丝合缝盖住角色下半身，而不是黑一块白一块）。
    //   这里按同样的做法合成：RGB 取地图块像素，A 取 mask 位图。
    //------------------------------------------------------------------
    const int w = (int)m.width, h = (int)m.height;
    std::vector<uint8_t> rgba((size_t)w * h * 4, 0);
    int coveredPx = 0, markerPx = 0;
    for (int py = 0; py < h; ++py)
    {
        const int gy = m.y + py;
        if (gy < 0 || gy >= height) continue;
        for (int px = 0; px < w; ++px)
        {
            const int gx = m.x + px;
            if (gx < 0 || gx >= width) continue;
            const uint8_t a = pba[((size_t)py * w + px) * 4 + 3];
            if (!a) continue;

            const BlockRgb* br = GetBlockRgb((gy / BLOCK_HEIGHT) * colNum + (gx / BLOCK_WIDTH));
            if (!br || br->px.empty()) continue;
            const int lx = gx % BLOCK_WIDTH;
            const int ly = gy % BLOCK_HEIGHT;
            if (lx < 0 || ly < 0 || lx >= br->w || ly >= br->h) continue;

            const uint8_t* s = &br->px[((size_t)ly * br->w + lx) * 3];
            uint8_t* d = &rgba[((size_t)py * w + px) * 4];
            d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = a;
            if (a >= 250) ++coveredPx; else ++markerPx;
        }
    }
    if (getenv("GDXY2_MASKDEBUG"))
        fprintf(stderr, "[MASKART] id=%d rect=(%d,%d %ux%u) covered=%d marker=%d\n",
                i, m.x, m.y, m.width, m.height, coveredPx, markerPx);

    SDL_Texture* tex = SDL_CreateTexture(renderer,
        SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING,
        w, h);
    SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    maskCache[i] = tex;
    return tex;
}

int GDMap::GetMaskSortYWorld(int i, int worldX)
{
    if (i < 0 || i >= (int)masks.size()) return 0;
    MaskInfo& m = masks[i];

    if (!m.sortReady)
    {
        m.sortReady = true;

        // 对齐 lua 地图/遮罩.lua:取排序点(sf, x)：从遮罩顶部往下找第一个 alpha==1 的像素行，
        //   那行 +1 就是该列的排序线；整列没有 → 退回遮罩底边（sf.h）。
        //   pos 表按 10 像素一列，最后不足 10 的补一列（w-1）。
        m.sortYs.assign(1, m.y + (int)m.height);   // pos[0]，lua 里只做兜底

        std::vector<uint8_t> alphaRgba;
        {
            FILE* file = fopen(path.c_str(), "rb");
            if (file)
            {
                std::vector<uint8_t> maskBuffer = readBytes(file, m.offset, m.size);
                fclose(file);
                if (!maskBuffer.empty())
                    alphaRgba = gdxy2.read_mask(maskBuffer, m.width, m.height);
            }
        }
        if (!alphaRgba.empty())
        {
            auto colY = [&](int x) -> int32_t {
                if (x < 0 || x >= (int)m.width) return m.y + (int)m.height;
                for (int y = 0; y < (int)m.height; ++y)
                    if (alphaRgba[((size_t)y * m.width + x) * 4 + 3] == 1)
                        return m.y + y + 1;
                return m.y + (int)m.height;
            };
            for (int x = 0; x < (int)m.width; x += 10) m.sortYs.push_back(colY(x));
            if ((int)m.width % 10 != 0) m.sortYs.push_back(colY((int)m.width - 1));
        }
        else
        {
            m.sortYs.push_back(m.y + (int)m.height);
        }
    }

    if (m.sortYs.empty()) return m.y + (int)m.height;
    // lua: x = ceil((p.x - self.x)/10)，<=0 取 1，超界取 #pos
    int idx = (int)std::ceil((double)(worldX - m.x) / 10.0);
    if (idx <= 0) idx = 1;
    if (idx >= (int)m.sortYs.size()) idx = (int)m.sortYs.size() - 1;
    return m.sortYs[idx];
}

const GDMap::BlockRgb* GDMap::GetBlockRgb(int index)
{
    auto it = blockRgbCache.find(index);
    if (it != blockRgbCache.end()) return &it->second;

    BlockRgb br;
    if (!DecodeBlockRgb(index, br)) return nullptr;

    // 只留最近 16 块，遮罩合成够用，又不至于把整张图都驻留
    if (blockRgbCache.size() >= 16)
    {
        int victim = blockRgbOrder.empty() ? blockRgbCache.begin()->first : blockRgbOrder.front();
        if (!blockRgbOrder.empty()) blockRgbOrder.erase(blockRgbOrder.begin());
        blockRgbCache.erase(victim);
    }
    auto res = blockRgbCache.emplace(index, std::move(br));
    blockRgbOrder.push_back(index);
    return &res.first->second;
}

bool GDMap::DecodeBlockRgb(int index, BlockRgb& out)
{
    if (index < 0 || index >= (int)blocks.size()) return false;
    const BlockInfo& blk = blocks[index];
    if (!blk.hasJpeg) return false;

    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return false;
    std::vector<uint8_t> data = readBytes(file, blk.jpegOffset, blk.jpegSize);
    fclose(file);
    if (data.empty()) return false;

    if (blk.isPng)
    {
        int w = 0, h = 0, ch = 0;
        unsigned char* px = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &ch, 3);
        if (!px || w <= 0 || h <= 0) { if (px) stbi_image_free(px); return false; }
        out.w = w; out.h = h;
        out.px.assign(px, px + (size_t)w * h * 3);
        stbi_image_free(px);
        return true;
    }

    std::vector<uint8_t> jpeg = data;
    std::vector<uint8_t> rgba;
    if (flag == "XPAM")
    {
        std::vector<uint8_t> temp(jpegHead);
        jpeg.push_back(0xFF);
        jpeg.push_back(0xD9);
        temp.insert(temp.end(), jpeg.begin(), jpeg.end());
        rgba = gdxy2.read_mapx(temp, true);
    }
    else
    {
        std::vector<uint8_t> repaired = gdxy2.repair_jpeg(jpeg);
        rgba = gdxy2.read_mapx(repaired, false);
    }
    if (rgba.size() < (size_t)BLOCK_WIDTH * BLOCK_HEIGHT * 3) return false;
    out.w = BLOCK_WIDTH; out.h = BLOCK_HEIGHT;
    out.px.assign(rgba.begin(), rgba.begin() + (size_t)BLOCK_WIDTH * BLOCK_HEIGHT * 3);
    return true;
}

SDL_Texture* GDMap::GetBlock(int row, int col)
{
    return getMap(row * colNum + col);
}

void GDMap::Preload(int centerRow, int centerCol)
{
    for (int r = centerRow - 1; r <= centerRow + 1; r++)
        for (int c = centerCol - 1; c <= centerCol + 1; c++) {
            if (r < 0 || c < 0 || r >= rowNum || c >= colNum) continue;
            getMap(r * colNum + c);
        }
}

void GDMap::Cleanup(int centerRow, int centerCol)
{
    for (auto it = mapCache.begin(); it != mapCache.end(); ) {
        int row = it->first / colNum;
        int col = it->first % colNum;
        if (abs(row - centerRow) > 3 || abs(col - centerCol) > 3) {
            SDL_DestroyTexture(it->second);
            it = mapCache.erase(it);
        } else ++it;
    }
    for (auto it = maskCache.begin(); it != maskCache.end(); ) {
        const MaskInfo& m = masks[it->first];
        int row = (m.y + (int)m.height / 2) / BLOCK_HEIGHT;
        int col = (m.x + (int)m.width  / 2) / BLOCK_WIDTH;
        if (abs(row - centerRow) > 3 || abs(col - centerCol) > 3) {
            SDL_DestroyTexture(it->second);
            it = maskCache.erase(it);
        } else ++it;
    }
}

void GDMap::CleanupView(int viewX, int viewY, int winW, int winH, int margin)
{
    // 与 main.cpp 的绘制循环使用同一个可视矩形（含 GT 缩放边距）。
    int col0 = std::max(0, (viewX - margin) / BLOCK_WIDTH);
    int col1 = std::min(colNum - 1, (viewX + winW - 1 + margin) / BLOCK_WIDTH);
    int row0 = std::max(0, (viewY - margin) / BLOCK_HEIGHT);
    int row1 = std::min(rowNum - 1, (viewY + winH - 1 + margin) / BLOCK_HEIGHT);
    int left   = viewX - margin;
    int top    = viewY - margin;
    int right  = viewX + winW + margin;
    int bottom = viewY + winH + margin;

    for (auto it = mapCache.begin(); it != mapCache.end(); ) {
        int row = it->first / colNum;
        int col = it->first % colNum;
        if (row < row0 || row > row1 || col < col0 || col > col1) {
            SDL_DestroyTexture(it->second);
            it = mapCache.erase(it);
        } else ++it;
    }

    for (auto it = maskCache.begin(); it != maskCache.end(); ) {
        const MaskInfo& m = masks[it->first];
        // 只要遮罩矩形和视口矩形相交就保留；完全在视口外立即释放。
        bool intersects = !(m.x + (int)m.width  < left ||
                            m.x > right ||
                            m.y + (int)m.height < top  ||
                            m.y > bottom);
        if (!intersects) {
            SDL_DestroyTexture(it->second);
            it = maskCache.erase(it);
        } else ++it;
    }
}

void GDMap::EnsureVisible(int viewX, int viewY, int winW, int winH, int margin)
{
    // 窗口被突然放大时，新的可见区域可能在缓存里完全没有纹理。
    // 这里只在 resize 事件里同步补齐一次，下一帧就不会先画黑块。
    if (colNum <= 0 || rowNum <= 0) return;
    CleanupView(viewX, viewY, winW, winH, margin);

    int col0 = std::max(0, (viewX - margin) / BLOCK_WIDTH);
    int col1 = std::min(colNum - 1, (viewX + winW - 1 + margin) / BLOCK_WIDTH);
    int row0 = std::max(0, (viewY - margin) / BLOCK_HEIGHT);
    int row1 = std::min(rowNum - 1, (viewY + winH - 1 + margin) / BLOCK_HEIGHT);
    for (int row = row0; row <= row1; ++row) {
        for (int col = col0; col <= col1; ++col) {
            int idx = row * colNum + col;
            if (!mapCache.count(idx)) getMap(idx);
        }
    }

    for (int i = 0; i < (int)masks.size(); ++i) {
        const MaskInfo& m = masks[i];
        if (m.x + (int)m.width < viewX - margin || m.x > viewX + winW + margin) continue;
        if (m.y + (int)m.height < viewY - margin || m.y > viewY + winH + margin) continue;
        if (!maskCache.count(i)) getMask(i);
    }
}

void GDMap::PrefetchStep(int viewX, int viewY, int winW, int winH, int margin)
{
    int col0 = std::max(0, (viewX - margin) / BLOCK_WIDTH);
    int col1 = std::min(colNum - 1, (viewX + winW - 1 + margin) / BLOCK_WIDTH);
    int row0 = std::max(0, (viewY - margin) / BLOCK_HEIGHT);
    int row1 = std::min(rowNum - 1, (viewY + winH - 1 + margin) / BLOCK_HEIGHT);
    int centerRow = std::max(0, std::min(rowNum - 1, (viewY + winH / 2) / BLOCK_HEIGHT));
    int centerCol = std::max(0, std::min(colNum - 1, (viewX + winW / 2) / BLOCK_WIDTH));

    if (lastPrefetchViewX < 0 || lastPrefetchViewY < 0) {
        lastPrefetchViewX = viewX;
        lastPrefetchViewY = viewY;
        return;
    }
    int dx = viewX - lastPrefetchViewX;
    int dy = viewY - lastPrefetchViewY;
    lastPrefetchViewX = viewX;
    lastPrefetchViewY = viewY;

    std::vector<int> targets;
    auto addTarget = [&](int row, int col) {
        if (row < 0 || col < 0 || row >= rowNum || col >= colNum) return;
        int idx = row * colNum + col;
        if (std::find(targets.begin(), targets.end(), idx) == targets.end())
            targets.push_back(idx);
    };

    // 水平移动：下一列可见块，按当前视口的行范围一次排入队列。
    if (dx > 1 || dx < -1) {
        int col = (dx > 0) ? col1 + 1 : col0 - 1;
        for (int row = row0; row <= row1; ++row) addTarget(row, col);
    }
    // 垂直移动：下一行可见块。
    if (dy > 1 || dy < -1) {
        int row = (dy > 0) ? row1 + 1 : row0 - 1;
        for (int col = col0; col <= col1; ++col) addTarget(row, col);
    }
    // 斜向跑动时把对角那一块也带上。
    if ((dx > 1 || dx < -1) && (dy > 1 || dy < -1)) {
        int col = (dx > 0) ? col1 + 1 : col0 - 1;
        int row = (dy > 0) ? row1 + 1 : row0 - 1;
        addTarget(row, col);
    }

    // 离视口中心近的块优先；队列最多 6 块（约 1.4MB）。
    std::sort(targets.begin(), targets.end(), [&](int a, int b) {
        int ar = a / colNum, ac = a % colNum;
        int br = b / colNum, bc = b % colNum;
        return std::abs(ar - centerRow) + std::abs(ac - centerCol) <
               std::abs(br - centerRow) + std::abs(bc - centerCol);
    });
    // 停止移动、转向或目标变了：丢弃旧队列里不再需要的预热块。
    for (auto it = prefetchQueue.begin(); it != prefetchQueue.end(); ) {
        if (std::find(targets.begin(), targets.end(), it->index) == targets.end()) {
            if (it->tex) SDL_DestroyTexture(it->tex);
            it = prefetchQueue.erase(it);
        } else ++it;
    }
    if (targets.empty() || (int)prefetchQueue.size() >= 6) return;

    // 每帧只解码一块，并且跳过已经进缓存/已在队列的块。
    for (int idx : targets) {
        if (mapCache.count(idx)) continue;
        bool queued = false;
        for (const auto& e : prefetchQueue) if (e.index == idx) { queued = true; break; }
        if (queued) continue;
        SDL_Texture* tex = LoadMapTexture(idx);
        if (tex) prefetchQueue.push_back({idx, tex});
        break;   // 一帧最多一块
    }
}

GDMap::~GDMap()
{
    for (auto& kv : mapCache) if (kv.second) SDL_DestroyTexture(kv.second);
    for (auto& kv : maskCache) if (kv.second) SDL_DestroyTexture(kv.second);
    for (auto& e : prefetchQueue) if (e.tex) SDL_DestroyTexture(e.tex);
    mapCache.clear();
    maskCache.clear();
    prefetchQueue.clear();
}

void GDMap::DumpState() const
{
    printf("[GDMap] %s %dx%d blocks=%d mapCache=%zu maskCache=%zu astar=%zu\n",
        flag.c_str(), width, height, blockNum,
        mapCache.size(), maskCache.size(), astarPoints.size());
}
