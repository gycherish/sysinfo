#pragma once

#include "sysinfo/sysinfo.hpp"
#include <format>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

/// JSON serialization for the sysinfo data types — an optional part of the
/// public interface. It is a separate header so the core library never depends
/// on nlohmann_json: only consumers that include this header (and bring their
/// own nlohmann_json) pull it in. The functions stay in namespace sysinfo so
/// nlohmann finds them through ADL.
namespace sysinfo {

/// Version of the JSON schema, in SemVer, emitted as the top-level "version"
/// field. Bump major on incompatible changes (renamed/removed fields, changed
/// types or enum string values) and minor on backward-compatible additions.
inline constexpr std::string_view json_schema_version = "0.1.0";

inline void to_json(nlohmann::json& j, const ip_addr& v) {
    j = nlohmann::json{
        {"addr", v.addr},
        {"prefix", v.prefix},
        {"scope", std::string(to_string(v.scope))},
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
        {"arch", std::string(to_string(v.arch))},
    };
}

inline void to_json(nlohmann::json& j, const nic_info& v) {
    j = nlohmann::json{
        {"name", v.name},
        {"mac", v.mac},
        {"type", std::string(to_string(v.type))},
        {"state", std::string(to_string(v.state))},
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
        {"version", std::string(json_schema_version)},
        {"hostname", v.hostname},
        {"os", v.os},
        {"mem", v.mem},
        {"cpu", v.cpu},
        {"nics", v.nics},
        {"board", v.board},
    };
}

} // namespace sysinfo
