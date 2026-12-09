#include "core/MoneySignal.hpp"

#include <atomic>

namespace
{
std::atomic<unsigned long long> g_moneyRev{ 0 };
}

namespace MoneySignal
{

void Touch()
{
    g_moneyRev.fetch_add(1, std::memory_order_relaxed);
}

unsigned long long Revision()
{
    return g_moneyRev.load(std::memory_order_relaxed);
}

} // namespace MoneySignal
