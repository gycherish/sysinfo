#pragma once

#include "sysinfo/sysinfo.hpp"
#include <format>
#include <string>
#include <nlohmann/json.hpp>

/// JSON serialization for the sysinfo data types. This lives with the tool
/// rather than the public library interface so that the nlohmann_json
/// dependency does not leak into the library's API. The functions stay in
/// namespace sysinfo so nlohmann finds them through ADL.
namespace sysinfo {

inline void to_json(nlohmann::json& j, const ip_addr& v) {
    j = nlohmann::json{
        {"addr", v.addr},
        {"prefix", v.prefix},
        {"cidr", std::format("{}/{}", v.addr, v.prefix)},
        {"scope", std::string(scope_name(v.scope))},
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
        {"coresPerSocket", v.cores_per_socket},
        {"threadsPerCore", v.threads_per_core},
        {"model", v.model},
        {"arch", v.arch},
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

inline void to_json(nlohmann::json& j, const os_info& v) {
    j = nlohmann::json{
        {"name", v.name},
        {"version", v.version},
    };
}

inline void to_json(nlohmann::json& j, const system_info& v) {
    j = nlohmann::json{
        {"hostname", v.hostname},
        {"os", v.os},
        {"mem", v.mem},
        {"cpu", v.cpu},
        {"nics", v.nics},
        {"board", v.board},
    };
}

} // namespace sysinfo
