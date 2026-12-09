#pragma once
// ============================================================================
//  PlayerTrade.h -- 单机「玩家之间交易」（多开进程互通）
//
//  协议照 lua 服务端 对象\角色\交易.lua：
//    · 发起方 Request → 对方看到请求，Accept 后双方进入同一场交易
//    · 双方各自把要给出的物品/银两摆出来（PublishOffer），点「确认」锁定
//    · 双方都点「确定」后，由发起方进程在一个 SQLite 事务里双向结算
//      （物品改归属、银两互换），任何一边校验失败就整体回滚
//
//  数据通路：
//    · 会话状态：data\trade\<fromRid>_<toRid>_<tick>\meta.ini / offer_<rid>.ini
//      （临时文件 + MoveFileEx 改名，读方永远看不到写了一半的内容）
//    · 物品/银子：共享存档库 data\game.db（事务内读写，busy_timeout 5000ms）
// ============================================================================

#include <string>
#include <vector>

namespace PlayerTrade
{

struct OfferItem
{
    int         itemId = 0;
    int         count  = 0;
    std::string name;      // UTF-8
};

struct LocalRole
{
    long long   rid    = 0;
    std::string name;      // UTF-8
    int         level  = 0;
    long long   silver = 0;
};

struct Session
{
    std::string id;        // 目录名（ASCII）
    long long   fromRid = 0;
    long long   toRid   = 0;
    std::string fromName;
    std::string toName;
    int         fromLevel = 0;
    int         toLevel   = 0;
    bool        host      = false;   // 本进程是不是发起方（结算由发起方执行）
    int         state     = 0;       // 见 StateName
    std::string reason;
};

struct PeerOffer
{
    long long                silver    = 0;
    bool                     locked    = false;
    bool                     confirmed = false;
    std::vector<OfferItem>   items;
};

enum class EventType
{
    None = 0,
    Incoming,     // 别人向你发起交易（需要弹确认框）
    Accepted,     // 你发起的交易，对方已同意（开窗）
    Peer,         // 对方报价/确认状态变了（刷新界面）
    Done,         // 交易结算成功
    Declined,     // 对方拒绝 / 超时
    Cancelled,    // 交易被取消
    Failed        // 结算失败（余额/空间/物品变化）
};

struct Event
{
    EventType type = EventType::None;
    Session   session;
    std::string text;
};

// ---- 本地角色（进入游戏 / 换角色后调用）----
void SetLocal(const LocalRole& me);
void ClearLocal();
bool HasLocal();
long long LocalRid();
bool InSession();
void CurrentSession(Session* out);

// ---- 会话操作 ----
bool Request(long long targetRid, const std::string& targetName, int targetLevel,
             std::string* err = nullptr);
bool Accept(const std::string& sid, std::string* err = nullptr);
bool Decline(const std::string& sid);
bool Cancel(const std::string& reason = std::string());

// ---- 报价 / 确认 ----
bool PublishOffer(long long silver, const std::vector<OfferItem>& items,
                  bool locked, std::string* err = nullptr);
bool ConfirmSettle(std::string* err = nullptr);      // lua 角色_交易确定
bool ReadPeerOffer(PeerOffer* out);                  // 对方当前报价
bool ReadMyOffer(PeerOffer* out);                    // 我方当前报价

// ---- 每帧轮询（120ms 节流）：返回本帧产生的事件 ----
std::vector<Event> Poll();

// ---- 库查询 ----
bool FindRoleInfo(long long rid, std::string* name, int* level, long long* silver);
bool IsRoleOnline(long long rid);     // PlayerWorld 里还有心跳

const char* StateName(int state);
std::string LastError();

} // namespace PlayerTrade
