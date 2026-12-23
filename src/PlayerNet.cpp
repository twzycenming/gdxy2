// ==================== 同机多开：世界同步（共享内存版）====================
//   一块命名共享内存 `Local\GDXY2_World_v1`，容量 = 24 个 slot。
//   每个进程启动时占一个 slot，运行时按 20Hz 把 NetAvatar 写进去；
//   别人读的时候用 seqlock 校验序号（写中=奇数），读到写一半就重试。
//
//   为什么不用 socket：同机不需要，共享内存零拷贝、零延迟、而且不占端口。
//   为什么不用文件/DB：每帧落盘太慢，而且会持续改存档库（触发 ArchiveGuard）。
//
//   ★ 将来换 socket 后端：把 Publish/Peers 里操作 g_w 的部分换成 UDP 收发即可，
//     结构体 NetAvatar 是 POD，直接 memcpy 就能发。
#include "PlayerNet.h"

#include <windows.h>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace {

const char* kMapName   = "Local\\GDXY2_World_v1";
const char* kClaimMutex= "Local\\GDXY2_WorldClaim_v1";
const int   kSlots     = 24;
const long  kMagic     = 0x57445847;   // 'GDXW'
const long  kVersion   = 8;            // v8：加多开跟随关系（队长 roleId + 节号 1..4，最多 4 个队友）
const DWORD kStaleMs   = 2500;         // 超过这个时间没心跳 = 进程崩了/退了

#pragma pack(push, 4)
struct Slot {
    volatile long seq;          // seqlock：奇数=正在写
    volatile long used;
    volatile long pid;
    long long     roleId;
    long          mapId;
    float         px, py;
    long          shape, avatarId, level, walking, inBattle;
    long          isTeamLeader, nameColor;
    long          followLeaderId, followSlot;
    long          direction;
    long          battleId, petShape;
    long          battleSlot;
    float         bHp, bMaxHp, bMp, bMaxMp, bAtk, bSpeed;
    float         pHp, pMaxHp, pMp, pMaxMp, pAtk, pSpeed;
    long          enemyCount;
    NetEnemySnap  enemies[10];
    char          name[32];
    char          title[64];
    char          petName[32];
    DWORD         lastTick;
};
struct World {
    volatile long magic;
    volatile long version;
    Slot slots[kSlots];
};
#pragma pack(pop)

HANDLE g_hMap   = NULL;
World* g_w      = NULL;
int    g_mySlot = -1;

int  MyPid() { return (int)GetCurrentProcessId(); }

} // namespace

// ==================== Attach ====================
bool PlayerWorld::Attach()
{
    if (g_w) return true;

    g_hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE,
                                0, (DWORD)sizeof(World), kMapName);
    if (!g_hMap) return false;
    g_w = (World*)MapViewOfFile(g_hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(World));
    if (!g_w) { CloseHandle(g_hMap); g_hMap = NULL; return false; }

    // 首次建立 / 上个版本残留：清零重建（此时还没开始写，安全）
    if (g_w->magic != kMagic || g_w->version != kVersion)
    {
        memset((void*)g_w, 0, sizeof(World));
        g_w->version = kVersion;
        g_w->magic = kMagic;
    }

    // 占 slot：加个命名互斥量，免得两个进程同时抢同一个空位
    HANDLE hm = CreateMutexA(NULL, FALSE, kClaimMutex);
    if (hm) WaitForSingleObject(hm, 1000);

    const DWORD now = GetTickCount();
    int slot = -1;
    for (int i = 0; i < kSlots; ++i)
        if (g_w->slots[i].used == 0) { slot = i; break; }
    if (slot < 0)                       // 满了：找个心跳超时的顶掉
        for (int i = 0; i < kSlots; ++i)
            if (now - g_w->slots[i].lastTick > kStaleMs) { slot = i; break; }
    if (slot < 0) slot = 0;             // 极端情况：挤掉 0 号

    g_mySlot = slot;
    Slot& s = g_w->slots[slot];
    InterlockedIncrement(&s.seq);       // 写中
    memset((void*)((char*)&s + offsetof(Slot, roleId)), 0, sizeof(Slot) - offsetof(Slot, roleId));
    s.pid    = (long)MyPid();
    s.used   = 1;
    s.lastTick = now;
    InterlockedIncrement(&s.seq);       // 写完

    if (hm) { ReleaseMutex(hm); CloseHandle(hm); }
    return true;
}

// ==================== Detach ====================
void PlayerWorld::Detach()
{
    if (g_w && g_mySlot >= 0)
    {
        Slot& s = g_w->slots[g_mySlot];
        InterlockedIncrement(&s.seq);
        s.used = 0;
        s.roleId = 0;
        s.pid = 0;
        InterlockedIncrement(&s.seq);
    }
    if (g_w) { UnmapViewOfFile(g_w); g_w = NULL; }
    if (g_hMap) { CloseHandle(g_hMap); g_hMap = NULL; }
    g_mySlot = -1;
}

// ==================== Publish ====================
void PlayerWorld::Publish(const NetAvatar& me)
{
    if (!g_w || g_mySlot < 0) return;
    Slot& s = g_w->slots[g_mySlot];
    InterlockedIncrement(&s.seq);
    s.pid      = (long)MyPid();
    s.roleId   = me.roleId;
    s.mapId    = me.mapId;
    s.px       = me.px;
    s.py       = me.py;
    s.shape    = me.shape;
    s.avatarId = me.avatarId;
    s.level    = me.level;
    s.walking  = me.walking;
    s.isTeamLeader = me.isTeamLeader;
    s.nameColor = (long)me.nameColor;
    s.followLeaderId = (long)me.followLeaderId;
    s.followSlot = (long)me.followSlot;
    s.direction = (long)me.direction;   // 八方向朝向（远端角色/跟随者照抄）
    s.inBattle = me.inBattle;
    s.battleId = (long)me.battleId;
    s.petShape = (long)me.petShape;
    s.battleSlot = (long)me.battleSlot;
    s.bHp = me.bHp; s.bMaxHp = me.bMaxHp; s.bMp = me.bMp; s.bMaxMp = me.bMaxMp;
    s.bAtk = me.bAtk; s.bSpeed = me.bSpeed;
    s.pHp = me.pHp; s.pMaxHp = me.pMaxHp; s.pMp = me.pMp; s.pMaxMp = me.pMaxMp;
    s.pAtk = me.pAtk; s.pSpeed = me.pSpeed;
    s.enemyCount = (long)me.enemyCount;
    memcpy((void*)s.enemies, me.enemies, sizeof(s.enemies));
    memcpy((void*)s.name, me.name, sizeof(s.name));
    memcpy((void*)s.title, me.title, sizeof(s.title));
    memcpy((void*)s.petName, me.petName, sizeof(s.petName));
    s.lastTick = GetTickCount();
    InterlockedIncrement(&s.seq);
}

// ==================== Peers ====================
int PlayerWorld::Peers(NetAvatar* out, int maxCount)
{
    if (!g_w || !out || maxCount <= 0) return 0;
    const long  myPid = (long)MyPid();
    const DWORD now   = GetTickCount();
    int n = 0;

    for (int i = 0; i < kSlots && n < maxCount; ++i)
    {
        Slot& s = g_w->slots[i];
        if (!s.used) continue;
        if (s.pid == myPid) continue;                       // 自己
        if (s.roleId <= 0) continue;
        if (now - s.lastTick > kStaleMs) continue;          // 对方已经不在线

        for (int retry = 0; retry < 3; ++retry)
        {
            const long seq0 = s.seq;
            if (seq0 & 1) { Sleep(0); continue; }           // 正在写，稍后重试

            NetAvatar a;
            a.pid      = (int)s.pid;
            a.roleId   = s.roleId;
            a.mapId    = (int)s.mapId;
            a.px       = s.px;
            a.py       = s.py;
            a.shape    = (int)s.shape;
            a.avatarId = (int)s.avatarId;
            a.level    = (int)s.level;
            a.walking  = (int)s.walking;
            a.isTeamLeader = (int)s.isTeamLeader;
            a.nameColor = (unsigned)s.nameColor;
            a.followLeaderId = (long long)s.followLeaderId;
            a.followSlot = (int)s.followSlot;
            a.direction = (int)s.direction;
            a.inBattle = (int)s.inBattle;
            a.battleId = (unsigned)s.battleId;
            a.petShape = (int)s.petShape;
            a.battleSlot = (int)s.battleSlot;
            a.bHp = s.bHp; a.bMaxHp = s.bMaxHp; a.bMp = s.bMp; a.bMaxMp = s.bMaxMp;
            a.bAtk = s.bAtk; a.bSpeed = s.bSpeed;
            a.pHp = s.pHp; a.pMaxHp = s.pMaxHp; a.pMp = s.pMp; a.pMaxMp = s.pMaxMp;
            a.pAtk = s.pAtk; a.pSpeed = s.pSpeed;
            a.enemyCount = (int)s.enemyCount;
            memcpy(a.enemies, (const void*)s.enemies, sizeof(a.enemies));
            memcpy(a.name, (const char*)s.name, sizeof(a.name));
            a.name[sizeof(a.name) - 1] = 0;
            memcpy(a.title, (const char*)s.title, sizeof(a.title));
            a.title[sizeof(a.title) - 1] = 0;
            memcpy(a.petName, (const char*)s.petName, sizeof(a.petName));
            a.petName[sizeof(a.petName) - 1] = 0;

            const long seq1 = s.seq;
            if (seq0 == seq1 && !(seq1 & 1)) { out[n++] = a; break; }
        }
    }
    return n;
}

int PlayerWorld::SlotCount()
{
    if (!g_w) return 0;
    const DWORD now = GetTickCount();
    int n = 0;
    for (int i = 0; i < kSlots; ++i)
        if (g_w->slots[i].used && now - g_w->slots[i].lastTick <= kStaleMs) ++n;
    return n;
}
