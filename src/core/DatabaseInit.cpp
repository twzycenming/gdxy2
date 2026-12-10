//DatabaseInit.cpp
//  单机版：数据库就是 lua 服务端同构的 sqlite（data/game.db）。
//  文件不存在 → 按 lua 那份表结构自动建库（空库、零角色），角色由「创建角色」界面写入。
//  这里只负责 连接/校验/查列表/建角色/读档/存档。

#include "DatabaseInit.hpp"
#include "core/ArchiveGuard.h"
#include "core/SecretVault.h"
#include "utils.hpp"
#include "../../platform/platform.h"   // plat::EnsureDirForFile：建目录不抛异常

#if defined(GDXY2_IOS)
// platform/ios_entry.c：把诊断信息写进 Documents/gdxy2_boot.log（文件 App 可读）
extern "C" void gdxy2_ios_log(const char* fmt, ...);
#include <unistd.h>   // getcwd
#endif

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <utility>

namespace fs = std::filesystem;

static std::string g_dbError;
const std::string& GetDatabaseError()
{
    return g_dbError;
}

// 与 lua 服务端 数据库/存档.lua 的 data/save.db 同构；单机沿用 data/game.db 这个文件名

// ===================== 服务端 数据库/角色.lua 的基本信息（外形 → 性别/种族）=====================
//  1~18：人/魔/仙，60~65：鬼（客户端创建时把 >=19 的选中值 +41 再发给服务端）
struct ShapeInfo { int shape; int sex; int race; const char* name; };
static const ShapeInfo kShapes[] = {
    { 1, 1, 1, "逍遥生" }, { 2, 1, 1, "剑侠客" }, { 3, 1, 1, "猛壮士" },
    { 4, 2, 1, "俏千金" }, { 5, 2, 1, "飞燕女" }, { 6, 2, 1, "英女侠" },
    { 7, 1, 2, "巨魔王" }, { 8, 1, 2, "夺命妖" }, { 9, 1, 2, "虎头怪" },
    { 10, 2, 2, "狐美人" }, { 11, 2, 2, "骨精灵" }, { 12, 2, 2, "小蛮妖" },
    { 13, 1, 3, "神天兵" }, { 14, 1, 3, "龙战将" }, { 15, 1, 3, "智圣仙" },
    { 16, 2, 3, "舞天姬" }, { 17, 2, 3, "精灵仙" }, { 18, 2, 3, "玄剑娥" },
    { 60, 1, 4, "猎魂引" }, { 61, 1, 4, "无涯子" }, { 62, 1, 4, "祭剑魂" },
    { 63, 2, 4, "夜溪灵" }, { 64, 2, 4, "幽梦影" }, { 65, 2, 4, "墨衣行" },
};

static const ShapeInfo* FindShape(int shape)
{
    for (const auto& s : kShapes)
        if (s.shape == shape) return &s;
    return nullptr;
}

// ===================== nanoid：lua 存档用 require('nanoid').generate（21 位 URL-safe）=====
static std::string NewNid()
{
    static const char kAlpha[] =
        "_-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static std::mt19937 rng((unsigned)std::time(nullptr) ^ (unsigned)0x9E3779B9u);
    std::uniform_int_distribution<int> d(0, (int)sizeof(kAlpha) - 2);
    std::string s;
    s.reserve(21);
    for (int i = 0; i < 21; ++i) s.push_back(kAlpha[d(rng)]);
    return s;
}

// ===================== lua 服务端同构库的表结构（建库时用）=====================
// 来源：lua 服务端 数据库/存档.lua + data/save.db 的 sqlite_master 原样导出，
// 这里只做"文件被删了自动重建"，不另立一套结构。
static const char* kSchema[] =
{
    "CREATE TABLE \"任务\" ( \"nid\" text NOT NULL, \"rid\" integer, \"名称\" text, \"获得时间\" integer, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"召唤\" ( \"nid\" text NOT NULL, \"rid\" integer, \"外形\" integer, \"原形\" integer, \"原名\" text, \"等级\" integer DEFAULT 0, \"获得时间\" integer, \"丢弃时间\" integer DEFAULT 0, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"坐骑\" ( \"nid\" text NOT NULL, \"rid\" INTEGER, \"名称\" TEXT, \"等级\" integer DEFAULT 0, \"几座\" integer DEFAULT 0, \"获得时间\" integer, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"好友\" ( \"nid\" text NOT NULL, \"rid\" INTEGER, \"fid\" INTEGER, \"名称\" TEXT, \"头像\" integer, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"宠物\" ( \"nid\" text NOT NULL, \"rid\" integer, \"外形\" integer DEFAULT 4001, \"名称\" text DEFAULT '', \"等级\" integer DEFAULT 0, \"耐力\" integer DEFAULT 0, \"最大耐力\" integer DEFAULT 0, \"经验\" integer DEFAULT 0, \"最大经验\" integer DEFAULT 0, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"帮派\" ( \"nid\" text NOT NULL, \"名称\" TEXT, \"帮主\" TEXT, \"等级\" integer DEFAULT 1, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"技能\" ( \"nid\" text NOT NULL, \"rid\" INTEGER, \"名称\" TEXT, \"熟练度\" integer, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"法宝\" ( \"nid\" text NOT NULL, \"rid\" INTEGER, \"名称\" TEXT, \"属性\" TEXT, \"等级\" integer DEFAULT 0, \"灵气\" integer DEFAULT 0, \"灵气上限\" integer DEFAULT 0, \"参战\" TEXT, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"物品\" ( \"nid\" text NOT NULL, \"rid\" integer, \"名称\" text, \"数量\" integer DEFAULT 1, \"获得时间\" integer DEFAULT 0, \"丢弃时间\" integer DEFAULT 0, \"位置\" integer, \"数据\" blob, PRIMARY KEY (\"nid\") );",
    "CREATE TABLE \"角色\" ( \"id\" integer NOT NULL PRIMARY KEY AUTOINCREMENT, \"uid\" integer NOT NULL, \"nid\" text NOT NULL, \"xid\" integer, \"创建时间\" integer NOT NULL, \"登录时间\" integer DEFAULT 0, \"登出时间\" integer DEFAULT 0, \"删除时间\" integer DEFAULT 0, \"登录地址\" text DEFAULT '', \"名称\" text NOT NULL, \"外形\" integer NOT NULL, \"原形\" integer, \"头像\" integer NOT NULL, \"等级\" integer DEFAULT 0, \"转生\" integer DEFAULT 0, \"飞升\" integer DEFAULT 0, \"性别\" integer DEFAULT 0, \"种族\" integer NOT NULL DEFAULT 0, \"声望\" integer DEFAULT 0, \"最大声望\" integer DEFAULT 0, \"战绩\" integer DEFAULT 0, \"最大战绩\" integer DEFAULT 0, \"杀人数\" integer DEFAULT 0, \"银子\" integer DEFAULT 0, \"存银\" integer DEFAULT 0, \"保险箱\" blob, \"数据\" blob );",
    "CREATE TABLE \"账户\" ( \"id\" integer PRIMARY KEY AUTOINCREMENT NOT NULL, \"IP\" text DEFAULT '', \"状态\" integer DEFAULT 0, \"时间\" integer NOT NULL, \"账号\" text NOT NULL DEFAULT '', \"密码\" text NOT NULL DEFAULT '', \"安全\" text NOT NULL DEFAULT '', \"QQ\" text NOT NULL DEFAULT '', \"体验\" text NOT NULL DEFAULT '', \"仙玉\" INTEGER DEFAULT 0 );",
};

// 库文件不存在时按上面的结构新建；失败就把半成品删掉，绝不留下坏库
static bool CreateDatabaseFile(const std::string& path, std::string& err)
{
    // 建父目录必须用 error_code 版本：整个工程是 -fno-exceptions，
    // 而 std::filesystem::create_directories 出错是抛异常 → 直接 terminate（真机闪退）。
    // plat::EnsureDirForFile 在 win32 / posix 两套实现里都是 error_code 版本。
    const std::string parent = std::filesystem::path(path).parent_path().string();
    if (!plat::EnsureDirForFile(path))
    {
        err = std::string("创建存档目录失败: ") + (parent.empty() ? std::string("(当前目录)") : parent);
#if defined(GDXY2_IOS)
        {
            char cwd[1024] = { 0 };
            if (!getcwd(cwd, sizeof(cwd))) cwd[0] = '\0';
            gdxy2_ios_log("[db] 建目录失败 path=%s parent=%s cwd=%s errno_dir=%s\n",
                          path.c_str(), parent.c_str(), cwd[0] ? cwd : "(?)",
                          plat::DirExists(parent) ? "目录已存在" : "目录不存在");
        }
#endif
        return false;
    }

    SQLiteDB db;
    if (!db.Open(path.c_str()))
    {
        err = std::string("新建 ") + path + " 失败: " + db.LastError();
        return false;
    }

    // PRAGMA encoding 必须在建表之前设，之后改不动
    db.Execute("PRAGMA encoding = 'UTF-8'");

    for (const char* sql : kSchema)
    {
        if (!db.Execute(sql))
        {
            err = std::string("建表失败: ") + sql + "\n" + db.LastError();
            db.Close();
            {
                std::error_code ec;   // 不抛异常版删除，失败就算了
                std::filesystem::remove(path, ec);
            }
            return false;
        }
    }

    db.Close();
    return true;
}

// ===================== 连接 + 校验（文件不存在则自动建库）=========================
bool InitGameDatabase()
{
    g_dbError.clear();

    std::error_code ec_exists;
    const bool dbExists = fs::exists(ResDbPath(), ec_exists);   // 不抛异常版
    if (!dbExists)
    {
        std::string err;
        if (!CreateDatabaseFile(ResDbPath(), err))
        {
            g_dbError = err;
            return false;
        }
        Log("[DB] 未找到 %s，已按 lua 结构自动建库（空库，0 角色）\n", ResDbPath().c_str());
    }

    // ---- 存档完整性门禁（方案 B：整库逻辑摘要 + 旁签）----------------------
    // 任何对 db 内容的改动（改字段/加物品/删行/换档）都会让签名对不上；
    // 校验失败直接拒绝进入游戏，并在 main 里弹出「存档数据已被外部修改」。
    {
        std::string guardErr;
        if (!ArchiveGuard::VerifyBeforeLoad(ResDbPath(), guardErr))
        {
            g_dbError = guardErr;
            return false;
        }
    }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_dbError = std::string("打开 ") + ResDbPath() + " 失败: " + db.LastError();
        return false;
    }

    // 角色表必须在，且关键列齐全（表结构 = lua 那份，不许在这边另建一套）
    SQLiteDB::Rows cols;
    if (!db.Query("PRAGMA table_info(\"角色\")", cols) || cols.empty())
    {
        g_dbError = std::string("数据库里没有「角色」表，或读取表结构失败: ") + db.LastError();
        db.Close();
        return false;
    }
    std::vector<std::string> have;
    for (const auto& r : cols)
    {
        auto it = r.find("name");
        if (it != r.end()) have.push_back(SQLiteDB::ToString(it->second));
    }
    const char* need[] = { "id", "uid", "nid", "创建时间", "名称", "外形", "头像",
                           "性别", "种族", "等级", "转生", "数据" };
    std::string missing;
    for (const char* k : need)
    {
        if (std::find(have.begin(), have.end(), std::string(k)) == have.end())
            missing += std::string(" ") + k;
    }
    if (!missing.empty())
    {
        g_dbError = "「角色」表缺列:" + missing + "\n这个库不是 lua 存档库的结构。";
        db.Close();
        return false;
    }

    db.Close();

    // ---- 数值保险箱（方案 C：敏感列 AES-GCM 加密影子）--------------------
    // 银子/等级/声望…的权威值在 角色.保险箱 密文里；明文列被外部改过就回写覆盖。
    // 密文解不开（被改 / 密钥丢失）同样拒绝进游戏。
    {
        std::string vaultErr;
        if (!SecretVault::Init(ResDbPath(), vaultErr))
        {
            Log("[SECURITY] 数值保险箱初始化失败: %s\n", vaultErr.c_str());
            g_dbError = vaultErr;
            return false;
        }
        if (!SecretVault::Restore(ResDbPath(), ArchiveGuard::LastLoadWasRecovery(), vaultErr))
        {
            Log("[SECURITY] 数值保险箱校验失败: %s\n", vaultErr.c_str());
            g_dbError = vaultErr;
            return false;
        }
    }
    return true;
}

// ===================== 角色列表 =====================
bool ListRoles(std::vector<RoleBrief>& out, int limit)
{
    out.clear();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
        return false;

    SQLiteDB::Params params;
    params.push_back((long long)limit);
    SQLiteDB::Rows rows;
    std::string sql =
        "SELECT id,nid,名称,外形,头像,等级,转生,性别,种族,创建时间 "
        "FROM \"角色\" ORDER BY id LIMIT ?";
    if (!db.Query(sql, params, rows))
    {
        g_dbError = db.LastError();
        db.Close();
        return false;
    }
    for (const auto& r : rows)
    {
        RoleBrief b;
        auto get = [&](const char* k, long long def) -> long long {
            auto it = r.find(k);
            return it == r.end() ? def : SQLiteDB::ToInt64(it->second);
        };
        b.id       = get("id", 0);
        b.shape    = (int)get("外形", 0);
        b.icon     = (int)get("头像", 0);
        b.level    = (int)get("等级", 0);
        b.reincarn = (int)get("转生", 0);
        b.sex      = (int)get("性别", 0);
        b.race     = (int)get("种族", 0);
        b.created  = get("创建时间", 0);
        auto itNid = r.find("nid");
        if (itNid != r.end()) b.nid = SQLiteDB::ToString(itNid->second);
        auto itNm = r.find("名称");
        if (itNm != r.end()) b.name = SQLiteDB::ToString(itNm->second);   // UTF-8
        out.push_back(std::move(b));
    }
    db.Close();
    return true;
}

bool RoleNameExists(const std::string& utf8Name)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
        return false;
    SQLiteDB::Params params;
    params.push_back(utf8Name);
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT count(*) AS cnt FROM \"角色\" WHERE 名称 = ?", params, row, found) || !found)
    {
        db.Close();
        return false;
    }
    auto it = row.find("cnt");
    long long n = (it == row.end()) ? 0 : SQLiteDB::ToInt64(it->second);
    db.Close();
    return n > 0;
}

// lua 对象:改名(r)：角色.名称 落库，同时更新内存行
bool RoleRename(long long roleId, const std::string& utf8Name, std::string* err)
{
    if (roleId <= 0 || utf8Name.empty())
    {
        if (err) *err = "名字不能为空";
        return false;
    }
    if (RoleNameExists(utf8Name))
    {
        if (err) *err = "名称已存在";
        return false;
    }
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打开失败";
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(utf8Name);
    p.push_back(roleId);
    const bool ok = db.Execute("UPDATE \"角色\" SET \"名称\" = ? WHERE \"id\" = ?", p);
    db.Close();
    if (!ok)
    {
        if (err) *err = "改名失败";
        return false;
    }
    return true;
}

// ===================== 建角色（照 lua 存档.角色创建 的写法）=====================
long long CreateRole(const std::string& utf8Name, int shape, std::string& err)
{
    err.clear();
    if (utf8Name.empty())
    {
        err = "名字太短啦！";
        return 0;
    }
    const ShapeInfo* si = FindShape(shape);
    if (!si)
    {
        err = "请选择一个角色！";
        return 0;
    }
    if (RoleNameExists(utf8Name))
    {
        err = "名称已存在";
        return 0;
    }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        err = "数据库打不开: " + db.LastError();
        return 0;
    }

    // lua: select count(*) from 角色 where uid = ? ; >= 6 拒绝
    {
        SQLiteDB::Params p;
        p.push_back((long long)1);
        SQLiteDB::Row row;
        bool found = false;
        if (!db.QueryOne("SELECT count(*) AS cnt FROM \"角色\" WHERE uid = ?", p, row, found) || !found)
        {
            err = "数据库错误";
            db.Close();
            return 0;
        }
        auto it = row.find("cnt");
        if (it != row.end() && SQLiteDB::ToInt64(it->second) >= 6)
        {
            err = "无法创建更多的角色";
            db.Close();
            return 0;
        }
    }

    SQLiteDB::Params params;
    params.push_back((long long)1);                    // uid（单机固定 1）
    params.push_back(NewNid());                        // nid
    params.push_back((long long)std::time(nullptr));   // 创建时间
    params.push_back(utf8Name);                        // 名称（UTF-8，与 lua 一致）
    params.push_back((long long)shape);                // 外形
    params.push_back((long long)si->sex);              // 性别
    params.push_back((long long)si->race);             // 种族
    params.push_back((long long)shape);                // 头像（服务端就是拿外形当头像 id）

    std::string sql =
        "INSERT INTO \"角色\"(uid,nid,创建时间,名称,外形,性别,种族,头像) "
        "VALUES(?,?,?,?,?,?,?,?)";
    if (!db.Execute(sql, params))
    {
        err = std::string("写入角色失败: ") + db.LastError();
        db.Close();
        return 0;
    }
    long long id = (long long)db.LastInsertId();

    // 原形跟上外形（现有存档行都是这样）
    if (id > 0)
    {
        SQLiteDB::Params p2;
        p2.push_back((long long)shape);
        p2.push_back((long long)id);
        db.Execute("UPDATE \"角色\" SET 原形 = ? WHERE id = ?", p2);
    }
    db.Close();

    // 新号初始属性（对齐 lua 服务端）：
    //   lua 建号只写 8 列，数据 blob 为空 → 首次登录按 数据库/存档属性_角色.lua 的默认值
    //   取 等级0/根骨0……，属性窗口全是 0。这里按 lua 的「人物初始态」补一份数据 blob：
    //   等级=1；根骨=灵性=力量=敏捷=等级；潜力=等级*4（角色/属性.lua 洗点公式）；
    //   气血/魔法/攻击/速度 走 角色/算法.lua「基础属性计算」的种族系数（人/魔/仙/鬼各不相同）。
    if (id > 0)
    {
        LuaValue data = LuaValue::Tab();
        // lua 数据库\存档属性_角色.lua：称谓列表 / 帮派数据 的默认结构
        LuaValue gangDefault = LuaValue::Tab();
        LuaValue guardDefault = LuaValue::Tab();
        guardDefault.Set("主守护", LuaValue::Num(0));
        guardDefault.Set("副守护", LuaValue::Num(0));
        gangDefault.Set("帮派成就", LuaValue::Num(0));
        gangDefault.Set("帮派贡献", LuaValue::Num(0));
        gangDefault.Set("守护神", std::move(guardDefault));
        LuaValue titleList = LuaValue::Arr();
        const long long lv = 1;
        const long long gen = lv;                     // 四项基础点 = 等级（lua 洗点后的基线）
        const long long pot = lv * 4;                 // 可分配点数
        const double e = (100.0 - (double)lv) / 5.0;  // lua: (100 - 等级)/5

        double hp = 0, mp = 0, atk = 0, spd = 0;
        switch (si->race)
        {
        case 1:  // 人
            hp  = (lv + e) * (double)gen * 1.2 + 360;
            mp  = (lv + e) * (double)gen * 1.0 + 300;
            atk = (lv + e) * (double)gen * 0.95 / 5 + 70;
            spd = (10 + (double)gen) * 0.8;
            break;
        case 2:  // 魔
            hp  = (lv + e) * (double)gen * 1.1 + 330;
            mp  = (lv + e) * (double)gen * 0.6 + 210;
            atk = (lv + e) * (double)gen * 1.3 / 5 + 80;
            spd = (10 + (double)gen) * 1.0;
            break;
        case 3:  // 仙
            hp  = (lv + e) * (double)gen * 1.0 + 300;
            mp  = (lv + e) * (double)gen * 1.4 + 390;
            atk = (lv + e) * (double)gen * 0.7 / 5 + 70;
            spd = (10 + (double)gen) * 1.0;
            break;
        default: // 鬼
            hp  = (lv + e) * (double)gen * 1.25 + 270;
            mp  = (lv + e) * (double)gen * 1.05 + 350;
            atk = (lv + e) * (double)gen * 0.95 / 5 + 80;
            spd = (10 + (double)gen) * 0.85;
            break;
        }
        const long long hpMax = (long long)hp;   // lua 用 math.floor
        const long long mpMax = (long long)mp;
        const long long atkF  = (long long)atk;
        const long long spdF  = (long long)spd;

        data.Set("等级",    LuaValue::Num(lv))
            .Set("转生",    LuaValue::Num(0))
            .Set("经验",    LuaValue::Num(0))
            .Set("最大经验",LuaValue::Num(562))       // 经验库.人物经验库[1][等级1+1]
            .Set("根骨",    LuaValue::Num(gen))
            .Set("灵性",    LuaValue::Num(gen))
            .Set("力量",    LuaValue::Num(gen))
            .Set("敏捷",    LuaValue::Num(gen))
            .Set("潜力",    LuaValue::Num(pot))
            .Set("气血",    LuaValue::Num(hpMax))
            .Set("最大气血",LuaValue::Num(hpMax))
            .Set("魔法",    LuaValue::Num(mpMax))
            .Set("最大魔法",LuaValue::Num(mpMax))
            .Set("攻击",    LuaValue::Num(atkF))
            .Set("速度",    LuaValue::Num(spdF))
            .Set("外形",    LuaValue::Num(shape))
            .Set("原形",    LuaValue::Num(shape))
            .Set("头像",    LuaValue::Num(shape))
            .Set("性别",    LuaValue::Num(si->sex))
            .Set("种族",    LuaValue::Num(si->race))
            .Set("称谓",    LuaValue::Str(""))
            .Set("帮派",    LuaValue::Str(""))
            .Set("称谓列表", std::move(titleList))
            .Set("帮派数据", std::move(gangDefault))
            .Set("声望",    LuaValue::Num(0))
            .Set("最大声望",LuaValue::Num(0))
            .Set("战绩",    LuaValue::Num(0))
            .Set("最大战绩",LuaValue::Num(0))
            // 存档属性_角色.lua 的 blob 默认字段：银子/存银/师贡 都默认 0。
            // 银子、存银 以「角色」表独立列 为准，这里同时写进 blob 只是补齐 lua 口径，
            // 避免客户端按 key 读取时命中“不存在字段”（例：道具窗 师贡）。
            .Set("银子",    LuaValue::Num(0))
            .Set("存银",    LuaValue::Num(0))
            .Set("师贡",    LuaValue::Num(0));
        // 地图/x/y 不写：lua 默认出生点 1208 在本工程的素材里没有（assets 只有 1003/1410/1464），
        // 留空让 main.cpp 的 ApplyRoleSpawn 走默认地图 g_startMapFile(1410.map) 与 HERO_SPAWN(22,36)

        if (!SaveRoleData(id, data))
            Log("[ROLE] 初始属性写入失败: %s\n", GetDatabaseError().c_str());
        else
            Log("[ROLE] 建号 %s 外形=%d 种族=%d 性别=%d | 1级 根骨/灵性/力量/敏捷=%lld 潜力=%lld 气血=%lld 魔法=%lld 攻击=%lld 速度=%lld\n",
                utf8Name.c_str(), shape, si->race, si->sex, gen, pot, hpMax, mpMax, atkF, spdF);

        // 列表页读的是 角色.等级 这一列（lua 角色列表 select ... 等级）
        SQLiteDB db2;
        if (db2.Open(ResDbPath().c_str()))
        {
            SQLiteDB::Params p3;
            p3.push_back((long long)lv);
            p3.push_back((long long)id);
            db2.Execute("UPDATE \"角色\" SET 等级 = ? WHERE id = ?", p3);
            db2.Close();
        }
    }
    return id;
}

// ===================== 读档（按 id）=====================
bool LoadRole(long long roleId, RoleInfo& role)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
        return false;

    SQLiteDB::Params params;
    params.push_back((long long)roleId);
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT * FROM \"角色\" WHERE id = ?", params, row, found) || !found)
    {
        db.Close();
        return false;
    }
    role.row = std::move(row);

    // 数据 blob 可能还是 NULL（刚建的角色还没进过游戏）→ 留空表
    auto it = role.row.find("数据");
    if (it != role.row.end() && !SQLiteDB::IsNull(it->second))
    {
        auto blob = SQLiteDB::ToBlob(it->second);
        if (!blob.empty())
            role.data = LuaValue::Unpack(blob);
    }
    db.Close();
    return true;
}

// ===================== 随机名字（读客户端 lua 的随机名称.lua）=====================
namespace {

struct NamePools
{
    std::vector<std::string> family;   // 姓库
    std::vector<std::string> single;        // 单字
    std::vector<std::string> dual;          // 双字
    bool loaded = false;
};

void ExtractQuoted(const std::string& line, std::vector<std::string>& out)
{
    size_t p = 0;
    while ((p = line.find('\'', p)) != std::string::npos)
    {
        size_t e = line.find('\'', p + 1);
        if (e == std::string::npos) break;
        if (e > p + 1) out.push_back(line.substr(p + 1, e - p - 1));
        p = e + 1;
    }
}

NamePools& Pools()
{
    static NamePools p;
    if (p.loaded) return p;
    p.loaded = true;

    const std::vector<std::string> candidates = {
        "lua/lua-Client/界面/登录/随机名称.lua",
        "D:/c++/gdxy2/lua/lua-Client/界面/登录/随机名称.lua",
    };
    std::ifstream in;
    for (const auto& c : candidates)
    {
        in.open(c, std::ios::binary);
        if (in) break;
    }
    if (!in)
    {
        // 兜底小表（读不到 lua 时也不至于没名字）
        p.family = { "赵", "钱", "孙", "李", "周", "吴", "郑", "王", "冯", "陈" };
        p.single = { "涛", "伟", "芳", "杰", "娜", "磊", "静", "强", "敏", "军" };
        p.dual   = { "子轩", "雨泽", "思远", "嘉怡", "梓涵", "俊杰", "若曦", "天磊" };
        return p;
    }

    int section = 0;   // 1 姓库 2 单字 3 双字
    std::string line;
    while (std::getline(in, line))
    {
        if (line.find("local 姓库") != std::string::npos) { section = 1; continue; }
        if (line.find("local 单字") != std::string::npos) { section = 2; continue; }
        if (line.find("local 双字") != std::string::npos) { section = 3; continue; }
        if (line.find('}') != std::string::npos && line.find('\'') == std::string::npos) { section = 0; continue; }
        if (section == 1)      ExtractQuoted(line, p.family);
        else if (section == 2) ExtractQuoted(line, p.single);
        else if (section == 3) ExtractQuoted(line, p.dual);
    }
    if (p.family.empty()) p.family.push_back("赵");
    if (p.single.empty()) p.single.push_back("涛");
    return p;
}

} // namespace

std::string RandomRoleName()
{
    NamePools& p = Pools();
    static std::mt19937 rng((unsigned)std::time(nullptr) ^ 0x51ED270Bu);
    auto pick = [&](const std::vector<std::string>& v) -> const std::string& {
        std::uniform_int_distribution<size_t> d(0, v.size() - 1);
        return v[d(rng)];
    };
    std::uniform_int_distribution<int> pct(1, 100);

    std::string name = pick(p.family);
    int r = pct(rng);
    if (r <= 30)                          name += pick(p.dual);                    // 双字
    else if (r <= 60)                     name += pick(p.single);                  // 单字
    else                                  name += pick(p.single) + pick(p.single);// 两个单字
    return name;
}

// ===================== 存档 =====================
bool SaveRoleField(long long roleId,const std::string& fieldName,const SQLiteDB::Value& value)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
        return false;

    std::string sql = "UPDATE \"角色\" SET \"" + fieldName + "\"=? WHERE id=?";

    SQLiteDB::Params params;
    params.push_back(value);
    params.push_back((int64_t)roleId);
    bool ok = db.Execute(sql, params);
    db.Close();
    return ok;
}

bool SaveRoleData(long long roleId,const LuaValue& data)
{
    const auto saveT0 = std::chrono::steady_clock::now();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_dbError = db.LastError();
        return false;
    }
    mp::Packer p;
    data.PackTo(p);
    SQLiteDB::Blob blob(p.buf.begin(),p.buf.end());
    SQLiteDB::Params params;
    params.push_back(blob);
    params.push_back(static_cast<int64_t>(roleId));
    std::string sql = "UPDATE \"角色\" SET 数据 = ? WHERE id = ?";
    if (!db.Execute(sql, params))
    {
        g_dbError = db.LastError();
        db.Close();
        return false;
    }
    db.Close();
    if (getenv("GDXY2_DBLOG"))
    {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - saveT0).count();
        Log("[DB] SaveRoleData id=%lld blob=%zu %lldms\n",
            roleId, p.buf.size(), (long long)ms);
    }
    return true;
}
