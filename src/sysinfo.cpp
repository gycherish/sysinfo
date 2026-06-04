#include "sysinfo/sysinfo.hpp"

#include <charconv>
#include <string_view>

namespace sysinfo {
namespace {

char to_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

ip_scope classify_ipv4(std::string_view addr) {
    unsigned octet[2] = {0, 0};
    std::string_view rest = addr;
    for (int i = 0; i < 2; ++i) {
        const std::string_view::size_type dot = rest.find('.');
        const std::string_view part = rest.substr(0, dot);
        std::from_chars(part.data(), part.data() + part.size(), octet[i]);
        if (dot == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(dot + 1);
    }
    const unsigned a = octet[0];
    const unsigned b = octet[1];
    if (a == 127) {
        return ip_scope::loopback;
    }
    if (a == 169 && b == 254) {
        return ip_scope::link_local;
    }
    if (a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168)) {
        return ip_scope::private_;
    }
    return ip_scope::global;
}

ip_scope classify_ipv6(std::string_view addr) {
    if (addr == "::1") {
        return ip_scope::loopback;
    }
    if (addr.empty() || addr == "::") {
        return ip_scope::unknown;
    }
    const char c0 = to_lower(addr[0]);
    if (c0 == 'f' && addr.size() >= 2) {
        const char c1 = to_lower(addr[1]);
        if (c1 == 'e' && addr.size() >= 3) {
            const char c2 = to_lower(addr[2]);
            if (c2 == '8' || c2 == '9' || c2 == 'a' || c2 == 'b') {
                return ip_scope::link_local; // fe80::/10
            }
        }
        if (c1 == 'c' || c1 == 'd') {
            return ip_scope::private_; // fc00::/7 unique local
        }
    }
    if (c0 == '2' || c0 == '3') {
        return ip_scope::global; // 2000::/3
    }
    return ip_scope::unknown;
}

/// Reverse a to_string mapping by scanning the enumerators in [unknown, last].
/// Keeps the string table single-sourced in to_string.
template <class E>
E enum_from_string(std::string_view name, E last) {
    for (int i = 0; i <= static_cast<int>(last); ++i) {
        const E value = static_cast<E>(i);
        if (to_string(value) == name) {
            return value;
        }
    }
    return E::unknown;
}

} // namespace

ip_scope classify_scope(std::string_view addr) {
    if (addr.find(':') != std::string_view::npos) {
        return classify_ipv6(addr);
    }
    return classify_ipv4(addr);
}

std::string_view to_string(cpu_arch value) {
    switch (value) {
    case cpu_arch::x86:
        return "x86";
    case cpu_arch::x86_64:
        return "x86_64";
    case cpu_arch::arm:
        return "arm";
    case cpu_arch::aarch64:
        return "aarch64";
    default:
        return unknown_name;
    }
}

std::string_view to_string(nic_type value) {
    switch (value) {
    case nic_type::ethernet:
        return "ethernet";
    case nic_type::wifi:
        return "wifi";
    case nic_type::loopback:
        return "loopback";
    case nic_type::ppp:
        return "ppp";
    case nic_type::sit:
        return "sit";
    case nic_type::tunnel:
        return "tunnel";
    default:
        return unknown_name;
    }
}

std::string_view to_string(nic_state value) {
    switch (value) {
    case nic_state::up:
        return "up";
    case nic_state::down:
        return "down";
    case nic_state::testing:
        return "testing";
    case nic_state::dormant:
        return "dormant";
    case nic_state::not_present:
        return "notpresent";
    case nic_state::lower_layer_down:
        return "lowerlayerdown";
    default:
        return unknown_name;
    }
}

std::string_view to_string(ip_scope value) {
    switch (value) {
    case ip_scope::loopback:
        return "loopback";
    case ip_scope::link_local:
        return "link_local";
    case ip_scope::private_:
        return "private";
    case ip_scope::global:
        return "global";
    default:
        return unknown_name;
    }
}

template <>
cpu_arch from_string<cpu_arch>(std::string_view name) {
    return enum_from_string(name, cpu_arch::aarch64);
}

template <>
nic_type from_string<nic_type>(std::string_view name) {
    return enum_from_string(name, nic_type::tunnel);
}

template <>
nic_state from_string<nic_state>(std::string_view name) {
    return enum_from_string(name, nic_state::lower_layer_down);
}

template <>
ip_scope from_string<ip_scope>(std::string_view name) {
    return enum_from_string(name, ip_scope::global);
}

system_info collect_all() {
    system_info info;
    info.hostname = collect_hostname();
    info.os = collect_os();
    info.mem = collect_mem();
    info.cpu = collect_cpu();
    info.nics = collect_nics();
    info.board = collect_board();
    return info;
}

} // namespace sysinfo
