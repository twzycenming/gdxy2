#include "HeroAnim.h"

// 悬停高亮 / 悬停命中：lua 战斗\对象.lua 的
//   检查透明(x,y) -> 动画:置高亮(true)
// 置高亮是逐帧委托给当前动作的（资源\动画.lua:161），所以这里也必须对
// "当前动作的当前帧"整只精灵处理，不能只画一个外框。
void HeroAnim::RenderHighlight(SDL_Renderer* r, int x, int y, unsigned char strength)
{
    Was* w = CurrentWas();
    if (!w) return;
    w->RenderHighlight(r, x, y, strength);
}

bool HeroAnim::HitTest(int x, int y, int mx, int my) const
{
    // CurrentWas 在动作兜底时可能改写当前动作，沿用与绘制同一个入口。
    HeroAnim* self = const_cast<HeroAnim*>(this);
    Was* w = self->CurrentWas();
    return w && w->HitTest(x, y, mx, my, 1.0f);
}
