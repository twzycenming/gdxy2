// ============================================================================
//  QuestCatalog.inc -- 任务目录（运行时装配）
//  原 .inc 静态表已加密为 data/tables/QuestCatalog.dat（tools/inc加密 生成）
//  字段：nid, 名称, 类型, 别名, 是否可取消, 是否BUFF, 是否隐藏, 详情, 脚本
// ============================================================================

static std::vector<QuestDef> BuildQuestDefs()
{
    std::vector<QuestDef> v;
    GameData::Rows t("QuestCatalog", "kQuestDefs");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        QuestDef d;
        d.nid       = r[0].I();
        d.name      = r[1].S();
        d.type      = r[2].S();
        d.alias     = r[3].S();
        d.canCancel = r[4].B(true);
        d.isBuff    = r[5].B(false);
        d.isHidden  = r[6].B(false);
        d.detail    = r[7].S();
        d.script    = r[8].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<QuestDef> kQuestDefs = BuildQuestDefs();
static const int kQuestDefCount = (int)kQuestDefs.size();
