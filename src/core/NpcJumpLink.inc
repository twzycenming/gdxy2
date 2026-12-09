// ============================================================================
//  NpcJumpLink.inc -- NPC 型地图跳转（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcJumpLink.dat（tools/inc加密 生成）
//  字段：{ 源图, NPC格x, NPC格y, 目标图, "脚本", "菜单flag", 落点x, 落点y, 外形, "NPC名" }
// ============================================================================

static std::vector<NpcJumpLinkEntry> BuildNpcJumpLinks()
{
    std::vector<NpcJumpLinkEntry> v;
    GameData::Rows t("NpcJumpLink", "kNpcJumpLinks");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        NpcJumpLinkEntry d;
        d.mid    = r[0].I();
        d.npcX   = r[1].I();
        d.npcY   = r[2].I();
        d.tid    = r[3].I();
        d.script = r[4].S();
        d.flag   = r[5].S();
        d.fallX  = r[6].I();
        d.fallY  = r[7].I();
        d.shape  = r[8].I();
        d.name   = r[9].S();
        // 同 MapJumpData：lua 用 101xxx 长号，客户端是短号场景文件，装配时折成短号，
        // 否则 NpcJumpLink::Find(mid=1300, ...) 永远匹配不上。
        if (d.mid >= 100000 && d.mid < 110000) d.mid -= 100000;
        if (d.tid >= 100000 && d.tid < 110000) d.tid -= 100000;
        v.push_back(d);
    }
    return v;
}

static const std::vector<NpcJumpLinkEntry> kNpcJumpLinks = BuildNpcJumpLinks();
static const int kNpcJumpLinkCount = (int)kNpcJumpLinks.size();
