// ============================================================================
//  NpcDialogVariant.inc -- NPC 按任务进度分支的台词（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcDialogVariant.dat（tools/inc加密 生成）
//  字段： { 脚本路径, 任务名, 进度, 台词 }
// ============================================================================

static std::vector<NpcDialogVariantRecord> BuildNpcDialogVariantRows()
{
    std::vector<NpcDialogVariantRecord> v;
    GameData::Rows t("NpcDialogVariant", "kNpcDialogVariantRows");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        NpcDialogVariantRecord d;
        d.script   = r[0].S();
        d.quest    = r[1].S();
        d.progress = r[2].I();
        d.text     = r[3].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<NpcDialogVariantRecord> kNpcDialogVariantRows = BuildNpcDialogVariantRows();
static const int kNpcDialogVariantRowCount = (int)kNpcDialogVariantRows.size();
