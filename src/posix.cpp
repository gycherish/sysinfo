#include "sysinfo/sysinfo.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/utsname.h>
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
#include <utility>
#include <vector>
#ifdef __linux__
#include <algorithm>
#include <cctype>
#include <charconv>
#include <set>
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

/// Map a uname(2) `machine` string to the canonical architecture.
cpu_arch canonical_arch(std::string_view machine) {
    if (machine == "x86_64" || machine == "amd64") {
        return cpu_arch::x86_64;
    }
    if (machine == "aarch64" || machine == "arm64") {
        return cpu_arch::aarch64;
    }
    if (machine == "i386" || machine == "i486" || machine == "i586"
            || machine == "i686") {
        return cpu_arch::x86;
    }
    if (machine.starts_with("arm")) { // armv7l, armv6l, ...
        return cpu_arch::arm;
    }
    return cpu_arch::unknown;
}

/// Value of a key in an os-release(5) file, with surrounding double quotes
/// stripped. Returns empty when the file or key is absent.
std::string os_release_value(std::string_view key) {
    std::ifstream in("/etc/os-release");
    std::string line;
    while (std::getline(in, line)) {
        const std::string_view view = line;
        if (!view.starts_with(key) || view.size() <= key.size()
                || view[key.size()] != '=') {
            continue;
        }
        std::string_view value = view.substr(key.size() + 1);
        if (!value.empty() && value.back() == '\r') {
            value.remove_suffix(1);
        }
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value.remove_prefix(1);
            value.remove_suffix(1);
        }
        return std::string(value);
    }
    return {};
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

/// Map an ARPHRD_* hardware type to the canonical link type.
/// Classify an interface from its sysfs node, most specific probe first:
/// loopback by ARPHRD, bond/bridge by their driver directories, then
/// physical NICs by the bus-device link (wireless marks wifi). Everything
/// else (vlan, tun/tap, tunnels, ppp, veth, ...) is unknown for now.
nic_type classify_type(long arphrd, const std::filesystem::path& base) {
    if (arphrd == ARPHRD_LOOPBACK) {
        return nic_type::loopback;
    }
    if (std::filesystem::exists(base / "bonding")) {
        return nic_type::bond;
    }
    if (std::filesystem::exists(base / "bridge")) {
        return nic_type::bridge;
    }
    if (std::filesystem::exists(base / "device")) {
        const bool wireless = arphrd == ARPHRD_IEEE80211
                || std::filesystem::exists(base / "wireless");
        return wireless ? nic_type::wifi : nic_type::ethernet;
    }
    return nic_type::unknown;
}

/// Fill type/state/speed for a NIC from /sys/class/net/<name>.
void fill_link_attrs(nic_info& nic) {
    const std::filesystem::path base = std::filesystem::path("/sys/class/net") / nic.name;
    nic.state = from_string<nic_state>(read_trimmed(base / "operstate"));
    nic.type = classify_type(read_int(base / "type"), base);
    const long speed = read_int(base / "speed");
    if (speed > 0) {
        nic.speed = static_cast<std::uint32_t>(speed);
    }
}

/// Parse a hexadecimal sysfs value; returns -1 when absent or malformed.
long read_hex(const std::filesystem::path& path) {
    const std::string text = read_trimmed(path);
    long value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        return -1;
    }
    return value;
}

/// True when `name` is `prefix` immediately followed by one or more digits
/// (e.g. is_indexed("cpu3", "cpu")).
bool is_indexed(std::string_view name, std::string_view prefix) {
    if (!name.starts_with(prefix) || name.size() <= prefix.size()) {
        return false;
    }
    return std::all_of(name.begin() + prefix.size(), name.end(),
        [](unsigned char c) { return std::isdigit(c) != 0; });
}

/// Physically installed memory, derived from the memory-hotplug block map
/// (block count x block size). This includes firmware/kernel-reserved regions
/// that the kernel-usable total excludes. Returns `fallback` when unavailable.
std::uint64_t installed_memory(std::uint64_t fallback) {
    const std::filesystem::path base = "/sys/devices/system/memory";
    std::error_code ec;
    if (!std::filesystem::is_directory(base, ec)) {
        return fallback;
    }
    const long block = read_hex(base / "block_size_bytes");
    if (block <= 0) {
        return fallback;
    }
    std::uint64_t blocks = 0;
    for (const std::filesystem::directory_entry& entry :
            std::filesystem::directory_iterator(base, ec)) {
        if (is_indexed(entry.path().filename().native(), "memory")) {
            ++blocks;
        }
    }
    const std::uint64_t total = static_cast<std::uint64_t>(block) * blocks;
    return total >= fallback ? total : fallback;
}

/// Processor model name from the first matching line of /proc/cpuinfo.
std::string cpu_model() {
    std::ifstream in("/proc/cpuinfo");
    std::string line;
    while (std::getline(in, line)) {
        if (line.starts_with("model name")) {
            const std::string::size_type colon = line.find(':');
            if (colon != std::string::npos) {
                const std::string::size_type start = line.find_first_not_of(" \t", colon + 1);
                if (start != std::string::npos) {
                    return line.substr(start);
                }
            }
        }
    }
    return {};
}

/// Fill the socket/core/thread topology by walking /sys/devices/system/cpu.
void fill_topology(cpu_info& info) {
    const std::filesystem::path base = "/sys/devices/system/cpu";
    std::error_code ec;
    if (!std::filesystem::is_directory(base, ec)) {
        return;
    }
    std::set<int> packages;
    std::set<std::pair<int, int>> cores;
    unsigned logical = 0;
    for (const std::filesystem::directory_entry& entry :
            std::filesystem::directory_iterator(base, ec)) {
        if (!is_indexed(entry.path().filename().native(), "cpu")) {
            continue;
        }
        const std::filesystem::path topo = entry.path() / "topology";
        const long package = read_int(topo / "physical_package_id");
        const long core = read_int(topo / "core_id");
        if (package < 0 || core < 0) {
            continue;
        }
        packages.insert(static_cast<int>(package));
        cores.insert({static_cast<int>(package), static_cast<int>(core)});
        ++logical;
    }
    if (packages.empty() || cores.empty()) {
        return;
    }
    info.sockets = static_cast<unsigned>(packages.size());
    info.cores_per_socket = static_cast<unsigned>(cores.size() / packages.size());
    info.threads_per_core = logical / static_cast<unsigned>(cores.size());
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
    info.installed = info.total;
#ifdef __linux__
    info.installed = installed_memory(info.total);
#endif
    return info;
}

cpu_info collect_cpu() {
    cpu_info info;
    const long count = ::sysconf(_SC_NPROCESSORS_ONLN);
    if (count > 0) {
        info.logical = static_cast<unsigned>(count);
    }
    ::utsname uts{};
    if (::uname(&uts) == 0) {
        info.arch = canonical_arch(uts.machine);
    }
#ifdef __linux__
    info.model = cpu_model();
    fill_topology(info);
#endif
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
            ip_addr ip{
                .addr = format_ipv4(*reinterpret_cast<const ::sockaddr_in*>(it->ifa_addr)),
                .prefix = prefix_len(it->ifa_netmask),
            };
            ip.scope = classify_scope(ip.addr);
            nic.ipv4.push_back(std::move(ip));
            break;
        }
        case AF_INET6: {
            nic_info& nic = nic_for(nics, it->ifa_name);
            ip_addr ip{
                .addr = format_ipv6(*reinterpret_cast<const ::sockaddr_in6*>(it->ifa_addr)),
                .prefix = prefix_len(it->ifa_netmask),
            };
            ip.scope = classify_scope(ip.addr);
            nic.ipv6.push_back(std::move(ip));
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

os_info collect_os() {
    os_info info;
    ::utsname uts{};
    if (::uname(&uts) == 0) {
        info.version = uts.release;
        info.name = uts.sysname;
    }
    // Prefer the distribution's pretty name; fall back to the bare name, then
    // to the uname sysname already set above (e.g. "Darwin" on macOS).
    std::string distro = os_release_value("PRETTY_NAME");
    if (distro.empty()) {
        distro = os_release_value("NAME");
    }
    if (!distro.empty()) {
        info.name = distro;
    }
    return info;
}

} // namespace sysinfo
