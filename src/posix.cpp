#include "sysinfo/sysinfo.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <climits>
#ifdef __linux__
#include <netpacket/packet.h>
#endif

#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace sysinfo {
namespace {

/// Read the first line of a (small) sysfs file with trailing blanks stripped.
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

/// Find the NIC entry for the given interface name, creating it if needed.
nic_info& nic_for(std::vector<nic_info>& nics, std::string_view name) {
    for (nic_info& nic : nics) {
        if (nic.name == name) {
            return nic;
        }
    }
    nics.push_back(nic_info{.name = std::string(name)});
    return nics.back();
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
#endif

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
            nic.ipv4.push_back(
                format_ipv4(*reinterpret_cast<const ::sockaddr_in*>(it->ifa_addr)));
            break;
        }
        case AF_INET6: {
            nic_info& nic = nic_for(nics, it->ifa_name);
            nic.ipv6.push_back(
                format_ipv6(*reinterpret_cast<const ::sockaddr_in6*>(it->ifa_addr)));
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
    info.vendor = read_trimmed(dmi / "board_vendor");
    info.name = read_trimmed(dmi / "board_name");
    info.version = read_trimmed(dmi / "board_version");
    info.serial = read_trimmed(dmi / "board_serial");
    return info;
}

} // namespace sysinfo
