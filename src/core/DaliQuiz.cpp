#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/DaliQuiz.hpp"

#include "DaliQuizData.inc"   // kDaliQuizItems（tools/gen_dali_quiz.py 生成）

#include <algorithm>
#include <cstdlib>

namespace DaliQuiz
{

int Count()
{
    return (int)kDaliQuizItems.size();
}

const DaliQuizItem& At(int i)
{
    if (i < 0) i = 0;
    if (i >= Count()) i = Count() - 1;
    return kDaliQuizItems[i];
}

Question Build(int index, unsigned seed)
{
    Question qn;
    qn.index = index;
    const DaliQuizItem& it = At(index);
    qn.text = it.q ? it.q : "";
    for (int i = 0; i < 4; ++i) qn.opt[i] = it.opt[i] ? it.opt[i] : "";

    // 正确项是题库的第 4 个（下标 3），先把它捞出来再乱序（lua：按随机序列号排序）
    std::string correct = qn.opt[3];
    int order[4] = { 0, 1, 2, 3 };
    unsigned s = seed;
    if (s == 0) s = (unsigned)(rand() ^ (index * 2654435761u));
    if (s != 0)
    {
        // 简单 LCG 洗牌，seed 相同则结果相同（存档还原用）
        for (int i = 3; i > 0; --i)
        {
            s = s * 1103515245u + 12345u;
            const int j = (int)((s >> 16) % (unsigned)(i + 1));
            std::swap(order[i], order[j]);
        }
    }
    std::string shuffled[4];
    int answerSlot = 3;
    for (int i = 0; i < 4; ++i)
    {
        shuffled[i] = qn.opt[order[i]];
        if (shuffled[i] == correct) answerSlot = i;
    }
    for (int i = 0; i < 4; ++i) qn.opt[i] = shuffled[i];
    qn.answerSlot = answerSlot;
    return qn;
}

Question Roll(int forcedIndex)
{
    const int idx = (forcedIndex >= 0) ? forcedIndex : (Count() > 0 ? rand() % Count() : 0);
    return Build(idx, 0);
}

std::string MenuText(const Question& qn)
{
    // lua: self.tz = self.tm.对话 .. "\nmenu" .. 每行 k+20 .. "|" .. 选项
    std::string s = qn.text + "\nmenu\n";
    for (int i = 0; i < 4; ++i)
    {
        s += std::to_string(21 + i) + "|" + qn.opt[i];
        if (i < 3) s += "\n";
    }
    return s;
}

int SlotOfFlag(const std::string& flag)
{
    if (flag.size() != 2 || flag[0] != '2') return -1;
    const int n = flag[1] - '0';
    if (n < 1 || n > 4) return -1;
    return n - 1;      // "21" → 0
}

}   // namespace DaliQuiz
