#include "sysinfo/sysinfo.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <climits>
#ifdef __linux__
#include <net/if_arp.h>
#include <netpacket/packet.h>
#endif

#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>
#ifdef __linux__
#include <charconv>
#include <system_error>
#endif

namespace sysinfo {
namespace {

/// Read the first line of a (small) sysfs/procfs file with trailing blanks
/// stripped. Returns an empty string when the file is absent or unreadable.
std::string read_trimmed(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    while (!line.empty()
            && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
        line.pop_back();
    }
    return line;
}

/// First non-empty value among the given files, in order of preference.
std::string read_first(std::initializer_list<std::filesystem::path> paths) {
    for (const std::filesystem::path& path : paths) {
        std::string value = read_trimmed(path);
        if (!value.empty()) {
            return value;
        }
    }
    return {};
}

/// Network prefix length encoded by a netmask sockaddr (the CIDR suffix).
unsigned prefix_len(const ::sockaddr* mask) {
    if (mask == nullptr) {
        return 0;
    }
    if (mask->sa_family == AF_INET) {
        const auto* m = reinterpret_cast<const ::sockaddr_in*>(mask);
        return static_cast<unsigned>(std::popcount(m->sin_addr.s_addr));
    }
    if (mask->sa_family == AF_INET6) {
        const auto* m = reinterpret_cast<const ::sockaddr_in6*>(mask);
        unsigned bits = 0;
        for (unsigned char byte : m->sin6_addr.s6_addr) {
            bits += static_cast<unsigned>(std::popcount(byte));
        }
        return bits;
    }
    return 0;
}

std::string format_ipv4(const ::sockaddr_in& addr) {
    std::array<char, INET_ADDRSTRLEN> buf{};
    if (::inet_ntop(AF_INET, &addr.sin_addr, buf.data(), buf.size()) == nullptr) {
        return {};
    }
    return std::string(buf.data());
}

std::string format_ipv6(const ::sockaddr_in6& addr) {
    std::array<char, INET6_ADDRSTRLEN> buf{};
    if (::inet_ntop(AF_INET6, &addr.sin6_addr, buf.data(), buf.size()) == nullptr) {
        return {};
    }
    return std::string(buf.data());
}

#ifdef __linux__
std::string format_mac(const ::sockaddr_ll& addr) {
    std::string mac;
    for (int i = 0; i < addr.sll_halen; ++i) {
        if (i != 0) {
            mac += ':';
        }
        mac += std::format("{:02x}", addr.sll_addr[i]);
    }
    return mac;
}

/// Parse an integer sysfs value; returns -1 when absent or not a number.
long read_int(const std::filesystem::path& path) {
    const std::string text = read_trimmed(path);
    long value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        return -1;
    }
    return value;
}

/// Map an ARPHRD_* hardware type to a human-readable link type.
std::string classify_type(long arphrd, const std::filesystem::path& base) {
    switch (arphrd) {
    case ARPHRD_ETHER:
        return std::filesystem::exists(base / "wireless") ? "wifi" : "ethernet";
    case ARPHRD_IEEE80211:
        return "wifi";
    case ARPHRD_LOOPBACK:
        return "loopback";
    case ARPHRD_PPP:
        return "ppp";
    case ARPHRD_SIT:
        return "sit";
    case ARPHRD_NONE:
        return "tunnel";
    default:
        return "unknown";
    }
}

/// Fill type/state/speed for a NIC from /sys/class/net/<name>.
void fill_link_attrs(nic_info& nic) {
    const std::filesystem::path base = std::filesystem::path("/sys/class/net") / nic.name;
    nic.state = read_trimmed(base / "operstate");
    nic.type = classify_type(read_int(base / "type"), base);
    const long speed = read_int(base / "speed");
    if (speed > 0) {
        nic.speed = static_cast<std::uint32_t>(speed);
    }
}
#endif

/// Find the NIC entry for the given interface name, creating it if needed.
nic_info& nic_for(std::vector<nic_info>& nics, std::string_view name) {
    for (nic_info& nic : nics) {
        if (nic.name == name) {
            return nic;
        }
    }
    nics.push_back(nic_info{.name = std::string(name)});
    nic_info& nic = nics.back();
#ifdef __linux__
    fill_link_attrs(nic);
#endif
    return nic;
}

} // namespace

mem_info collect_mem() {
    mem_info info;
    const long pages = ::sysconf(_SC_PHYS_PAGES);
    const long page_size = ::sysconf(_SC_PAGE_SIZE);
    if (pages > 0 && page_size > 0) {
        info.total = static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(page_size);
    }
    return info;
}

cpu_info collect_cpu() {
    cpu_info info;
    const long count = ::sysconf(_SC_NPROCESSORS_ONLN);
    if (count > 0) {
        info.logical = static_cast<unsigned>(count);
    }
    return info;
}

std::string collect_hostname() {
    std::array<char, HOST_NAME_MAX + 1> buf{};
    if (::gethostname(buf.data(), buf.size()) != 0) {
        return {};
    }
    buf.back() = '\0'; // guarantee termination on truncation
    return std::string(buf.data());
}

std::vector<nic_info> collect_nics() {
    ::ifaddrs* head = nullptr;
    if (::getifaddrs(&head) != 0) {
        return {};
    }
    std::vector<nic_info> nics;
    for (const ::ifaddrs* it = head; it != nullptr; it = it->ifa_next) {
        if (it->ifa_addr == nullptr) {
            continue;
        }
        switch (it->ifa_addr->sa_family) {
        case AF_INET: {
            nic_info& nic = nic_for(nics, it->ifa_name);
            nic.ipv4.push_back(ip_addr{
                .addr = format_ipv4(*reinterpret_cast<const ::sockaddr_in*>(it->ifa_addr)),
                .prefix = prefix_len(it->ifa_netmask),
            });
            break;
        }
        case AF_INET6: {
            nic_info& nic = nic_for(nics, it->ifa_name);
            nic.ipv6.push_back(ip_addr{
                .addr = format_ipv6(*reinterpret_cast<const ::sockaddr_in6*>(it->ifa_addr)),
                .prefix = prefix_len(it->ifa_netmask),
            });
            break;
        }
#ifdef __linux__
        case AF_PACKET: {
            nic_info& nic = nic_for(nics, it->ifa_name);
            nic.mac = format_mac(*reinterpret_cast<const ::sockaddr_ll*>(it->ifa_addr));
            break;
        }
#endif
        default:
            break;
        }
    }
    ::freeifaddrs(head);
    return nics;
}

board_info collect_board() {
    const std::filesystem::path dmi = "/sys/class/dmi/id";
    board_info info;
    // Prefer the baseboard (SMBIOS type 2); fall back to the system/product
    // table (type 1) on firmware that does not expose a baseboard, e.g. VMs.
    info.vendor = read_first({dmi / "board_vendor", dmi / "sys_vendor"});
    info.name = read_first({dmi / "board_name", dmi / "product_name"});
    info.version = read_first({dmi / "board_version", dmi / "product_version"});
    info.serial = read_first({dmi / "board_serial", dmi / "product_serial"});
    return info;
}

} // namespace sysinfo
