// ============================================================================
//  NpcMenuAction.inc -- NPC 菜单动作表（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcMenuAction.dat（tools/inc加密 生成）
//  字段： { 脚本路径, 选项flag, 目标地图, 落点px, 落点py, 任务名,
//           任务初进度, 任务台词模板, 窗口类型, 窗口参数 }
// ============================================================================

static std::vector<NpcMenuActionRecord> BuildNpcMenuActionRows()
{
    std::vector<NpcMenuActionRecord> v;
    GameData::Rows t("NpcMenuAction", "kNpcMenuActionRows");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        NpcMenuActionRecord d;
        d.script        = r[0].S();
        d.flag          = r[1].S();
        d.mapId         = r[2].I();
        d.px            = r[3].I();
        d.py            = r[4].I();
        d.questName     = r[5].S();
        d.questProgress = r[6].I();
        d.questText     = r[7].S();
        d.openType      = r[8].I();
        d.openArg       = r[9].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<NpcMenuActionRecord> kNpcMenuActionRows = BuildNpcMenuActionRows();
static const int kNpcMenuActionRowCount = (int)kNpcMenuActionRows.size();
