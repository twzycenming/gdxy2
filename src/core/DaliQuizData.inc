// ============================================================================
//  DaliQuizData.inc -- 大理寺题库（运行时装配）
//  原 .inc 静态表已加密为 data/tables/DaliQuizData.dat（tools/inc加密 生成）
//  字段： { 题目, { 选项1, 选项2, 选项3, 选项4 } }；答案 = 选项4
// ============================================================================

static std::vector<DaliQuizItem> BuildDaliQuizItems()
{
    std::vector<DaliQuizItem> v;
    GameData::Rows t("DaliQuizData", "kDaliQuizItems");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        DaliQuizItem d;
        d.q = r[0].S();
        const GameData::Node& o = r[1];
        for (int k = 0; k < 4; ++k)
            d.opt[k] = (k < o.Size()) ? o[k].S() : "";
        v.push_back(d);
    }
    return v;
}

static const std::vector<DaliQuizItem> kDaliQuizItems = BuildDaliQuizItems();
static const int kDaliQuizItemCount = (int)kDaliQuizItems.size();
