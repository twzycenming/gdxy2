#pragma once

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/ValueGuard.h"

enum class AttrType
{
    HERO,
    PET
};

class RoleInfo;
class Image;

// ============================================================================
//  AttrWindow -- 人物/宠物属性窗口（素材与坐标完全对齐 lua 客户端）
//
//  lua 源：lua-Client\界面\窗口\人物\属性.lua（337x450，窗口贴右边）
//          lua-Client\界面\窗口\召唤\属性.lua（371x517）
//
//  背景直接用 lua 的原始素材（从解包 data 目录读，失败才退回 assets\*.was）：
//    人物：gires2/0xA16FD45C.tcp   337x450
//    宠物：gires2/0x4924E353.tga   371x517
//    头像：photo/facelarge/<id>.tga 75x100  @ (46,39)
//    头像框：gires4/经典红木/元件按钮/头像框花.tcp 80x107  @ (43,35)
//
//  数值来源：RoleInfo（sqlite 角色表 + 数据 blob，键名 UTF-8）
//  加点：4 组 +/- 按钮（本地预览）
//  底部：严格按 lua 的 6 个「红木中按钮」：
//        七十二变 / 技能查看 / 抗性 / 更改称谓 / 更改属性 / 作坊
//        原来的 保存/+10万经验/+等级/+转生 已迁到 F12 GM 管理面板。
// ============================================================================

class AttrWindow : public UIWindow
{
public:

    AttrWindow();
    ~AttrWindow();

    bool Init(SDL_Renderer* renderer,
              AttrType type,
              int posX,
              int posY);

    void SetRole(const RoleInfo* r);      // 绑定当前角色；nullptr = 显示占位

    // 成长回调（返回 true = 成功，窗口随即清掉本地加点）：
    //   保存  → 把 add_[4] 落库（四维+潜力+重算属性）
    //   +经验 → 走 lua 的 添加经验 → 添加等级 链路
    void SetGrowthCallbacks(std::function<bool()> onSave,
                            std::function<bool()> onAddExp,
                            std::function<bool()> onAddLevel = nullptr,
                            std::function<bool()> onReincarn = nullptr);

    // lua 人物属性窗口底部 6 个按钮的窗口回调
    void SetWindowCallbacks(std::function<void()> onTransform,
                            std::function<void()> onSkill,
                            std::function<void()> onResist,
                            std::function<void()> onTitle,
                            std::function<void()> onWorkshop);

    // GM 面板按钮仍复用原属性窗的成长链路：
    //   0 保存加点 / 1 +10万经验 / 2 +等级 / 3 +转生
    bool TriggerSavePoints();
    bool TriggerAddExp();
    bool TriggerAddLevel();
    bool TriggerReincarn();

    // 保存/加经验后的短提示（画在窗口底部，2 秒淡出），避免"点了没反应"的错觉
    void ShowToast(const std::string& text, int ms = 2000);

    // ---- 自测接口 ----
    int       AddPoints(int idx) const;   // 0 根骨 / 1 灵性 / 2 力量 / 3 敏捷
    long long PotentialLeft() const;      // 剩余潜力（已扣本地加点）
    void      ClearAdds();                // 清空本地加点（保存成功后）
    bool      HasFace() const { return face_ != nullptr; }
    int       FaceId() const { return faceId_; }
    int       BgWidth()  const { return bgW_; }
    int       BgHeight() const { return bgH_; }

    bool HandleEvent(const SDL_Event& e) override;

    void Update() override;
    void Render() override;

protected:

    bool IsInWindow(int mx,int my) const override;

    bool IsDragArea(int mx,int my) const override;

    void OnMove() override;

private:

    bool LoadBackground();                // lua 素材优先，assets\*.was 兜底

    void LoadDecor();                     // 头像框

    void SetupCallbacks();

    void BuildButtons();

    void LayoutButtons();

    void DrawButtonLabels();              // 保存 / +10万经验 的文字（画在按钮 sprite 上）

    void ApplyAdd(int idx, int delta);

    void UpdateButtons();

    void RefreshFace();

    void DrawTexts();

    std::string ValueOf(int row) const;

    // ---- 防 CE（内存修改器）改窗口数值 ----------------------------------
    // 窗口里显示的每个数字都不再直连 role_->DataNum()：全部过 ValueGuard。
    //   · CE 改窗口缓存/副本 -> 下一帧多副本多数票 + MAC 校验直接修回去
    //   · CE 改数据源（RoleInfo 里的数）-> 超出跳变预算一律丢弃，显示值不变
    //   · 数值在内存里任何时刻都不是明文，也不是固定地址（每帧换 key 重编码）
    enum GuardField
    {
        GF_Level = 0, GF_ShengWang, GF_ZhanJi,
        GF_Hp, GF_HpMax, GF_Mp, GF_MpMax, GF_Atk, GF_Spd,
        GF_Exp, GF_ExpMax,
        GF_GenGu, GF_LingXing, GF_LiLiang, GF_MinJie, GF_QianLi,
        GF_Count
    };

    void      InitGuard() const;
    void      SyncGuard(bool initial) const;   // 打开窗口/切角色/加点保存/升级后重取基线
    long long GNum(const char* key) const;     // 取数唯一入口（带篡改过滤）
    void      SanitizeAdds();                  // 本地加点缓冲的每帧自检
    static const char* GuardKeyName(int id);   // 槽号 -> RoleInfo 键名

private:

    AttrType attrType;

    const RoleInfo* role_;

    Was  bgWas;                           // .tcp 背景（人物页）
    Image* bgImg_;                        // .tga 背景（宠物页）
    int  bgW_, bgH_;

    Was  faceFrame_;                      // 头像框花
    Was  addSprite_;                      // 微调右.tcp（lua 的「+」按钮）
    Was  subSprite_;                      // 微调左.tcp（lua 的「-」按钮）
    Was  redButtonSprite_;                // 按钮.tcp（85x24，3 帧，lua 红木中按钮）

    std::unique_ptr<WasButton> closeBtn;

    std::vector<std::unique_ptr<WasButton>> addBtn;   // 4 个「+」
    std::vector<std::unique_ptr<WasButton>> subBtn;   // 4 个「-」
    std::vector<std::unique_ptr<WasButton>> luaBtn;   // lua 底部 6 个红木中按钮

    int  addHoldTick_[4] = { 0, 0, 0, 0 };            // 按住「+」的连加节流
    int  subHoldTick_[4] = { 0, 0, 0, 0 };            // 按住「-」的连减节流

    int  add_[4];                                     // 本地加点（未落库）

    std::function<bool()> OnSavePoints;
    std::function<bool()> OnAddExp;
    std::function<bool()> OnAddLevel;
    std::function<bool()> OnReincarn;

    std::function<void()> OnOpenTransform;
    std::function<void()> OnOpenSkill;
    std::function<void()> OnOpenResist;
    std::function<void()> OnOpenTitle;
    std::function<void()> OnOpenWorkshop;

    std::string toast_;                   // 底部短提示文本
    uint32_t    toastUntil_ = 0;          // SDL_GetTicks 过期时间

    int    faceId_;
    Image* face_;

    // 窗口显示的数值全部存在这里面（3 份随机布局副本 + 每帧换 key）
    mutable ValueGuard guard_;
    mutable bool       guardInit_    = false;
    mutable uint64_t   tamperShown_  = 0;   // 日志节流：已打印过的篡改次数
    mutable uint32_t   tamperLogTick_ = 0;  // 日志节流：上次打印时刻
};
