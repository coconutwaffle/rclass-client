
#pragma once
#include <json.hpp>
#include <sio_client.h>
// ---- JSON <-> sio::message 변환 유틸 ----
inline sio::message::ptr to_message(const nlohmann::json &j)
{
    using nlohmann::json;

    if (j.is_null())
        return sio::null_message::create();
    if (j.is_boolean())
        return sio::bool_message::create(j.get<bool>());
    if (j.is_number_integer())
        return sio::int_message::create(j.get<int64_t>());
    if (j.is_number_unsigned())
        return sio::int_message::create(static_cast<int64_t>(j.get<uint64_t>()));
    if (j.is_number_float())
        return sio::double_message::create(j.get<double>());
    if (j.is_string())
        return sio::string_message::create(j.get<std::string>());

    if (j.is_array())
    {
        auto arr = sio::array_message::create();
        auto &vec = arr->get_vector();
        for (auto const &el : j)
            vec.push_back(to_message(el));
        return arr;
    }

    if (j.is_object())
    {
        auto obj = sio::object_message::create();
        auto &mp = obj->get_map();
        for (auto it = j.begin(); it != j.end(); ++it)
            mp[it.key()] = to_message(it.value());
        return obj;
    }

    // fallback: 문자열로 직렬화
    return sio::string_message::create(j.dump());
}

inline nlohmann::json from_message(const sio::message::ptr &m)
{
    using nlohmann::json;
    if (!m)
        return nullptr;

    switch (m->get_flag())
    {
    case sio::message::flag_boolean:
        return json(m->get_bool());
    case sio::message::flag_integer:
        {
            int64_t val = m->get_int();
            if (val < 0)
            {
                return json(m->get_int());
            }
            return json(static_cast<uint64_t>(val));
        }
    case sio::message::flag_double:
        return json(m->get_double());
    case sio::message::flag_string:
        return json(m->get_string());
    case sio::message::flag_null:
        return nullptr;

    case sio::message::flag_array:
    {
        json arr = json::array();
        for (auto const &it : m->get_vector())
            arr.push_back(from_message(it));
        return arr;
    }
    case sio::message::flag_object:
    {
        json obj = json::object();
        for (auto const &kv : m->get_map())
            obj[kv.first] = from_message(kv.second);
        return obj;
    }
#if defined(SIO_HAS_BINARY) || 1
    // 구현체에 따라 flag_binary 가 있을 수 있습니다.
    case sio::message::flag_binary:
    {
        auto bin = m->get_binary();
        std::string s(bin->begin(), bin->end());
        return json(s);
    }
#endif
    default:
        // 알 수 없는 타입: 안전하게 빈(null)로 반환하거나 문자열로 처리
        return nullptr;
    }
}