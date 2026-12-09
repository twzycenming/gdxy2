#pragma once
#include <vector>
#include <string>
#include <stdint.h>
#include "ujpeg.h"

class GDXY2
{
public:
    struct RGB
    {
        uint8_t R;
        uint8_t G;
        uint8_t B;
    };
    struct RGBA : RGB
    {
        uint8_t A;
    };
    struct FrameHeader
    {
        int32_t key_x;
        int32_t key_y;
        uint32_t width;
        uint32_t height;
    };
private:
    uJPEG m_ujpeg;
public:
    GDXY2() = default;
    std::vector<uint8_t> read_mapx(const std::vector<uint8_t>& bytes, bool mapx_mode);
    std::vector<uint8_t> repair_jpeg(const std::vector<uint8_t>& bytes);
    std::vector<uint8_t> read_jpeg(const std::vector<uint8_t>& bytes);
    std::vector<uint8_t> read_mask(const std::vector<uint8_t>& bytes,int width,int height);
    std::vector<uint8_t> read_was(const std::vector<uint8_t>& bytes,const std::vector<uint8_t>& pal);
    uint32_t string_id(const std::string& s);
    std::vector<uint8_t> format_pal(const std::vector<uint8_t>& pal);
    size_t decompress_mask(void* in,void* out);
    void jpeg_repair(uint8_t* Buffer,uint32_t inSize,uint8_t* outBuffer,uint32_t* outSize);
    void byte_swap(uint16_t& value);
    uint32_t set_alpha(RGBA Color,uint8_t Alpha);
    RGBA RGB565to888(uint16_t color,uint8_t Alpha = 255);
};