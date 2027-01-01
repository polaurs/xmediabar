#pragma once
#include "common.hpp"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace mb {
namespace js=winrt::Windows::Data::Json;
using Json=js::JsonObject;
using List=js::JsonArray;
inline Json parse_json(std::string_view text) {
    Json out{nullptr};
    if (text.empty() || !Json::TryParse(wide(text),out)) return nullptr;
    return out;
}
inline wstring str(Json const& j, const wchar_t* key) {
    if (!j) return {};
    auto value=j.GetNamedValue(key,nullptr);
    if (!value || value.ValueType()!=js::JsonValueType::String) return {};
    auto text=value.GetString();
    return wstring(text.c_str(),text.size());
}
inline double number(Json const& j, const wchar_t* key, double def=0) {
    if (!j) return def;
    auto value=j.GetNamedValue(key,nullptr);
    if (!value) return def;
    double n=0;
    if(value.ValueType()==js::JsonValueType::Number) {
        n=value.GetNumber();
        return std::isfinite(n)?n:def;
    }
    auto s=str(j,key);
    if (!s.empty()) {
        wchar_t* end=nullptr;
        n=wcstod(s.c_str(),&end);
        if (end!=s.c_str() && !*end && std::isfinite(n)) return n;
    }
    return def;
}
inline Json object(Json const& j,const wchar_t* key) {
    if (!j) return nullptr;
    auto v=j.GetNamedValue(key,nullptr);
    return v && v.ValueType()==js::JsonValueType::Object ? v.GetObject() : nullptr;
}
inline List array(Json const& j,const wchar_t* key) {
    if (!j) return nullptr;
    auto v=j.GetNamedValue(key,nullptr);
    return v && v.ValueType()==js::JsonValueType::Array ? v.GetArray() : nullptr;
}
inline void put(Json const& j, const wchar_t* key, wstring_view s) {
    j.SetNamedValue(key,js::JsonValue::CreateStringValue(s));
}
inline void put(Json const& j, const wchar_t* key, int n) {
    j.SetNamedValue(key,js::JsonValue::CreateNumberValue(n));
}
inline int ms(double n) {
    return n>0 && n<double(INT_MAX)/1000 ? int(n*1000+0.5) : 0;
}
}
