#include "NpcInfo.h"
#include "AnimFactory.h"
#include "core/NpcProfile.h"
#include "utils.hpp"

// ==================== 移动构造：转移纹理与动画所有权 ====================
NpcInfo::NpcInfo(NpcInfo&& o) noexcept
    : id(o.id),
      name(std::move(o.name)),
      avatarId(o.avatarId),
      script(std::move(o.script)),
      category(o.category),
      mapNpcIndex(o.mapNpcIndex),
      mapNpcMapId(o.mapNpcMapId),
      type(o.type),
      wanderRadius(o.wanderRadius),
      worldX(o.worldX), worldY(o.worldY),
      homeX(o.homeX),   homeY(o.homeY),
      spawnX(o.spawnX), spawnY(o.spawnY),
      destX(o.destX),   destY(o.destY),
      direction(o.direction),
      sprite(std::move(o.sprite)),
      loaded(o.loaded),
      loadFailed(o.loadFailed),
      visible(o.visible),
      walking(o.walking),
      flyMode(o.flyMode),
      path(std::move(o.path)),
      pathIdx(o.pathIdx),
      targetX(o.targetX), targetY(o.targetY),
      wanderTimer(o.wanderTimer),
      aiHdgX(o.aiHdgX), aiHdgY(o.aiHdgY),
      aiFaceX(o.aiFaceX), aiFaceY(o.aiFaceY), aiHasFace(o.aiHasFace),
      teamSlot(o.teamSlot), teamJoinAt(o.teamJoinAt), followSlot(o.followSlot),
      freeTeamId(o.freeTeamId), freeTeamLeader(o.freeTeamLeader),
      freeTeamSlot(o.freeTeamSlot), freeFollow(o.freeFollow),
      partnerFollower(o.partnerFollower), partnerIndex(o.partnerIndex),
      partnerSlot(o.partnerSlot), partnerJoinAt(o.partnerJoinAt), partnerFollow(o.partnerFollow),
      stealthPhase(o.stealthPhase),
      stealthTimer(o.stealthTimer),
      lastTriggerMinute(o.lastTriggerMinute),
      stealthForceShown(o.stealthForceShown),
      isTaskMon(o.isTaskMon),
      taskScript(std::move(o.taskScript)),
      ttl(o.ttl),
      questNpc(std::move(o.questNpc)),
      nameTexture(o.nameTexture),
      nameW(o.nameW), nameH(o.nameH),
      reincarn(o.reincarn),
      nameColor(o.nameColor),
      remotePlayer(o.remotePlayer),
      remoteRoleId(o.remoteRoleId),
      remoteWalking(o.remoteWalking),
      remoteMapId(o.remoteMapId),
      remoteTargetX(o.remoteTargetX), remoteTargetY(o.remoteTargetY),
      remoteVX(o.remoteVX), remoteVY(o.remoteVY),
      remoteLastTx(o.remoteLastTx), remoteLastTy(o.remoteLastTy), remoteLastMs(o.remoteLastMs),
      remoteIsTeamLeader(o.remoteIsTeamLeader),
      remoteTitle(std::move(o.remoteTitle)),
      remoteBattleId(o.remoteBattleId), remotePetShape(o.remotePetShape), remotePetName(o.remotePetName)
{
    o.nameTexture = nullptr;
    o.nameW = 0;
    o.nameH = 0;
}

NpcInfo& NpcInfo::operator=(NpcInfo&& o) noexcept
{
    if (this == &o) return *this;
    ReleaseNameTexture();
    id = o.id;
    name = std::move(o.name);
    avatarId = o.avatarId;
    script = std::move(o.script);
    category = o.category;
    mapNpcIndex = o.mapNpcIndex;
    mapNpcMapId = o.mapNpcMapId;
    type = o.type;
    wanderRadius = o.wanderRadius;
    worldX = o.worldX; worldY = o.worldY;
    homeX = o.homeX;   homeY = o.homeY;
    spawnX = o.spawnX; spawnY = o.spawnY;
    destX = o.destX;   destY = o.destY;
    direction = o.direction;
    sprite = std::move(o.sprite);
    loaded = o.loaded;
    loadFailed = o.loadFailed;
    visible = o.visible;
    walking = o.walking;
    flyMode = o.flyMode;
    path = std::move(o.path);
    pathIdx = o.pathIdx;
    targetX = o.targetX; targetY = o.targetY;
    wanderTimer = o.wanderTimer;
    aiHdgX = o.aiHdgX; aiHdgY = o.aiHdgY;
    aiFaceX = o.aiFaceX; aiFaceY = o.aiFaceY; aiHasFace = o.aiHasFace;
    teamSlot = o.teamSlot; teamJoinAt = o.teamJoinAt; followSlot = o.followSlot;
    freeTeamId = o.freeTeamId; freeTeamLeader = o.freeTeamLeader;
    freeTeamSlot = o.freeTeamSlot; freeFollow = o.freeFollow;
    partnerFollower = o.partnerFollower; partnerIndex = o.partnerIndex;
    partnerSlot = o.partnerSlot; partnerJoinAt = o.partnerJoinAt; partnerFollow = o.partnerFollow;
    stealthPhase = o.stealthPhase;
    stealthTimer = o.stealthTimer;
    lastTriggerMinute = o.lastTriggerMinute;
    stealthForceShown = o.stealthForceShown;
    isTaskMon = o.isTaskMon;
    taskScript = std::move(o.taskScript);
    ttl = o.ttl;
    questNpc = std::move(o.questNpc);
    nameTexture = o.nameTexture;
    nameW = o.nameW; nameH = o.nameH;
    reincarn = o.reincarn;
    nameColor = o.nameColor;
    remotePlayer = o.remotePlayer;
    remoteRoleId = o.remoteRoleId;
    remoteWalking = o.remoteWalking;
    remoteMapId = o.remoteMapId;
    remoteTargetX = o.remoteTargetX;
    remoteTargetY = o.remoteTargetY;
    remoteVX = o.remoteVX; remoteVY = o.remoteVY;
    remoteLastTx = o.remoteLastTx; remoteLastTy = o.remoteLastTy;
    remoteLastMs = o.remoteLastMs;
    remoteIsTeamLeader = o.remoteIsTeamLeader;
    remoteTitle = std::move(o.remoteTitle);
    remoteBattleId = o.remoteBattleId;
    remotePetShape = o.remotePetShape;
    remotePetName = o.remotePetName;
    o.nameTexture = nullptr;
    o.nameW = 0;
    o.nameH = 0;
    return *this;
}

NpcInfo::~NpcInfo()
{
    ReleaseNameTexture();
}

void NpcInfo::ReleaseNameTexture()
{
    if (nameTexture) {
        SDL_DestroyTexture(nameTexture);
        nameTexture = nullptr;
    }
    nameW = 0;
    nameH = 0;
}

void NpcInfo::ReleaseVisual()
{
    if (!loaded) return;
    sprite.reset();
    loaded = false;
    // loadFailed 不重置：资源确实缺失的 NPC 不要反复重试。
    ReleaseNameTexture();
}

// ==================== 按配置初始化 ====================
void NpcInfo::Init(const NpcConfig& cfg)
{
    id   = cfg.id;
    name = cfg.name;
    direction    = cfg.direction;
    wanderRadius = cfg.wanderRadius;
    // 照 lua：头像就是外形。
    //   npc.lua 的每条数据只有 外形/方向/名称/x/y/脚本，没有 头像 字段，
    //   服务端 角色_NPC对话 返回的 npc.头像 自然是 nil，
    //   客户端 头像:置头像(_外形 ~= 0 and _外形 or 外形) 回落到 外形 —— 再拿 外形 去找 photo/npc/%04d.tga。
    //   所以这里不需要「名字→头像」的映射表，除非哪天 lua 数据里真写了 头像。
    avatarId = id;
    script   = cfg.script ? std::string(cfg.script) : NpcProfile::ScriptOf(name);
    category = (cfg.category && *cfg.category) ? cfg.category : "普通";
    switch (cfg.type) {
        case 1:  type = NpcType::Wander;  break;
        case 2:  type = NpcType::Stealth; break;
        case 3:  type = NpcType::Player;  break;
        default: type = NpcType::Static;  break;
    }
    constexpr float TILE_W = 20.0f, TILE_H = 20.0f;
    worldX = cfg.tileX;  worldY = cfg.tileY;
    homeX = spawnX = cfg.tileX * TILE_W;
    homeY = spawnY = cfg.tileY * TILE_H;
    destX = cfg.destTileX * TILE_W;
    destY = cfg.destTileY * TILE_H;
    if (type == NpcType::Stealth) {
        visible = false;
        stealthPhase = StealthPhase::Hidden;
    }
}

// ==================== 靠近时创建动画 ====================
bool NpcInfo::EnsureLoaded(SDL_Renderer* renderer, TTF_Font* font)
{
    if (loaded) return true;
    if (loadFailed) return false;
    // 地图上的 Static NPC / 活动怪只会站立，单独只加载站姿；
    // Player/Stealth 会走路，仍加载 run/walk/stand 三件套。
    sprite = Anim::CreateCharacter(renderer, id, type == NpcType::Static, direction);
    if (!sprite) {
        Log("[NPC LOAD FAIL] id=%d %s\n", id, name.c_str());
        loadFailed = true;
        return false;
    }
    sprite->SetDirection(direction);
    BuildNameTexture(renderer, font);
    loaded = true;
    return true;
}

// ==================== 名字纹理 ====================
void NpcInfo::BuildNameTexture(SDL_Renderer* r, TTF_Font* f)
{
    if (nameTexture) return;
    if (!f || name.empty()) return;
    SDL_Color c = nameColor;   // 默认 (255,255,100)；伙伴跟随体由 main.cpp 写成主角名称颜色
    std::string utf8 = ToUtf8Auto(name.c_str());
    SDL_Surface* surf = TTF_RenderUTF8_Blended(f, utf8.c_str(), c);
    if (!surf) return;
    nameTexture = SDL_CreateTextureFromSurface(r, surf);
    nameW = surf->w; nameH = surf->h;
    SDL_FreeSurface(surf);
}
