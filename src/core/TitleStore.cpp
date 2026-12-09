#include "core/TitleStore.hpp"

#include <algorithm>

#include "core/DatabaseInit.hpp"
#include "core/LuaValue.hpp"
#include "core/RoleGrowth.hpp"

namespace
{

LuaValue* FindField(LuaValue& data, const char* key)
{
    if (!data.tab) return nullptr;
    auto it = data.tab->find(U(key));
    return it == data.tab->end() ? nullptr : &it->second;
}

const LuaValue* FindField(const LuaValue& data, const char* key)
{
    if (!data.tab) return nullptr;
    auto it = data.tab->find(U(key));
    return it == data.tab->end() ? nullptr : &it->second;
}

void RememberError(std::string* err, const std::string& msg)
{
    if (err) *err = msg;
}

bool Save(RoleInfo& role, std::string* err)
{
    return RoleSaveData(role, err);
}

} // namespace

std::string CurrentTitle(const RoleInfo& role)
{
    const LuaValue* v = FindField(role.data, "称谓");
    if (!v || v->type != LuaValue::Type::String) return std::string();
    return v->str == "nil" ? std::string() : v->str;
}

std::vector<std::string> TitleList(const RoleInfo& role)
{
    std::vector<std::string> out;
    const LuaValue* v = FindField(role.data, "称谓列表");
    if (!v || v->type != LuaValue::Type::Array || !v->arr) return out;
    for (const LuaValue& item : *v->arr)
        if (item.type == LuaValue::Type::String && !item.str.empty() && item.str != "nil")
            out.push_back(item.str);
    return out;
}

// lua 称谓.lua 角色_添加称谓(t)
bool AddTitle(RoleInfo& role, const std::string& title, bool* isNew, std::string* err)
{
    if (isNew) *isNew = false;
    if (err) err->clear();
    if (title.empty())
    {
        RememberError(err, "称谓为空");
        return false;
    }

    const std::vector<std::string> list = TitleList(role);
    for (const std::string& t : list)
        if (t == title) return false;        // lua：已拥有 → return false，不重复提示

    LuaValue* arrField = FindField(role.data, "称谓列表");
    if (!arrField || arrField->type != LuaValue::Type::Array || !arrField->arr)
        role.data.Set(U("称谓列表"), LuaValue::Arr());
    LuaValue* arrField2 = FindField(role.data, "称谓列表");
    if (!arrField2 || !arrField2->arr)
    {
        RememberError(err, "称谓列表创建失败");
        return false;
    }
    arrField2->arr->push_back(LuaValue::Str(title));

    // lua 添加成功同时把当前称谓换成它（所以任务里后面那句 更换称谓 是冗余的）
    role.data.Set(U("称谓"), LuaValue::Str(title));

    if (!Save(role, err)) return false;
    if (isNew) *isNew = true;
    return true;
}

bool ChangeTitle(RoleInfo& role, int index, std::string* err)
{
    if (err) err->clear();
    const std::vector<std::string> list = TitleList(role);
    if (index < 1 || index > (int)list.size())
    {
        RememberError(err, "称谓不存在");
        return false;
    }

    LuaValue* cur = FindField(role.data, "称谓");
    if (!cur || cur->type != LuaValue::Type::String)
        role.data.Set(U("称谓"), LuaValue::Str(""));
    role.data.Set(U("称谓"), LuaValue::Str(list[index - 1]));
    if (!Save(role, err)) return false;
    return true;
}

bool HideTitle(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    role.data.Set(U("称谓"), LuaValue::Str(""));
    return Save(role, err);
}

bool DeleteTitle(RoleInfo& role, const std::string& title, std::string* err)
{
    if (err) err->clear();
    if (title.empty())
    {
        RememberError(err, "称谓不存在");
        return false;
    }

    LuaValue* list = FindField(role.data, "称谓列表");
    if (!list)
    {
        RememberError(err, "称谓列表为空");
        return false;
    }
    if (list->type != LuaValue::Type::Array || !list->arr)
    {
        *list = LuaValue::Arr();
        RememberError(err, "称谓列表为空");
        return false;
    }

    auto& arr = *list->arr;
    const size_t before = arr.size();
    arr.erase(std::remove_if(arr.begin(), arr.end(), [&](const LuaValue& v) {
        return v.type == LuaValue::Type::String && v.str == title;
    }), arr.end());

    if (arr.size() == before)
    {
        RememberError(err, "称谓不存在");
        return false;
    }

    if (CurrentTitle(role) == title)
        role.data.Set(U("称谓"), LuaValue::Str(""));
    return Save(role, err);
}
