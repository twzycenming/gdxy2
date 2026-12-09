// ============================================================================
//  NpcDialogData.inc -- NPC 对话文本表（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcDialogData.dat（tools/inc加密 生成）
//  字段： { 脚本路径, 选项flag(""=初始对话), 台词 }
// ============================================================================

static std::vector<NpcDialogRecord> BuildNpcDialogRows()
{
    std::vector<NpcDialogRecord> v;
    GameData::Rows t("NpcDialogData", "kNpcDialogRows");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        NpcDialogRecord d;
        d.script = r[0].S();
        d.opt    = r[1].S();
        d.text   = r[2].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<NpcDialogRecord> kNpcDialogRows = BuildNpcDialogRows();
static const int kNpcDialogRowCount = (int)kNpcDialogRows.size();
