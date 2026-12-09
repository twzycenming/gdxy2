#pragma once
// ============================================================================
//  PlistAtlas.h -- cocos2d 图集帧表（TexturePacker format 2）解析
//
//  实测样本（res2d\resource\ani\xin_chang_an_cheng\dong_wu\ya_zi_stand6.plist）：
//    <key>frames</key><dict>
//      <key>6000</key><dict>
//        <key>frame</key><string>{{0,0},{82,91}}</string>      图集内矩形（逻辑尺寸）
//        <key>offset</key><string>{0,7}</string>                内容中心相对原图中心的偏移（y 向上为正）
//        <key>rotated</key><true/>                              帧在图集里旋转 90° 存储
//        <key>sourceColorRect</key><string>{{0,0},{82,91}}</string>
//        <key>sourceSize</key><string>{82,105}</string>         未裁剪原图尺寸
//      </dict>
//    ...
//  帧名是数字字符串，按数值升序播放；plist 没有 fps 字段（cocos 默认 1/12 秒/帧）。
//
//  绘制换算（cocos anchor=(0.5,0.5)，锚点落在 sourceSize 上）：
//    内容中心 cx = inst.x + offX
//    内容中心 cy = inst.y - offY          （cocos y 向上，屏幕 y 向下 → 取负）
//    dst = { cx - dispW/2, cy - dispH/2, dispW, dispH }
//  rotated 帧：src 宽高互换（src 已是交换后的图集矩形），绘制时绕 dst 中心反向转 90°。
// ============================================================================
#include <SDL2/SDL.h>

#include <string>
#include <vector>

namespace Atlas
{
struct Frame
{
    SDL_Rect src{0, 0, 0, 0};   // 图集源矩形；rotated 时已交换成 {x,y,disp_h,disp_w}
    int  offX = 0;              // cocos offset（正 = 右）
    int  offY = 0;              // cocos offset（正 = 上）
    int  dispW = 0;             // 逻辑内容宽（frame 的 w）
    int  dispH = 0;             // 逻辑内容高（frame 的 h）
    int  srcW = 0;              // sourceSize 宽（锚点基准）
    int  srcH = 0;              // sourceSize 高
    bool rotated = false;
    int  index = 0;             // 帧名字的数值（排序用）
};

// 解析 plist XML；成功返回 true（frames 已按 index 升序）
bool Parse(const std::string& xml, std::vector<Frame>& frames);
}   // namespace Atlas
