#include "core/QuestNpc.hpp"

#include "core/DaliQuiz.hpp"
#include "core/LuaValue.hpp"
#include "core/QuestCatalog.h"
#include "core/QuestStore.hpp"
#include "utils.hpp"

#include <ctime>

namespace
{

long long Now() { return (long long)std::time(nullptr); }

const LuaValue* Field(const LuaValue& d, const char* k)
{
    if (d.type != LuaValue::Type::Table || !d.tab) return nullptr;
    auto it = d.tab->find(std::string(k));
    return it == d.tab->end() ? nullptr : &it->second;
}

long long NumOf(const LuaValue& d, const char* k, long long def = 0)
{
    const LuaValue* v = Field(d, k);
    return (v && v->type == LuaValue::Type::Number) ? v->num : def;
}

std::string StrOf(const LuaValue& d, const char* k)
{
    const LuaValue* v = Field(d, k);
    return (v && v->type == LuaValue::Type::String) ? v->str : std::string();
}

bool SaveData(long long roleId, const std::string& quest, LuaValue& d)
{
    return QuestStore::WriteData(roleId, quest, d);
}

// lua 日常_情花任务.lua: local _地图 = { 1208, 1001 }
const int kFlowerMaps[] = { 1208, 1001 };

// ---- 五环任务（lua 日常_五环任务.lua）：9 段链 ----
//   每段一只 NPC：名称/地图/外形；第 7 段是写死的坐标 长安城东(170,212)
struct HuanStep { const char* name; int mapId; int shape; int gx; int gy; bool battle; };
const HuanStep kHuanSteps[] = {
    { "精灵仙的替身",        1005, 17,   0,   0, false },   // 大雁塔二层，要一件装备
    { "逍遥生的替身",        1110, 1,    0,   0, false },   // 大唐境内
    { "PK狂",                1110, 45,   0,   0, true  },   // 大唐境内 战斗
    { "虎头怪的替身",        1173, 9,    0,   0, false },   // 大唐边境
    { "惯骗",                1173, 43,   0,   0, true  },   // 大唐边境 战斗
    { "祭剑魂的替身",        1193, 62,   0,   0, false },   // 长安城东
    { "食婴鬼手下的手下",    1193, 2017, 170, 212, true },  // 长安城东 固定点 战斗
    { "舞天姬的替身",        1116, 16,   0,   0, false },   // 龙宫
    { "盗号贼",              1116, 44,   0,   0, true  },   // 龙宫 战斗
};
const int kHuanStepCount = (int)(sizeof(kHuanSteps) / sizeof(kHuanSteps[0]));

// lua 对话 表（原文）：第一个选项是推进项，第二个是"不推进"
struct HuanTalk { const char* body; const char* yes; const char* no; };
const HuanTalk kHuanTalk[] = {
    { "我在这里练级,打了好久都打不过夜叉和猪怪#54你有没有装备送我一件嘛#17",
      "刚好我这里有,送你啦", "等我找到你要的东西再来找你" },
    { "我被人吃香点了#52我正在路上跑着的时候突然有人点了我,以下我就到小白那里去了#52我都没惹人#52那人就在附近,技能不能帮我出这口恶气#55",
      "我帮你出气", "我可不敢,万一再点了我呢" },
    { "你就是欺负新人的家伙吧#55跟你没什么好说的,咱们刀下说话#4",
      "看刀", "路过" },
    { "我被人骗了,有人骗走了我20万两银子,那可是我所有的钱呀#52大侠以后你一定要小心这种人啊！",
      "实在可恶,我去帮你讨个说法", "我会小心的" },
    { "听说你骗走了虎头怪的钱？你可真行啊，20万银子都能看得上。",
      "替天行道", "准备准备" },
    { "大侠我想过称#17但是杀不过，死了好几次#15你能不能帮我杀了食婴鬼手下的手下啊！",
      "小事一桩", "我也不是对手" },
    { "食婴鬼手下的手下,应该是食婴鬼的孙子辈吧....",
      "打这孙子", "准备准备" },
    { "我的号给人洗了#52那人正在世界上喊卖我的装备和石头,你能不能帮我把东西要回来？大侠你一定要小心那些盗号贼，最好绑上将军令啊！",
      "我去帮你教训他", "我的号非常安全" },
    { "你身上果然有很多来历不明的东西，看我今天怎么收拾你",
      "教他做人", "准备准备" },
};

// lua _装备库：第 1 段要交的装备（随机一件）
const char* kHuanGears[] = { "书生巾", "玉钗", "夜魔披风", "丝绸长裙", "水晶珠链", "神行靴" };
// lua 完成 里给的 30 个随机双加药
const char* kHuanFinishItems[] = { "千年熊胆", "玫瑰仙叶", "仙鹿茸", "修罗玉", "海蓝石", "夜叉石" };


// ---- 大理寺答题：出题并写进任务数据（lua 生成台词 的 self.tm/self.答案/self.计时）----
void WriteQuestion(LuaValue& d, const DaliQuiz::Question& qn, unsigned seed)
{
    d.Set("题目", LuaValue::Num(qn.index));
    d.Set("种子", LuaValue::Num((long long)seed));
    d.Set("答案", LuaValue::Num(21 + qn.answerSlot));    // 21..24
    d.Set("计时", LuaValue::Num(Now() + 30));            // lua 每题 30 秒
    d.Set("题面", LuaValue::Str(qn.text));
}

// 从存档数据还原当前题（种子保证乱序一致，重登看到同一道题）
DaliQuiz::Question QuestionOf(const LuaValue& d)
{
    const unsigned seed = (unsigned)NumOf(d, "种子", 0);
    return DaliQuiz::Build((int)NumOf(d, "题目", 0), seed);
}

unsigned NewSeed() { return (unsigned)((Now() ^ (rand() << 16)) | 1u); }

}   // namespace

namespace QuestNpc
{

bool IsNpcQuest(const std::string& questName)
{
    // 地图上要生成一只 NPC 的任务（lua map:添加NPC）
    return questName == "日常_情花任务" || questName == "日常_五环任务";
}

bool IsDialogQuest(const std::string& questName)
{
    // 对话由任务数据接管的任务（情花 + 大理寺答题 + 五环链）
    return questName == "日常_情花任务" || questName == "日常_大理寺答题"
        || questName == "日常_五环任务";
}

std::string QuestOfNpc(const std::string& npcName)
{
    // 固定 NPC ↔ 任务（lua 任务:任务NPC对话 里按 NPC.名称 判定）
    if (npcName == "大理寺官员") return "日常_大理寺答题";
    return "";
}

bool Prepare(long long roleId, const std::string& questName, SpawnInfo* out)
{
    if (!out) return false;
    *out = SpawnInfo();
    if (!IsDialogQuest(questName)) return false;

    LuaValue d = LuaValue::Tab();
    LuaValue old;
    if (QuestStore::ReadData(roleId, questName, &old) && old.type == LuaValue::Type::Table)
        d = std::move(old);

    if (questName == "日常_情花任务")
    {
        const int mapId = kFlowerMaps[rand() % 2];
        const long long now = Now();
        if (NumOf(d, "时间") <= 0) d.Set("时间", LuaValue::Num(now + 30 * 60));   // lua 30 分钟
        if (NumOf(d, "进度") <= 0) d.Set("进度", LuaValue::Num(1));
        d.Set("操作次数", LuaValue::Num(NumOf(d, "操作次数", 0)));
        if (StrOf(d, "怪名").empty()) d.Set("怪名", LuaValue::Str("情花"));
        d.Set("MAP", LuaValue::Num(mapId));
        if (StrOf(d, "位置").empty()) d.Set("位置", LuaValue::Str("未知"));
        SaveData(roleId, questName, d);

        out->valid = true;
        out->mapId = mapId;
        out->shape = 3109;     // lua 外形 = 3109（花苗）
        out->name  = "情花";
        Log("[QUESTNPC] %s 准备生成 图%d 外形%d\n", questName.c_str(), mapId, out->shape);
        return true;
    }

    if (questName == "日常_大理寺答题")
    {
        const long long now = Now();
        d.Set("时间", LuaValue::Num(now + 30 * 60));      // lua 30 分钟
        d.Set("总数", LuaValue::Num(NumOf(d, "总数", 0)));
        d.Set("答对", LuaValue::Num(NumOf(d, "答对", 0)));
        d.Set("答错", LuaValue::Num(NumOf(d, "答错", 0)));
        if (NumOf(d, "计时") <= 0)
        {
            const unsigned seed = NewSeed();
            WriteQuestion(d, DaliQuiz::Build(rand() % (DaliQuiz::Count() ? DaliQuiz::Count() : 1), seed), seed);
        }
        SaveData(roleId, questName, d);

        out->valid = true;      // 有任务数据，但地图上不生成 NPC（大理寺官员是现成的）
        out->mapId = 0;
        out->shape = 0;
        Log("[QUESTNPC] %s 已初始化（题库 %d 题），找大理寺官员答题\n",
            questName.c_str(), DaliQuiz::Count());
        return true;
    }

    if (questName == "日常_五环任务")
    {
        const long long now = Now();
        if (NumOf(d, "进度") <= 0) d.Set("进度", LuaValue::Num(1));      // lua 任务初始化 进度=1
        if (NumOf(d, "次数") <= 0) d.Set("次数", LuaValue::Num(1));      // lua 任务初始化 次数=1
        d.Set("时间", LuaValue::Num(now + 30 * 60));                    // lua 30 分钟
        if (StrOf(d, "装备").empty())                                    // lua self.装备 = _装备库[随机]
            d.Set("装备", LuaValue::Str(kHuanGears[rand() % 6]));

        const int prog = (int)NumOf(d, "进度", 1);
        const HuanStep& st = kHuanSteps[(prog >= 1 && prog <= kHuanStepCount) ? prog - 1 : 0];
        d.Set("MAP", LuaValue::Num(st.mapId));
        SaveData(roleId, questName, d);

        out->valid = true;
        out->mapId = st.mapId;
        out->shape = st.shape;
        out->name  = st.name;
        Log("[QUESTNPC] %s 第 %d/%d 段 → %s 图%d 外形%d 需交装备=%s\n",
            questName.c_str(), prog, kHuanStepCount, st.name, st.mapId, st.shape,
            StrOf(d, "装备").c_str());
        return true;
    }
    return false;
}

bool Dialog(long long roleId, const std::string& questName, std::string* body, int* progress)
{
    if (!body) return false;
    body->clear();
    if (progress) *progress = 0;
    if (!QuestStore::HasQuest(roleId, questName)) return false;

    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return false;

    if (questName == "日常_情花任务")
    {
        const int prog = (int)NumOf(d, "进度", 1);
        if (progress) *progress = prog;
        std::string text;
        if (prog <= 1)
            text = "太阳当空照，我是快乐的小花苗#89\nmenu\n1|给我施肥\n2|给我捉虫\n3|给我浇水\n99|你好！再见";
        else if (prog == 2)
            text = "太阳当空照，我是快乐的小花苞#89\nmenu\n1|给我施肥\n2|给我捉虫\n3|给我浇水\n99|你好！再见";
        else
            text = "太阳当空照，我是快乐的小花朵#89";
        *body = text;
        Log("[QUESTNPC] %s 对话 进度=%d\n", questName.c_str(), prog);
        return true;
    }

    if (questName == "日常_大理寺答题")
    {
        const int total = (int)NumOf(d, "总数", 0);
        if (progress) *progress = total;
        if (total >= 30) return false;      // lua 总数 不 < 30 就不返回台词
        *body = DaliQuiz::MenuText(QuestionOf(d));
        Log("[QUESTNPC] 大理寺答题 第%d题 已答对%d 答错%d\n", total + 1,
            (int)NumOf(d, "答对", 0), (int)NumOf(d, "答错", 0));
        return true;
    }

    if (questName == "日常_五环任务")
    {
        const int prog = (int)NumOf(d, "进度", 1);
        if (progress) *progress = prog;
        if (prog < 1 || prog > kHuanStepCount) return false;
        const HuanTalk& t = kHuanTalk[prog - 1];
        *body = std::string(t.body) + "\nmenu\n1|" + t.yes + "\n2|" + t.no;
        Log("[QUESTNPC] 五环 第%d段 %s 对话\n", prog, kHuanSteps[prog - 1].name);
        return true;
    }
    return false;
}

MenuResult Menu(long long roleId, const std::string& questName, const std::string& flag)
{
    MenuResult r;
    if (!QuestStore::HasQuest(roleId, questName)) return r;

    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return r;

    if (questName == "日常_情花任务")
    {
        if (flag != "1" && flag != "2" && flag != "3") return r;    // 99 再见走关闭

        int ops = (int)NumOf(d, "操作次数", 0);
        int prog = (int)NumOf(d, "进度", 1);
        // lua: if self.来源.操作次数 <= 6 then 操作次数+1 ...
        if (ops <= 6)
        {
            ++ops;
            if (ops > 6 && prog == 2)          // 长成 → 完成
            {
                prog = 3;
                r.newShape = 3111;
                r.complete = true;
                r.keepSeconds = 20;            // lua self.倒时 = os.time() + 20
                r.noOptions = true;
                r.text = "感谢你们的呵护，我正在一点点长大！！！";
                Log("[QUESTNPC] 情花长成（操作 %d 次）→ 完成\n", ops);
            }
            else if (ops > 4 && prog == 1)     // 花苗 → 花苞
            {
                prog = 2;
                r.newShape = 3110;
                r.text = "感谢你们的呵护，我正在一点点长大！！！";
                Log("[QUESTNPC] 情花长成花苞（操作 %d 次）\n", ops);
            }
            else
            {
                r.text = "感谢你们的呵护，我正在一点点长大！！！";
            }
            d.Set("操作次数", LuaValue::Num(ops));
            d.Set("进度", LuaValue::Num(prog));
            SaveData(roleId, questName, d);
        }
        else
        {
            r.text = "我正在茁壮成长，不要揠苗助长哦！";
        }
        return r;
    }

    if (questName == "日常_大理寺答题")
    {
        const int slot = DaliQuiz::SlotOfFlag(flag);
        if (slot < 0) return r;                    // lua: if i and i ~= '1'

        int total = (int)NumOf(d, "总数", 0);
        if (total >= 30) return r;

        const long long answer = NumOf(d, "答案", 0);
        const bool  inTime   = NumOf(d, "计时", 0) > Now();
        const int   chosen   = 21 + slot;

        if (answer == chosen)
        {
            if (inTime)
            {
                d.Set("答对", LuaValue::Num(NumOf(d, "答对", 0) + 1));
                r.exp  = 150000;                        // lua 添加任务经验(150000,"大理寺答题")
                r.hint = "#Y回答正确！";
            }
            else
            {
                d.Set("答错", LuaValue::Num(NumOf(d, "答错", 0) + 1));
                r.hint = "#Y答题超时！";
            }
        }
        else
        {
            d.Set("答错", LuaValue::Num(NumOf(d, "答错", 0) + 1));
            r.hint = "#Y回答错误！";
        }

        ++total;
        d.Set("总数", LuaValue::Num(total));
        if (total < 30)
        {
            // lua: NPC.台词 = self:生成台词()（换下一题）
            const unsigned seed = NewSeed();
            const DaliQuiz::Question qn =
                DaliQuiz::Build(rand() % (DaliQuiz::Count() ? DaliQuiz::Count() : 1), seed);
            WriteQuestion(d, qn, seed);
            r.nextText = DaliQuiz::MenuText(qn);
            r.text = r.nextText;
            SaveData(roleId, questName, d);
            Log("[QUESTNPC] 大理寺答题 第%d题 答对%d 答错%d 换下一题\n", total,
                (int)NumOf(d, "答对", 0), (int)NumOf(d, "答错", 0));
        }
        else
        {
            // lua: self:删除()  ← 30 题答完，本轮结束
            r.complete = true;
            r.noOptions = true;
            r.text = "本轮大理寺答题结束，你共回答了 30 道题。";
            SaveData(roleId, questName, d);
            Log("[QUESTNPC] 大理寺答题 30 题答完 → 任务结束（答对%d 答错%d）\n",
                (int)NumOf(d, "答对", 0), (int)NumOf(d, "答错", 0));
        }
        return r;
    }

    if (questName == "日常_五环任务")
    {
        const int prog = (int)NumOf(d, "进度", 1);
        if (prog < 1 || prog > kHuanStepCount) return r;

        // 第二个选项（"我可不敢/路过/准备准备…"）不推进
        if (flag != "1")
        {
            r.hint = "好吧。";
            return r;
        }

        // 第 1 段：lua 打开给予窗口，交 self.装备；这里把要交的物品交给 main 去扣
        if (prog == 1)
        {
            r.giveItem = StrOf(d, "装备");
            if (r.giveItem.empty()) r.giveItem = kHuanGears[0];
            r.text = std::string("把") + r.giveItem + "交给她。";
            Log("[QUESTNPC] 五环 第1段 要交装备=%s\n", r.giveItem.c_str());
            return r;
        }

        const HuanStep& st = kHuanSteps[prog - 1];
        if (st.battle)
        {
            // 战斗段（3/5/7/9）：lua 玩家:进入战斗 → 胜利后 计算奖励 + 更新进度 + 次数+1
            r.startBattle = true;
            r.noOptions = true;
            r.text = "看招！";
            Log("[QUESTNPC] 五环 第%d段 %s → 进战斗\n", prog, st.name);
            return r;
        }

        // 说话段：推进一段并给奖励
        d.Set("进度", LuaValue::Num(prog + 1));
        d.Set("次数", LuaValue::Num(NumOf(d, "次数", 1) + 1));
        SaveData(roleId, questName, d);
        r.rewardStep = true;
        r.hint = "#Y多亏了你！";
        r.noOptions = true;
        Log("[QUESTNPC] 五环 第%d段 %s → 推进到 %d\n", prog, st.name, prog + 1);
        return r;
    }
    return r;
}

bool AdvanceNow(long long roleId, const std::string& questName)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return false;
    const int prog = (int)NumOf(d, "进度", 1);
    if (prog < 1 || prog > kHuanStepCount) return false;
    d.Set("进度", LuaValue::Num(prog + 1));
    d.Set("次数", LuaValue::Num(NumOf(d, "次数", 1) + 1));
    if (!SaveData(roleId, questName, d)) return false;
    Log("[QUESTNPC] %s 交物品 → 进度 %d→%d\n", questName.c_str(), prog, prog + 1);
    return true;
}

bool CurrentStep(long long roleId, const std::string& questName, StepInfo* out)
{
    if (!out) return false;
    *out = StepInfo();
    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return false;
    const int prog = (int)NumOf(d, "进度", 1);
    if (prog < 1 || prog > kHuanStepCount) return false;
    const HuanStep& st = kHuanSteps[prog - 1];
    out->valid = true;
    out->name = st.name;
    out->mapId = st.mapId;
    out->shape = st.shape;
    out->fixedGx = st.gx;
    out->fixedGy = st.gy;
    return true;
}

AfterBattleInfo AfterBattle(long long roleId, const std::string& questName)
{
    AfterBattleInfo out;
    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return out;
    const int prog = (int)NumOf(d, "进度", 1);
    if (prog < 1 || prog > kHuanStepCount) return out;

    const int next = prog + 1;
    out.progress = next;
    d.Set("进度", LuaValue::Num(next));
    d.Set("次数", LuaValue::Num(NumOf(d, "次数", 1) + 1));

    if (next > kHuanStepCount)
    {
        // lua 任务:完成 → 提示「你完成了本日的五环任务」+ 30 个随机双加药 + 删除
        out.finished = true;
        out.item = kHuanFinishItems[rand() % 6];
        out.itemCount = 30;
    }
    SaveData(roleId, questName, d);
    Log("[QUESTNPC] 五环 第%d段战斗胜利 → 进度 %d%s\n", prog, next,
        out.finished ? "（本轮结束）" : "");
    return out;
}

bool Expired(long long roleId, const std::string& questName)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return false;
    const long long t = NumOf(d, "时间");
    return t > 0 && t <= Now();
}

int Progress(long long roleId, const std::string& questName)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, questName, &d)) return 0;
    return (int)NumOf(d, "进度", 0);
}

}   // namespace QuestNpc
