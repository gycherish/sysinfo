#pragma once

#include "sysinfo/types.hpp"
#include <format>
#include <nlohmann/json.hpp>

namespace sysinfo {

inline void to_json(nlohmann::json& j, const ip_addr& v) {
    j = nlohmann::json{
        {"addr", v.addr},
        {"prefix", v.prefix},
        {"cidr", std::format("{}/{}", v.addr, v.prefix)},
    };
}

inline void to_json(nlohmann::json& j, const mem_info& v) {
    j = nlohmann::json{
        {"total", v.total},
        {"installed", v.installed},
    };
}

inline void to_json(nlohmann::json& j, const cpu_info& v) {
    j = nlohmann::json{
        {"logical", v.logical},
        {"sockets", v.sockets},
        {"cores_per_socket", v.cores_per_socket},
        {"threads_per_core", v.threads_per_core},
        {"model", v.model},
    };
}

inline void to_json(nlohmann::json& j, const nic_info& v) {
    j = nlohmann::json{
        {"name", v.name},
        {"mac", v.mac},
        {"type", v.type},
        {"state", v.state},
        {"speed", v.speed},
        {"ipv4", v.ipv4},
        {"ipv6", v.ipv6},
    };
}

inline void to_json(nlohmann::json& j, const board_info& v) {
    j = nlohmann::json{
        {"vendor", v.vendor},
        {"name", v.name},
        {"version", v.version},
        {"serial", v.serial},
    };
}

inline void to_json(nlohmann::json& j, const system_info& v) {
    j = nlohmann::json{
        {"hostname", v.hostname},
        {"mem", v.mem},
        {"cpu", v.cpu},
        {"nics", v.nics},
        {"board", v.board},
    };
}

} // namespace sysinfo
