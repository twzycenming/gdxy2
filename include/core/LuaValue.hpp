#pragma once
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <initializer_list>
#include <cstring>
#include <cstdint>

// ===================== MessagePack 编码器 =====================
namespace mp {

class Packer {
public:
    std::string buf;
    void Nil()  { buf += (char)0xc0; }
    void Bool(bool b) { buf += (char)(b ? 0xc3 : 0xc2); }
    void Int(long long v) {
        if (v >= 0) {
            if (v < 128)                        buf += (char)v;
            else if (v <= 0xFF)        W1(0xcc, (unsigned char)v);
            else if (v <= 0xFFFF)      W2(0xcd, (unsigned short)v);
            else if (v <= 0xFFFFFFFFLL) W4(0xce, (unsigned int)v);
            else                       W8(0xcf, (unsigned long long)v);
        } else {
            if (v >= -32)              buf += (char)(0xE0 | (v & 0x1F));
            else if (v >= -128)        W1(0xd0, (unsigned char)(signed char)v);
            else if (v >= -32768)      W2(0xd1, (unsigned short)(short)v);
            else if (v >= -2147483648LL) W4(0xd2, (unsigned int)(int)v);
            else                       W8(0xd3, (unsigned long long)v);
        }
    }
    void Str(const std::string& s) {
        size_t n = s.size();
        if      (n < 32)      buf += (char)(0xa0 | n);
        else if (n <= 0xFF)   W1(0xd9, (unsigned char)n);
        else if (n <= 0xFFFF) W2(0xda, (unsigned short)n);
        else                  W4(0xdb, (unsigned int)n);
        buf += s;
    }
    // lua 存的浮点按 float64 写（0xcb），整数仍走 Int，读回来原样
    void Double(double v) {
        unsigned long long bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        W8(0xcb, bits);
    }
    void Array(size_t n) {
        if      (n < 16)      buf += (char)(0x90 | n);
        else if (n <= 0xFFFF) W2(0xdc, (unsigned short)n);
        else                  W4(0xdd, (unsigned int)n);
    }
    void Map(size_t n) {
        if      (n < 16)      buf += (char)(0x80 | n);
        else if (n <= 0xFFFF) W2(0xde, (unsigned short)n);
        else                  W4(0xdf, (unsigned int)n);
    }

private:
    void Raw(unsigned long long v, int n) {
        for (int i = n - 1; i >= 0; --i) buf += (char)(v >> (i * 8));
    }
    void W1(unsigned char pre, unsigned char v)      { buf += (char)pre; buf += (char)v; }
    void W2(unsigned char pre, unsigned short v)     { buf += (char)pre; Raw(v, 2); }
    void W4(unsigned char pre, unsigned int v)       { buf += (char)pre; Raw(v, 4); }
    void W8(unsigned char pre, unsigned long long v) { buf += (char)pre; Raw(v, 8); }
};

} // namespace mp

// ===================== LuaValue 结构 =====================
struct LuaValue;

using LuaArray = std::vector<LuaValue>;
using LuaTable = std::map<std::string, LuaValue>;

struct LuaValue {
    enum class Type { Nil, Bool, Number, String, Array, Table };
    Type        type = Type::Nil;
    bool        b    = false;
    long long   num  = 0;
    bool        isfloat = false;   // lua 存档里的 float32/float64（成长之类），num 存整数部分
    double      fval = 0.0;        // 原样保留的浮点值
    std::string str;
    std::unique_ptr<LuaArray> arr;
    std::unique_ptr<LuaTable> tab;

    LuaValue() = default;
    LuaValue(LuaValue&&) = default;
    LuaValue& operator=(LuaValue&&) = default;

    static LuaValue Nil()  { return {}; }
    static LuaValue Bool(bool v)  { LuaValue x; x.type = Type::Bool; x.b = v; return x; }
    static LuaValue Num(long long v) { LuaValue x; x.type = Type::Number; x.num = v; return x; }
    static LuaValue Float(double v) { LuaValue x; x.type = Type::Number; x.isfloat = true; x.fval = v; x.num = (long long)v; return x; }
    static LuaValue Str(std::string s) { LuaValue x; x.type = Type::String; x.str = std::move(s); return x; }
    static LuaValue Arr() { LuaValue x; x.type = Type::Array; x.arr = std::make_unique<LuaArray>(); return x; }
    static LuaValue Tab() { LuaValue x; x.type = Type::Table; x.tab = std::make_unique<LuaTable>(); return x; }
    static LuaValue StrArr(std::initializer_list<std::string> items) {
        LuaValue a = Arr();
        for (const auto& s : items) a.arr->push_back(Str(s));
        return a;
    }
    static LuaValue EmptyArr() { return Arr(); }
    static LuaValue Unpack(const std::vector<unsigned char>& blob);

    LuaValue&& Set(const std::string& k, LuaValue v) {
        type = Type::Table;
        if (!tab) tab = std::make_unique<LuaTable>();
        (*tab)[k] = std::move(v);
        return std::move(*this);
    }
    LuaValue&& Add(LuaValue v) {
        type = Type::Array;
        if (!arr) arr = std::make_unique<LuaArray>();
        arr->push_back(std::move(v));
        return std::move(*this);
    }

    void PackTo(mp::Packer& p) const {
        switch (type) {
        case Type::Nil:    p.Nil();  break;
        case Type::Bool:   p.Bool(b); break;
        case Type::Number: if (isfloat) p.Double(fval); else p.Int(num); break;
        case Type::String: p.Str(str); break;
        case Type::Array:
            p.Array(arr->size());
            for (const auto& v : *arr) v.PackTo(p);
            break;
        case Type::Table:
            p.Map(tab->size());
            for (const auto& [k, v] : *tab) { p.Str(k); v.PackTo(p); }
            break;
        }
    }

    LuaValue& operator[](const std::string& key)
    {
        static LuaValue nil;
        if (!tab) return nil;          // Nil / 空表：直接给空值，别解空指针
        auto it = tab->find(key);
        if (it != tab->end())
            return it->second;
        printf("LuaValue 中不存在字段: %s\n", key.c_str());
        return nil;
    }

    const LuaValue& operator[](const std::string& key) const
    {
        static LuaValue nil;
        if (!tab) return nil;          // Nil / 空表：直接给空值，别解空指针
        auto it = tab->find(key);
        if (it != tab->end())
            return it->second;
        printf("LuaValue 中不存在字段: %s\n", key.c_str());
        return nil;
    }

    long long AsNum() const             { return num; }
    const std::string& AsStr() const    { return str; }
    bool AsBool() const                 { return b; }
    LuaTable& AsTable()                 { return *tab; }
    const LuaTable& AsTable() const     { return *tab; }
    LuaArray& AsArray()                 { return *arr; }
    const LuaArray& AsArray() const     { return *arr; }
    bool Has(const std::string& key) const { return tab && tab->count(key); }
};

// ===================== MessagePack 解码器=====================
namespace mp {

class Reader {
public:
    bool ok = true;

    Reader(const void* data, size_t size)
        : cur((const unsigned char*)data), end(cur + size) {}

    LuaValue Read() {
        if (!ok) return LuaValue::Nil();
        unsigned char c = U8();
        if (c == 0xc0) return LuaValue::Nil();
        if (c == 0xc2 || c == 0xc3) return LuaValue::Bool(c == 0xc3);
        if (c <= 0x7f) return LuaValue::Num(c);
        if (c >= 0xe0) return LuaValue::Num((signed char)c);
        switch (c) {
        case 0xcc: return LuaValue::Num(U8());
        case 0xcd: return LuaValue::Num(U16());
        case 0xce: return LuaValue::Num(U32());
        case 0xcf: return LuaValue::Num((long long)U64());
        case 0xd0: return LuaValue::Num((signed char)U8());
        case 0xd1: return LuaValue::Num((short)U16());
        case 0xd2: return LuaValue::Num((int)U32());
        case 0xd3: return LuaValue::Num((long long)U64());
        case 0xca: {
            unsigned int bits = U32();
            float f = 0.0f;
            std::memcpy(&f, &bits, sizeof(f));
            return LuaValue::Float((double)f);
        }
        case 0xcb: {
            unsigned long long bits = U64();
            double d = 0.0;
            std::memcpy(&d, &bits, sizeof(d));
            return LuaValue::Float(d);
        }
        }
        if ((c & 0xe0) == 0xa0) return LuaValue::Str(RawStr(c & 0x1f));
        if (c == 0xd9) return LuaValue::Str(RawStr(U8()));
        if (c == 0xda) return LuaValue::Str(RawStr(U16()));
        if (c == 0xdb) return LuaValue::Str(RawStr(U32()));
        struct Info { size_t count; bool is; };
        auto detect = [&](unsigned char mask, unsigned char fix,
                         unsigned char ext16, unsigned char ext32) -> Info {
            if ((c & mask) == fix)
                return { (size_t)(c & (unsigned char)(0x0f | ~mask)), true };
            if (c == ext16) return { U16(), true };
            if (c == ext32) return { U32(), true };
            return { 0, false };
        };
        if (auto a = detect(0xf0, 0x90, 0xdc, 0xdd); a.is) {
            LuaValue arr = LuaValue::Arr();
            for (size_t i = 0; i < a.count && ok; i++) arr.Add(Read());
            return arr;
        }
        if (auto m = detect(0xf0, 0x80, 0xde, 0xdf); m.is) {
            LuaValue tab = LuaValue::Tab();
            for (size_t i = 0; i < m.count && ok; i++) {
                LuaValue key = Read(), val = Read();
                tab.Set(key.str, std::move(val));
            }
            return tab;
        }
        ok = false;
        return LuaValue::Nil();
    }

private:
    const unsigned char* cur;
    const unsigned char* end;

    unsigned char U8() {
        if (cur >= end) { ok = false; return 0; }
        return *cur++;
    }
    unsigned short U16() {
        unsigned hi = U8(), lo = U8();
        return (unsigned short)((hi << 8) | lo);
    }
    unsigned int U32() {
        unsigned b0 = U8(), b1 = U8(), b2 = U8(), b3 = U8();
        return (b0 << 24) | (b1 << 16) | (b2 << 8) | b3;
    }
    unsigned long long U64() {
        unsigned long long v = 0;
        for (int i = 0; i < 8; i++) v = (v << 8) | U8();
        return v;
    }
    std::string RawStr(size_t len) {
        if (cur + len > end) { ok = false; return {}; }
        std::string s((const char*)cur, len);
        cur += len;
        return s;
    }
};

} // namespace mp

//解包
inline LuaValue LuaValue::Unpack(const std::vector<unsigned char>& blob)
{
    mp::Reader r(blob.data(), blob.size());
    return r.Read();
}