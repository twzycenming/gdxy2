#pragma once
// ============================================================================
//  DdsDecode.h -- DDS 图集解码（DXT1 / DXT5 → RGBA8）
//
//  实测样本：res2d\resource\ani\xin_chang_an_cheng\dong_wu\ya_zi_stand6.dds
//    262272 字节，头 'DDS ' + dwSize=124 + dwFlags=0x00081007
//    height=512 width=512，DDPF_FOURCC + 'DXT5'，单 mip（mipmapCount=0）
//  这类 dds 是 TexturePacker 出的图集，帧矩形由同名 .plist 描述。
// ============================================================================
#include <SDL2/SDL.h>

#include <cstdint>
#include <vector>

namespace Dds
{
// 把 dds 字节解成 RGBA8 像素（行优先，w*h*4）。只解第一级 mip。
bool DecodeToRGBA(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba, int& w, int& h);

// 用已解像素建一张静态纹理（失败返回 nullptr）
SDL_Texture* CreateTexture(SDL_Renderer* renderer, const std::vector<uint8_t>& rgba, int w, int h);

// 便捷：dds 字节 → 纹理
SDL_Texture* CreateTextureFromDds(SDL_Renderer* renderer, const uint8_t* data, size_t size,
                                  int* outW = nullptr, int* outH = nullptr);
}   // namespace Dds
