// ============================================================================
//  EquipTable.inc -- 神兵库（运行时装配）
//  原 .inc 静态表已加密为 data/tables/EquipTable.dat（tools/inc加密 生成）
//  结构：kV_n = 某把神兵的一组词条变体；kEquip_n = 神兵本身；kEquipTable = 指针表
//  注意：EquipDef::variants 指向函数内 static 容器，容器只分配一次，地址稳定。
// ============================================================================

static EquipVariant BuildEquipVariant(const GameData::Node& r)
{
    EquipVariant v;
    v.race      = r[0].S();
    v.roles     = r[1].S();
    v.reqKey    = r[2].S();
    v.reqValue  = r[3].I();
    v.attrCount = r[4].I();
    const GameData::Node& a = r[5];
    for (int i = 0; i < 6; ++i)
    {
        if (i < a.Size())
        {
            v.attrs[i].type  = a[i][0].S();
            v.attrs[i].value = a[i][1].I();
        }
        else
        {
            v.attrs[i].type  = "";
            v.attrs[i].value = 0;
        }
    }
    return v;
}

static int ParseEquipIndex(const char* ref, int fallback)
{
    static const char kPrefix[] = "kEquip_";
    if (!ref) return fallback;
    for (int p = 0; p < 7; ++p)
        if (ref[p] != kPrefix[p]) return fallback;
    int n = 0;
    for (int p = 7; ref[p]; ++p)
    {
        if (ref[p] < '0' || ref[p] > '9') break;
        n = n * 10 + (ref[p] - '0');
    }
    return n;
}

static std::vector<const EquipDef*> BuildEquipTable()
{
    static std::vector<std::vector<EquipVariant> > varStore;   // 24 组词条，元素地址稳定
    static std::vector<EquipDef>                   defStore;   // 24 个神兵定义

    varStore.clear();
    varStore.resize(24);
    defStore.clear();
    defStore.resize(24);

    for (int i = 0; i < 24; ++i)
    {
        const std::string vn = "kV_" + std::to_string(i);
        GameData::Rows vr("EquipTable", vn.c_str());
        varStore[i].reserve(vr.Size());
        for (int k = 0; k < vr.Size(); ++k)
            varStore[i].push_back(BuildEquipVariant(vr[k]));
    }

    std::vector<const EquipDef*> table;
    GameData::Rows tr("EquipTable", "kEquipTable");
    table.reserve(tr.Size());
    for (int i = 0; i < tr.Size(); ++i)
    {
        int idx = ParseEquipIndex(tr[i].S(""), i);
        if (idx < 0 || idx >= 24) idx = i;
        const std::string dn = "kEquip_" + std::to_string(idx);
        GameData::Rows dr("EquipTable", dn.c_str());
        defStore[idx].name         = dr.Size() > 0 ? dr[0].S() : "";
        defStore[idx].variantCount = dr.Size() > 2 ? dr[2].I() : (int)varStore[idx].size();
        if (defStore[idx].variantCount <= 0)
            defStore[idx].variantCount = (int)varStore[idx].size();
        defStore[idx].variants     = varStore[idx].data();
        table.push_back(&defStore[idx]);
    }
    return table;
}

static const std::vector<const EquipDef*> kEquipTable = BuildEquipTable();
static const int kEquipTableCount = (int)kEquipTable.size();
