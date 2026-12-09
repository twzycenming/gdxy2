#include "core/RewardPool.hpp"

#include <cmath>
#include <cstdlib>
#include <set>
#include <vector>

#include "core/GameData.hpp"
#include "core/ItemStore.hpp"
#include "utils.hpp"

#include "core/RewardPoolData.inc"

namespace
{
const RewardPoolRowDef* FindPool(int poolId)
{
    (void)poolId;
    return nullptr;
}
}   // namespace

namespace RewardPool
{

int RowCount() { return (int)kRewardPoolDefs.size(); }

int PoolCount()
{
    std::set<int> ids;
    for (const auto& r : kRewardPoolDefs) ids.insert(r.pool);
    return (int)ids.size();
}

bool Roll(int poolId, long long level, int rebirth, Item* out)
{
    // ① 等级抬升（lua 物品:使用/奖励池 同一套规则）
    if (rebirth == 1 && level < 100) level = 100;
    else if (rebirth == 2 && level < 122) level = 122;
    else if (rebirth == 3 && level < 142) level = 142;

    // ② 过滤 + sun
    std::vector<const RewardPoolRowDef*> cands;
    double sun = 0.0;
    for (const auto& r : kRewardPoolDefs)
    {
        if (r.pool != poolId) continue;
        if (r.levelLimit > 0 && (long long)r.levelLimit > level) continue;
        cands.push_back(&r);
        sun += r.rate;
    }
    if (cands.empty() || sun <= 0.0) return false;

    // ③ 是否获得
    const double r01 = (double)rand() / (double)RAND_MAX;
    if (sun < r01) return false;

    // ④ 权重落点
    const long long span = (long long)std::floor(sun * 10000.0);
    const double target = (double)(rand() % (int)(span + 1)) / 10000.0;

    double acc = 0.0;
    for (const RewardPoolRowDef* r : cands)
    {
        acc += r->rate;
        if (acc >= target)
        {
            if (out)
            {
                out->name      = r->name;
                out->qty       = r->qty > 0 ? r->qty : 1;
                out->param     = r->param;
                out->broadcast = r->broadcast;
            }
            return true;
        }
    }
    if (out)
    {
        const RewardPoolRowDef* last = cands.back();
        out->name      = last->name;
        out->qty       = last->qty > 0 ? last->qty : 1;
        out->param     = last->param;
        out->broadcast = last->broadcast;
    }
    return true;
}

std::string Grant(long long roleId, int poolId, long long level, int rebirth,
                  std::string* outName, int* outQty)
{
    if (outName) outName->clear();
    if (outQty) *outQty = 0;

    Item it;
    if (!Roll(poolId, level, rebirth, &it))
    {
        Log("[POOL] %d 未中奖（等级%lld）\n", poolId, level);
        return std::string();
    }
    const std::string err = ItemStore::AddNamed(roleId, it.name, it.qty);
    if (outName) *outName = it.name;
    if (outQty) *outQty = it.qty;
    if (!err.empty()) Log("[POOL] %d 中 %s×%d，入包失败：%s\n",
                          poolId, it.name.c_str(), it.qty, err.c_str());
    else              Log("[POOL] %d 中 %s×%d\n", poolId, it.name.c_str(), it.qty);
    return err;
}

}   // namespace RewardPool
