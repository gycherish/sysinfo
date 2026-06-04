#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

namespace sysinfo {

/// Version of the JSON schema produced by the to_json friends below, in
/// SemVer, emitted as the top-level "version" field. Bump major on
/// incompatible changes (renamed/removed fields, changed types or enum string
/// values) and minor on backward-compatible additions.
///
/// JSON serialization is implemented as hidden friends on each type, so
/// nlohmann_json finds them through ADL wherever the type is visible.
/// from_json acts as the constructor-from-JSON: nlohmann invokes it on a
/// freshly default-constructed target (j.get<T>()), so j.value(key, member)
/// reads as "the JSON value, or the member's default" -- defaults stay
/// single-sourced in the member initializers. Nested objects and arrays use
/// contains() + get_to(), which fills the member in place without a
/// temporary or default-argument copy.
///
/// Default-value convention: enums default to E::unknown; string members
/// default to empty, where empty itself is meaningful ("absent" or "not
/// available").
inline constexpr std::string_view json_schema_version = "0.1.0";

/// The unknown token of the to_string vocabulary.
inline constexpr std::string_view unknown_name = "unknown";

/// CPU instruction-set architecture. The to_string forms are the stable
/// contract: "unknown", "x86", "x86_64", "arm", "aarch64".
enum class cpu_arch {
    unknown,
    x86,
    x86_64,
    arm,
    aarch64,
};

/// Reachability scope of an IP address, derived from its prefix. The
/// to_string forms are the stable contract: "unknown", "loopback",
/// "link_local", "private", "global".
enum class ip_scope {
    unknown,    ///< Unclassified.
    loopback,   ///< Host-only: 127.0.0.0/8, ::1.
    link_local, ///< Same physical link only: 169.254.0.0/16, fe80::/10.
    private_,   ///< Private LAN: RFC 1918 (10/8, 172.16/12, 192.168/16), IPv6 ULA fc00::/7.
    global,     ///< Globally routable / public.
};

/// What the interface fundamentally is. Values are mutually exclusive, the
/// most specific class wins. ethernet and wifi are physical (bus-backed)
/// NICs -- including VM paravirtual ones; loopback, bond and bridge are
/// virtual devices. Anything else (vlan, tun/tap, tunnels, ppp, veth, ...)
/// is reported as unknown for now. The to_string forms are the stable
/// contract: "unknown", "ethernet", "wifi", "loopback", "bond", "bridge".
enum class nic_type {
    unknown,
    ethernet, ///< Physical wired NIC.
    wifi,     ///< Physical 802.11 NIC.
    loopback, ///< Virtual host-local loopback.
    bond,     ///< Virtual link-aggregation device.
    bridge,   ///< Virtual layer-2 switch.
};

/// NIC operational state, mirroring Linux operstate. The to_string forms are
/// the stable contract: "unknown", "up", "down", "testing", "dormant",
/// "notpresent", "lowerlayerdown".
enum class nic_state {
    unknown,
    up,
    down,
    testing,
    dormant,
    not_present,
    lower_layer_down,
};

/// Stable string name of an enumerator — the JSON / text-output contract. The
/// exact value sets are documented on each enum above. The returned view
/// refers to a string literal (static storage duration, never dangling), is
/// never empty, and any value outside the enumeration maps to "unknown".
/// from_string(to_string(x)) == x holds for every enumerator.
std::string_view to_string(cpu_arch value);
std::string_view to_string(nic_type value);
std::string_view to_string(nic_state value);
std::string_view to_string(ip_scope value);

/// Parse a name produced by to_string back to its enumerator. Unrecognised
/// text yields E::unknown.
template <class E>
E from_string(std::string_view name);
template <> cpu_arch from_string<cpu_arch>(std::string_view name);
template <> nic_type from_string<nic_type>(std::string_view name);
template <> nic_state from_string<nic_state>(std::string_view name);
template <> ip_scope from_string<ip_scope>(std::string_view name);

/// Physical memory information.
struct mem_info {
    std::uint64_t total{};     ///< Kernel-usable physical memory in bytes.
    std::uint64_t installed{}; ///< Physically installed memory in bytes (>= total).

    friend void to_json(nlohmann::json& j, const mem_info& v) {
        j = nlohmann::json{
            {"total", v.total},
            {"installed", v.installed},
        };
    }

    friend void from_json(const nlohmann::json& j, mem_info& v) {
        v.total = j.value("total", v.total);
        v.installed = j.value("installed", v.installed);
    }
};

/// Processor information, including the socket/core/thread topology.
struct cpu_info {
    unsigned logical{};          ///< Online logical processors (hardware threads).
    unsigned sockets{};          ///< Physical CPU packages (sockets).
    unsigned cores_per_socket{}; ///< Physical cores in each socket.
    unsigned threads_per_core{}; ///< Logical threads per physical core (SMT factor).
    std::string model{};              ///< Processor model name.
    cpu_arch arch{cpu_arch::unknown}; ///< Instruction-set architecture.

    friend void to_json(nlohmann::json& j, const cpu_info& v) {
        j = nlohmann::json{
            {"logical", v.logical},
            {"sockets", v.sockets},
            {"coresPerSocket", v.cores_per_socket},
            {"threadsPerCore", v.threads_per_core},
            {"model", v.model},
            {"arch", std::string(to_string(v.arch))},
        };
    }

    friend void from_json(const nlohmann::json& j, cpu_info& v) {
        v.logical = j.value("logical", v.logical);
        v.sockets = j.value("sockets", v.sockets);
        v.cores_per_socket = j.value("coresPerSocket", v.cores_per_socket);
        v.threads_per_core = j.value("threadsPerCore", v.threads_per_core);
        v.model = j.value("model", v.model);
        v.arch = from_string<cpu_arch>(j.value("arch", std::string(to_string(v.arch))));
    }
};

/// An IP address together with its network prefix length (CIDR suffix).
struct ip_addr {
    std::string addr{}; ///< Textual address (e.g. "192.168.1.10").
    unsigned prefix{}; ///< Network prefix length, i.e. the "/24" in CIDR.
    ip_scope scope{ip_scope::unknown}; ///< Reachability scope (who can connect to it).

    friend void to_json(nlohmann::json& j, const ip_addr& v) {
        j = nlohmann::json{
            {"addr", v.addr},
            {"prefix", v.prefix},
            {"scope", std::string(to_string(v.scope))},
        };
    }

    friend void from_json(const nlohmann::json& j, ip_addr& v) {
        v.addr = j.value("addr", v.addr);
        v.prefix = j.value("prefix", v.prefix);
        v.scope = from_string<ip_scope>(j.value("scope", std::string(to_string(v.scope))));
    }
};

/// A single network interface (NIC).
struct nic_info {
    std::string name{};        ///< Interface name (e.g. "eth0").
    std::string mac{};         ///< Hardware address as "aa:bb:cc:dd:ee:ff".
    nic_type type{nic_type::unknown};    ///< Link type.
    nic_state state{nic_state::unknown}; ///< Operational state.
    std::uint32_t speed{};     ///< Link speed in Mbps; 0 when unknown.
    std::vector<ip_addr> ipv4{}; ///< IPv4 addresses with prefix length.
    std::vector<ip_addr> ipv6{}; ///< IPv6 addresses with prefix length.

    friend void to_json(nlohmann::json& j, const nic_info& v) {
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

    friend void from_json(const nlohmann::json& j, nic_info& v) {
        v.name = j.value("name", v.name);
        v.mac = j.value("mac", v.mac);
        v.type = from_string<nic_type>(j.value("type", std::string(to_string(v.type))));
        v.state = from_string<nic_state>(j.value("state", std::string(to_string(v.state))));
        v.speed = j.value("speed", v.speed);
        if (j.contains("ipv4")) {
            j.at("ipv4").get_to(v.ipv4);
        }
        if (j.contains("ipv6")) {
            j.at("ipv6").get_to(v.ipv6);
        }
    }
};

/// Motherboard / baseboard information (DMI).
struct board_info {
    std::string vendor{};  ///< Manufacturer.
    std::string name{};    ///< Product name.
    std::string version{}; ///< Version.
    std::string serial{};  ///< Serial number (may be empty without privileges).

    friend void to_json(nlohmann::json& j, const board_info& v) {
        j = nlohmann::json{
            {"vendor", v.vendor},
            {"name", v.name},
            {"version", v.version},
            {"serial", v.serial},
        };
    }

    friend void from_json(const nlohmann::json& j, board_info& v) {
        v.vendor = j.value("vendor", v.vendor);
        v.name = j.value("name", v.name);
        v.version = j.value("version", v.version);
        v.serial = j.value("serial", v.serial);
    }
};

/// Operating-system identification.
struct os_info {
    std::string name{};    ///< Product / distribution name (e.g. "Windows 11 Pro", "Ubuntu 22.04 LTS").
    std::string version{}; ///< "10.0.<build>" on Windows; kernel release on POSIX.

    friend void to_json(nlohmann::json& j, const os_info& v) {
        j = nlohmann::json{
            {"name", v.name},
            {"version", v.version},
        };
    }

    friend void from_json(const nlohmann::json& j, os_info& v) {
        v.name = j.value("name", v.name);
        v.version = j.value("version", v.version);
    }
};

/// Aggregated system information for a host.
struct system_info {
    std::string hostname{};
    os_info os{};
    mem_info mem{};
    cpu_info cpu{};
    std::vector<nic_info> nics{};
    board_info board{};

    friend void to_json(nlohmann::json& j, const system_info& v) {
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

    friend void from_json(const nlohmann::json& j, system_info& v) {
        v.hostname = j.value("hostname", v.hostname);
        v.os = j.value("os", v.os);
        v.mem = j.value("mem", v.mem);
        v.cpu = j.value("cpu", v.cpu);
        v.nics = j.value("nics", v.nics);
        v.board = j.value("board", v.board);
    }
};

} // namespace sysinfo
