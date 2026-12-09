// ============================================================================
//  NpcWarBattle.inc -- lua scripts/war/*.lua 的静态 _怪物 表（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcWarBattle.dat（tools/inc加密 生成）
//  12 张 Mon 表 + kNpcWarTpls（Tpl::mons 指向下面的 static 容器，地址稳定）
// ============================================================================

static const char* const kWarMonNames[12] = {
    "kWarFire", "kWarWater", "kWarFang", "kWarQin", "kWarCheng", "kWarHu",
    "kWarZhuanGui", "kWarZhangSun", "kWarLongWang", "kWarLiJing",
    "kWarBaiHu", "kWarKuiMulang"
};

static bool WarSameName(const char* a, const char* b)
{
    if (!a || !b) return false;
    int i = 0;
    while (a[i] && b[i]) { if (a[i] != b[i]) return false; ++i; }
    return a[i] == 0 && b[i] == 0;
}

static std::vector<Mon> BuildWarMons(const char* table)
{
    std::vector<Mon> v;
    GameData::Rows t("NpcWarBattle", table);
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        Mon m;
        m.name       = r[0].S();
        m.shape      = r[1].I();
        m.hp0        = r[2].I();
        m.hp0Max     = r[3].I();
        m.mp0        = r[4].I();
        m.atk0       = r[5].I();
        m.spd0       = r[6].I();
        m.spd0Max    = r[7].I();
        m.grow       = (float)r[8].D();
        m.cast       = r[9].I();
        m.prof       = r[10].I();
        m.skills     = r[11].S();
        m.diff       = r[12].S();
        m.level      = r[13].I();
        m.raw        = r[14].B();
        m.skillSpec  = r[15].S();
        m.resistSpec = r[16].S();
        v.push_back(m);
    }
    return v;
}

static std::vector<std::vector<Mon> > BuildWarMonStore()
{
    std::vector<std::vector<Mon> > v;
    for (int i = 0; i < 12; ++i)
        v.push_back(BuildWarMons(kWarMonNames[i]));
    return v;
}

// 先建 Mon 表（12 组），再让 Tpl 指向它
static const std::vector<std::vector<Mon> > kWarMonStore = BuildWarMonStore();

static std::vector<Tpl> BuildNpcWarTpls()
{
    std::vector<Tpl> v;
    GameData::Rows t("NpcWarBattle", "kNpcWarTpls");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        Tpl p;
        p.script     = r[0].S();
        p.count      = r[1].I();
        p.diff       = r[2].S();
        p.spell      = r[3].S();
        p.spellProf  = r[4].I();
        p.levelPlus  = r[5].I();
        p.fixedLevel = r[6].I();
        p.kind       = KMon;

        int mi = -1;
        for (int k = 0; k < 12; ++k)
            if (WarSameName(r[8].S(""), kWarMonNames[k])) { mi = k; break; }
        if (mi < 0 || mi >= (int)kWarMonStore.size()) mi = i;
        if (mi < 0 || mi >= (int)kWarMonStore.size()) mi = 0;

        p.mons     = kWarMonStore[mi].data();
        p.levelMin = r[9].I();
        v.push_back(p);
    }
    return v;
}

static const std::vector<Tpl> kNpcWarTpls = BuildNpcWarTpls();
static const int kNpcWarTplCount = (int)kNpcWarTpls.size();
