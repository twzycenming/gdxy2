#pragma once

#include <vector>
#include <string>

namespace godot
{
    class Reference
    {
    };

    using String = std::string;
}

using PoolByteArray = std::vector<uint8_t>;

#define GODOT_CLASS(a,b)

namespace godot
{
    template<typename T>
    void register_method(const char*, T)
    {
    }
}