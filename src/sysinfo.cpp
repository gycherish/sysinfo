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

} // namespace

ip_scope classify_scope(std::string_view addr) {
    if (addr.find(':') != std::string_view::npos) {
        return classify_ipv6(addr);
    }
    return classify_ipv4(addr);
}

std::string_view scope_name(ip_scope scope) {
    switch (scope) {
    case ip_scope::loopback:
        return "loopback";
    case ip_scope::link_local:
        return "link_local";
    case ip_scope::private_:
        return "private";
    case ip_scope::global:
        return "global";
    default:
        return "unknown";
    }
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
