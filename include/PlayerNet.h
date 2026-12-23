#pragma once
// ==================== 同机多开：世界同步（A 方案，留 C 的口子）====================
//   干什么：几个同机的客户端各自把「我是谁、在哪张图、站在哪、什么外形」写进一张
//   共享的世界表；每个客户端再读别人的表，把同图的人画成玩家单位。
//   效果 = 同一个地图互相看得见，不需要任何服务端（命名内核对象由系统托管）。
//
//   传输层：命名共享内存 + seqlock（无锁、防读到写一半的数据），延迟 <1ms。
//
//   ★ 留口子（C 方案）：渲染侧只认 Publish / Peers 这两个语义。以后要扩到真局域网，
//     只需另写一个同样签名的后端（socket/UDP 收发同一个 NetAvatar 结构）替换本实现，
//     main.cpp 里的注入/绘制一行都不用动。
#include <stdint.h>

// 一只敌方单位的战斗快照（队长算完就发出去，跟随端原样照抄，
//   保证两个客户端打的是同一批怪、同样的属性）。POD，可 memcpy。
struct NetEnemySnap {
    int   shape    = 0;
    int   level    = 0;
    float hp       = 0.0f;
    float maxHp    = 0.0f;
    float maxMp    = 0.0f;
    float atk      = 0.0f;
    float speed    = 0.0f;
    int   leader   = 0;   // 头领
    int   baby     = 0;   // 宝宝
    int   catchable = 1;
    char  name[24] = {0};
    char  originName[24] = {0};
    char  skills[64] = {0};   // "龙卷雨击|蛟龙出海"（按名解析成技能 id）
};

// 一个"在线角色"的快照。故意做成 POD（可 memcpy、可序列化），方便将来走 socket。
struct NetAvatar {
    int      pid      = 0;
    long long roleId  = 0;
    int      mapId    = 0;
    float    px       = 0.0f;   // 世界像素坐标（和 heroWorldX / heroWorldY 同口径）
    float    py       = 0.0f;
    int      shape    = 0;      // 当前渲染外形（含坐骑之后的那个）
    int      avatarId = 0;      // photo/facesmall/<id>.tga
    int      level    = 0;
    int      walking  = 0;      // 0=站 1=走
    int      isTeamLeader = 0;  // 1=自己是队长（已创建队伍，头顶有队长标记）；多开跟随只允许点队长
    unsigned nameColor = 0;     // 名字颜色 0xRRGGBBAA（和本机 HeroNameColor 同口径，含「名称颜色」覆盖）
    long long followLeaderId = 0; // 我正在跟的队长 roleId（0=没跟）；多开队长据此统计跟随人数
    int       followSlot = 0;      // 我的队伍节号 1..4（1=紧跟队长，依次往后排，贪吃蛇队形）
    int      direction = 0;     // 八方向朝向 0..7（lua 角色.方向 / GetDirection(dx,dy,8) 口径）
    int      inBattle = 0;
    unsigned battleId = 0;      // 本场战斗标识：同一场团队战斗的几个客户端共用一个（0=没打架）
    int      battleSlot = 0;    // 我方人物位 1..5（队长固定 1，跟随者排 2..5）
    int      petShape = 0;      // 我参战召唤兽的外形（0=本场没有召唤兽）
    char     name[32] = {0};    // UTF-8
    char     title[64] = {0};   // 当前称谓（UTF-8，空=无称谓）
    char     petName[32] = {0}; // 召唤兽名字（战斗里显示在召唤兽脚下）
    // ---- 我方单位战斗数值（别人照抄，保证两边血条/伤害基数一致）----
    float bHp = 0, bMaxHp = 0, bMp = 0, bMaxMp = 0, bAtk = 0, bSpeed = 0;
    // ---- 我方召唤兽数值 ----
    float pHp = 0, pMaxHp = 0, pMp = 0, pMaxMp = 0, pAtk = 0, pSpeed = 0;
    // ---- 敌方编队（队长填）----
    int          enemyCount = 0;
    NetEnemySnap enemies[10];
};

namespace PlayerWorld {
// 加入本机世界（建/开共享区 + 占一个 slot）。重复调用安全。
bool Attach();
void Detach();
// 上报自己（建议 20Hz 左右）
void Publish(const NetAvatar& me);
// 取同机其它在线角色（已剔除自己，以及心跳超过 2.5 秒的"尸体"）
int  Peers(NetAvatar* out, int maxCount);
int  SlotCount();
}
