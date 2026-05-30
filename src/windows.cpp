#include "sysinfo/sysinfo.hpp"

// Windows headers are order-sensitive: winsock2.h must precede windows.h, and
// the target-version macro gates GetPhysicallyInstalledSystemMemory and the
// "LH" unicast-address layout that exposes OnLinkPrefixLength.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace sysinfo {
namespace {

/// Convert a NUL-terminated UTF-16 Windows string to UTF-8.
std::string narrow(const wchar_t* text) {
    if (text == nullptr || text[0] == L'\0') {
        return {};
    }
    const int len = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return {};
    }
    std::string out(static_cast<std::size_t>(len - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), len, nullptr, nullptr);
    return out;
}

/// Format a hardware address as lowercase colon-separated octets.
std::string format_mac(const std::uint8_t* addr, std::size_t len) {
    std::string mac;
    for (std::size_t i = 0; i < len; ++i) {
        if (i != 0) {
            mac += ':';
        }
        mac += std::format("{:02x}", addr[i]);
    }
    return mac;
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

/// Map an IANA ifType to the same vocabulary the POSIX backend reports.
std::string classify_type(::DWORD type) {
    switch (type) {
    case IF_TYPE_ETHERNET_CSMACD:
        return "ethernet";
    case IF_TYPE_IEEE80211:
        return "wifi";
    case IF_TYPE_SOFTWARE_LOOPBACK:
        return "loopback";
    case IF_TYPE_PPP:
        return "ppp";
    case IF_TYPE_TUNNEL:
        return "tunnel";
    default:
        return "unknown";
    }
}

/// Map an operational status to the lowercase names used by Linux operstate.
std::string classify_state(::IF_OPER_STATUS status) {
    switch (status) {
    case IfOperStatusUp:
        return "up";
    case IfOperStatusDown:
        return "down";
    case IfOperStatusTesting:
        return "testing";
    case IfOperStatusDormant:
        return "dormant";
    case IfOperStatusNotPresent:
        return "notpresent";
    case IfOperStatusLowerLayerDown:
        return "lowerlayerdown";
    default:
        return "unknown";
    }
}

/// Processor model name from the registry. Trailing padding that Intel brand
/// strings carry is stripped.
std::string cpu_model() {
    std::array<char, 256> buf{};
    ::DWORD size = static_cast<::DWORD>(buf.size());
    const ::LSTATUS rc = ::RegGetValueA(HKEY_LOCAL_MACHINE,
        "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
        RRF_RT_REG_SZ, nullptr, buf.data(), &size);
    if (rc != ERROR_SUCCESS) {
        return {};
    }
    std::string model(buf.data());
    while (!model.empty() && (model.back() == ' ' || model.back() == '\t')) {
        model.pop_back();
    }
    return model;
}

/// Number of records of a single processor-relationship kind. For
/// RelationProcessorCore the logical-processor (thread) count is accumulated
/// into `threads` via the per-core affinity masks.
unsigned relation_count(::LOGICAL_PROCESSOR_RELATIONSHIP rel, unsigned* threads) {
    ::DWORD len = 0;
    ::GetLogicalProcessorInformationEx(rel, nullptr, &len);
    if (len == 0) {
        return 0;
    }
    std::vector<unsigned char> buf(len);
    auto* base = reinterpret_cast<::SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data());
    if (::GetLogicalProcessorInformationEx(rel, base, &len) == 0) {
        return 0;
    }
    unsigned count = 0;
    ::DWORD offset = 0;
    while (offset < len) {
        const auto* rec = reinterpret_cast<const ::SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
            buf.data() + offset);
        if (rec->Relationship == rel) {
            ++count;
            if (threads != nullptr && rel == RelationProcessorCore) {
                for (::WORD g = 0; g < rec->Processor.GroupCount; ++g) {
                    const auto mask = static_cast<std::uint64_t>(rec->Processor.GroupMask[g].Mask);
                    *threads += static_cast<unsigned>(std::popcount(mask));
                }
            }
        }
        offset += rec->Size;
    }
    return count;
}

/// The four SMBIOS fields shared by the system (type 1) and baseboard (type 2)
/// structures, all located at the same formatted-area offsets.
struct dmi_strings {
    std::string vendor;
    std::string name;
    std::string version;
    std::string serial;
};

/// Resolve a 1-based SMBIOS string index within a structure's string set.
/// Bounded entirely by `end`; returns empty for index 0 ("not specified").
std::string dmi_string(const unsigned char* strings, const unsigned char* end, unsigned index) {
    if (index == 0) {
        return {};
    }
    const unsigned char* s = strings;
    for (unsigned i = 1; s < end && *s != 0; ++i) {
        const unsigned char* nul = s;
        while (nul < end && *nul != 0) {
            ++nul;
        }
        if (i == index) {
            return std::string(reinterpret_cast<const char*>(s),
                static_cast<std::size_t>(nul - s));
        }
        s = nul + 1;
    }
    return {};
}

/// Extract vendor/name/version/serial from an SMBIOS type 1 or type 2 record.
dmi_strings read_dmi(const unsigned char* formatted, unsigned char formatted_len,
        const unsigned char* strings, const unsigned char* end) {
    dmi_strings d;
    if (formatted_len > 4) {
        d.vendor = dmi_string(strings, end, formatted[4]);
    }
    if (formatted_len > 5) {
        d.name = dmi_string(strings, end, formatted[5]);
    }
    if (formatted_len > 6) {
        d.version = dmi_string(strings, end, formatted[6]);
    }
    if (formatted_len > 7) {
        d.serial = dmi_string(strings, end, formatted[7]);
    }
    return d;
}

} // namespace

mem_info collect_mem() {
    mem_info info;
    ::MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (::GlobalMemoryStatusEx(&status) != 0) {
        info.total = status.ullTotalPhys;
    }
    ::ULONGLONG installed_kb = 0;
    if (::GetPhysicallyInstalledSystemMemory(&installed_kb) != 0 && installed_kb > 0) {
        const std::uint64_t installed = static_cast<std::uint64_t>(installed_kb) * 1024u;
        info.installed = installed >= info.total ? installed : info.total;
    }
    else {
        info.installed = info.total;
    }
    return info;
}

cpu_info collect_cpu() {
    cpu_info info;
    const ::DWORD logical = ::GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (logical > 0) {
        info.logical = static_cast<unsigned>(logical);
    }
    info.model = cpu_model();
    unsigned threads = 0;
    const unsigned cores = relation_count(RelationProcessorCore, &threads);
    const unsigned packages = relation_count(RelationProcessorPackage, nullptr);
    if (cores > 0 && packages > 0) {
        info.sockets = packages;
        info.cores_per_socket = cores / packages;
        info.threads_per_core = threads / cores;
    }
    return info;
}

std::string collect_hostname() {
    ::DWORD size = 0;
    ::GetComputerNameExA(::ComputerNamePhysicalDnsHostname, nullptr, &size);
    if (size == 0) {
        return {};
    }
    std::string name(size, '\0');
    if (::GetComputerNameExA(::ComputerNamePhysicalDnsHostname, name.data(), &size) == 0) {
        return {};
    }
    name.resize(size);
    return name;
}

std::vector<nic_info> collect_nics() {
    const ::ULONG flags = GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_MULTICAST;
    ::ULONG size = 0;
    if (::GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, nullptr, &size)
            != ERROR_BUFFER_OVERFLOW) {
        return {};
    }
    std::vector<unsigned char> buf(size);
    auto* head = reinterpret_cast<::IP_ADAPTER_ADDRESSES*>(buf.data());
    if (::GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, head, &size) != ERROR_SUCCESS) {
        return {};
    }
    std::vector<nic_info> nics;
    for (const ::IP_ADAPTER_ADDRESSES* adapter = head; adapter != nullptr;
            adapter = adapter->Next) {
        nic_info nic;
        nic.name = narrow(adapter->FriendlyName);
        nic.mac = format_mac(adapter->PhysicalAddress, adapter->PhysicalAddressLength);
        nic.type = classify_type(adapter->IfType);
        nic.state = classify_state(adapter->OperStatus);
        // TransmitLinkSpeed is bits/s; report Mbps. 0 and the all-ones sentinel
        // both mean "unknown" and are left as zero.
        if (adapter->TransmitLinkSpeed != 0
                && adapter->TransmitLinkSpeed != std::numeric_limits<::ULONG64>::max()) {
            nic.speed = static_cast<std::uint32_t>(adapter->TransmitLinkSpeed / 1'000'000);
        }
        for (const ::IP_ADAPTER_UNICAST_ADDRESS* unicast = adapter->FirstUnicastAddress;
                unicast != nullptr; unicast = unicast->Next) {
            const ::sockaddr* sa = unicast->Address.lpSockaddr;
            if (sa == nullptr) {
                continue;
            }
            if (sa->sa_family == AF_INET) {
                nic.ipv4.push_back(ip_addr{
                    .addr = format_ipv4(*reinterpret_cast<const ::sockaddr_in*>(sa)),
                    .prefix = unicast->OnLinkPrefixLength,
                });
            }
            else if (sa->sa_family == AF_INET6) {
                nic.ipv6.push_back(ip_addr{
                    .addr = format_ipv6(*reinterpret_cast<const ::sockaddr_in6*>(sa)),
                    .prefix = unicast->OnLinkPrefixLength,
                });
            }
        }
        nics.push_back(std::move(nic));
    }
    return nics;
}

board_info collect_board() {
    board_info info;
    // 'RSMB' (0x52534D42): the raw SMBIOS firmware-table provider signature.
    constexpr ::DWORD rsmb = 0x52534D42;
    const ::UINT size = ::GetSystemFirmwareTable(rsmb, 0, nullptr, 0);
    if (size < 8) {
        return info;
    }
    std::vector<unsigned char> fw(size);
    const ::UINT got = ::GetSystemFirmwareTable(rsmb, 0, fw.data(), size);
    if (got < 8 || got > size) {
        return info;
    }
    // RawSMBIOSData header: the table length is a little-endian DWORD at offset
    // 4, and the structure stream begins at offset 8.
    std::uint32_t table_len = 0;
    std::memcpy(&table_len, fw.data() + 4, sizeof(table_len));
    const unsigned char* p = fw.data() + 8;
    const unsigned char* end = p + table_len;
    if (end > fw.data() + got) {
        end = fw.data() + got;
    }
    // Prefer the baseboard (type 2); fall back to the system table (type 1) on
    // firmware that omits a baseboard, mirroring the POSIX DMI backend.
    dmi_strings board;
    dmi_strings system;
    while (p + 4 <= end) {
        const unsigned char type = p[0];
        const unsigned char formatted_len = p[1];
        if (formatted_len < 4 || p + formatted_len > end) {
            break;
        }
        const unsigned char* strings = p + formatted_len;
        if (type == 1) {
            system = read_dmi(p, formatted_len, strings, end);
        }
        else if (type == 2) {
            board = read_dmi(p, formatted_len, strings, end);
        }
        // The string set ends at a double NUL; the next structure follows it.
        const unsigned char* s = strings;
        while (s + 1 < end && (s[0] != 0 || s[1] != 0)) {
            ++s;
        }
        p = s + 2;
        if (type == 127) { // end-of-table marker
            break;
        }
    }
    info.vendor = !board.vendor.empty() ? board.vendor : system.vendor;
    info.name = !board.name.empty() ? board.name : system.name;
    info.version = !board.version.empty() ? board.version : system.version;
    info.serial = !board.serial.empty() ? board.serial : system.serial;
    return info;
}

} // namespace sysinfo
