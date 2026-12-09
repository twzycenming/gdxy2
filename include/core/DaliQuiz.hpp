#pragma once
// ============================================================================
//  DaliQuiz -- 大理寺答题题库（lua _大理寺题库，数据库\大理寺题库.lua，54 题）
//
//  lua 任务脚本 日常_大理寺答题.lua 的 self:生成台词：
//    · 随机取一题
//    · 4 个选项随机排序（math.random 序列号排序），编号从 21 起（21|22|23|24|）
//    · 正确项 = tm.选项[4]（题库里就是第 4 个），换序后记下它的编号当 self.答案
// ============================================================================

#include <string>

struct DaliQuizItem {
    const char* q;         // 题目（lua 对话）
    const char* opt[4];    // 4 个选项（第 4 个是正确答案）
};

namespace DaliQuiz
{
    int Count();
    const DaliQuizItem& At(int i);

    // 一题的运行期形态：选项已乱序，answerSlot = 正确项在 opt 里的下标（0..3）
    struct Question {
        std::string text;
        std::string opt[4];
        int         answerSlot = 3;
        int         index = 0;      // 题库下标（存档里记它，重登能还原同一题）
    };

    // 随机出一题（lua 生成台词）
    Question Roll(int forcedIndex = -1);

    // 按题库下标 + 乱序种子还原一题（存档重读用）
    //   seed 决定乱序结果，0 表示重新乱序
    Question Build(int index, unsigned seed);

    // 对话框正文（题目 + menu 21..24），同 lua self.tz
    std::string MenuText(const Question& qn);

    // 选项编号（"21".."24"）→ 选项下标 -1 = 非法编号
    int SlotOfFlag(const std::string& flag);
}
