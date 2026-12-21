#pragma once
// ============================================================================
//  ItemTip -- lua 界面\鼠标\物品.lua:46 GUI控件:物品提示 的共用绘制
//
//  lua 口径：
//    txt = '#Y#F名称19:%s#r#W#F默认13:%s#r'（名称19号黄、描述13号白）
//          法宝：'#R#F默认13:%s#r#W%s#r'（名称13号红）
//          + 属性 + '#r#R【禁交易】'
//    h = 文本高 + 10，最小 160；宽固定 310
//    底图 gires4/经典红木/元件按钮/透明框_2.tcp 九宫格拉伸 310×h
//    图标 120×120 @ (5,5)，文本区 x=125 宽 185
//    位置：调用方给 (x,y)，x+310>屏宽 → x=屏宽-310；y+h>屏高 → y=屏高-h
//
//  UI 层复用：商城 ShopWindow / NPC 购买 NpcBuyWindow 都用这一份，
//  避免像 BagWindow 那样各处再实现一遍导致文案、尺寸、颜色漂移。
// ============================================================================

#include <SDL2/SDL.h>

#include <functional>
#include <string>

#include "LuaValue.hpp"

class Was;

namespace ItemTip
{
const int kWidth = 310;   // 提示框固定宽（并排对比摆位用）

// lua 物品:取描述() 的「装备」分支：等级需求/属性要求/基本属性/耐久/制作人
std::string BuildEquipDescText(const LuaValue& d);

// 物品类别（lua 客户端 界面\数据\物品.lua 的 物品类别 表 + 装备库 类别=2）：
//   装备库里的名字 → "装备"；道具脚本 类别 1/3/11 → 药物/材料/礼包；其余 "道具"
std::string CategoryLabel(const std::string& name);

// 提示左上角的「四字印章框」（lua 物品.lua: 印章 = 四字印章框拉伸 utf8.len(类别)*16+4，
//   红字 14 号居中）；category 为空不画。贴图跟随渲染器只加载一次。
void DrawCategoryStamp(SDL_Renderer* renderer, int x, int y, const std::string& category);
// 退出时在 SDL_DestroyRenderer/SDL_Quit 之前释放印章框静态缓存纹理
void ShutdownCategoryStamp();

// 只计算提示框高度（宽固定 310，高 = 文本行数 + 最小 160），不算位置
int MeasureHeight(const std::string& desc, const std::string& attr, bool noTrade = false);

// 按指定左上角 (x,y) 直接画（不自动夹屏，供装备左右对比这种并排提示框用）；返回框高
int DrawAt(SDL_Renderer* renderer,
           Was& tipWas,
           const std::string& name,
           const std::string& desc,
           const std::string& attr,
           int iconItemId,
           int x, int y,
           const std::function<SDL_Texture*(int)>& iconProvider,
           const std::string& category = std::string(),
           bool noTrade = false);

// iconProvider(itemId) 返回物品图标纹理（由调用窗口用已有缓存提供）
// category: lua 的 类别；填 "法宝" 时名称按 lua 用 13 号红字
// noTrade:  是否追加 #r#R【禁交易】
void Draw(SDL_Renderer* renderer,
          Was& tipWas,
          const std::string& name,
          const std::string& desc,
          const std::string& attr,
          int iconItemId,
          int anchorX, int anchorY,
          int screenW, int screenH,
          const std::function<SDL_Texture*(int)>& iconProvider,
          const std::string& category = std::string(),
          bool noTrade = false,
          bool centerScreen = false);
} // namespace ItemTip
