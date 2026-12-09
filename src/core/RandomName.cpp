#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/RandomName.hpp"

#include <random>

#include "RandomNameData.inc"

namespace
{
std::mt19937& Rng()
{
    static std::mt19937 gen((std::random_device())());
    return gen;
}

// lua math.random(n) → 1..n
int Rand1To(int n)
{
    if (n <= 0) return 1;
    std::uniform_int_distribution<int> d(1, n);
    return d(Rng());
}

const char* Pick(const char* const* arr, int count)
{
    if (count <= 0) return "";
    return arr[Rand1To(count) - 1];
}
} // namespace

namespace RandomName
{

std::string Gen(int n)
{
    // lua：local 姓 = 姓库[math.random(#姓库)]
    std::string surname = Pick(kRandSurnames, kRandSurnamesCount);
    if (n == 1) return surname;

    // lua：if math.random(100) <= 30 then 双字 elseif <= 60 then 单字 else 单字+单字
    std::string given;
    const int roll = Rand1To(100);
    if (roll <= 30)
        given = Pick(kRandDoubleNames, kRandDoubleNamesCount);
    else if (roll <= 60)
        given = Pick(kRandSingleChars, kRandSingleCharsCount);
    else
        given = std::string(Pick(kRandSingleChars, kRandSingleCharsCount)) +
                Pick(kRandSingleChars, kRandSingleCharsCount);

    if (n == 2) return given;
    return surname + given;
}

} // namespace RandomName
