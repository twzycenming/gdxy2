#pragma once
// ============================================================================
//  EmoteWindow.h -- 表情窗（lua 界面\窗口\界面\界面_表情.lua）
//
//  530x420，背景 gires/main/message_box2.tga 拉伸到 530x420（lua 取拉伸图像_宽高）
//  窗口坐标：((引擎.宽度-530)//2, 引擎.高度-460)
//
//  初始化：id 0..211 的 gires/emote/%02d.tca（取动画(1):播放(true)），缺文件跳过
//  分页数据照 lua：
//    page1 {0,63},{74,99}
//    page2 {101,113},{117,153},{184,211}
//  每页每列 10 个，by = {55,63}
//    显示位置：x + 8 + h*by[页], y + l*39（l 从 1..10，超过 10 换列 h+1）
//  点击命中 → OnPick(id)（lua：GUI:取输入焦点():添加文本('#'..id)）后关窗
//  上一页(195,391) / 下一页(292,391)，各 60x25，按页显隐
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "MultiSelectButton.h"
#include "res/Image.h"

class EmoteWindow : public UIWindow
{
public:
    static const int kPanelW = 530;
    static const int kPanelH = 420;

    EmoteWindow();
    ~EmoteWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // 点中某个表情 → 回调 id（调用方把它塞进聊天输入框）
    std::function<void(int)> OnPick;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    struct Slot { int id; int x, y; };

    void BuildPageSlots();
    void EnsureEmote(int id);
    void Layout();
    void PageChanged();

private:
    SDL_Renderer* r_ = nullptr;
    Was panelWas_;                 // message_box2.tga 走 Image 加载，不在这里
    Image* panelImg_ = nullptr;
    SDL_Texture* panelTex_ = nullptr;
    int panelTexW_ = 0, panelTexH_ = 0;

    std::unordered_map<int, Was*> emotes_;     // id -> 动画（拥有）
    std::unordered_map<int, bool> missing_;

    std::vector<Slot> slots_;                  // 当前页排好的位置

    int page_ = 1;
    int hoverId_ = -1;      // 鼠标命中的表情（画一层高亮框，解决"看不清点哪"）

    std::unique_ptr<WasButton> pagePrev_;   // 上一页 (195,391,60x25)
    std::unique_ptr<WasButton> pageNext_;   // 下一页 (292,391,60x25)

    int screenW_ = 0, screenH_ = 0;
};
