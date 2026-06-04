#include "sysinfo/sysinfo.hpp"

// Target Windows XP / Server 2003 (5.1 / 5.2). APIs newer than that are resolved
// at run time through load_proc and degraded gracefully, so the binary still
// loads and runs there. winsock2.h must also precede windows.h.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0501
#endif
#ifndef WINVER
#define WINVER 0x0501
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <wmistr.h>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace sysinfo {
namespace {

/// Resolve an exported function from an already-loaded module. Returns nullptr
/// when the module or entry point is unavailable (an API newer than the running
/// OS), letting callers fall back. Routed through void* so the function-pointer
/// cast does not trip -Wcast-function-type on the generic FARPROC signature.
template <typename Fn>
Fn load_proc(const wchar_t* module, const char* name) {
    const ::HMODULE handle = ::GetModuleHandleW(module);
    if (handle == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(::GetProcAddress(handle, name)));
}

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

/// Format an IPv4 address as dotted decimal. Done by hand rather than with
/// inet_ntop, which ws2_32 only exports from Vista onward.
std::string format_ipv4(const ::sockaddr_in& addr) {
    const auto* b = reinterpret_cast<const unsigned char*>(&addr.sin_addr);
    return std::format("{}.{}.{}.{}", b[0], b[1], b[2], b[3]);
}

/// Format an IPv6 address with RFC 5952 zero-compression. Hand-rolled for the
/// same reason as format_ipv4.
std::string format_ipv6(const ::sockaddr_in6& addr) {
    const unsigned char* bytes = addr.sin6_addr.s6_addr;
    std::array<unsigned, 8> groups{};
    for (std::size_t i = 0; i < groups.size(); ++i) {
        groups[i] = (static_cast<unsigned>(bytes[2 * i]) << 8) | bytes[2 * i + 1];
    }
    // Compress the longest run of two or more zero groups to "::".
    int best = -1;
    int best_len = 0;
    int run = -1;
    int run_len = 0;
    for (int i = 0; i < 8; ++i) {
        if (groups[static_cast<std::size_t>(i)] == 0) {
            run = run < 0 ? i : run;
            ++run_len;
            if (run_len > best_len) {
                best_len = run_len;
                best = run;
            }
        }
        else {
            run = -1;
            run_len = 0;
        }
    }
    if (best_len < 2) {
        best = -1;
    }
    std::string out;
    for (int i = 0; i < 8;) {
        if (i == best) {
            out += "::";
            i += best_len;
            continue;
        }
        if (!out.empty() && out.back() != ':') {
            out += ':';
        }
        out += std::format("{:x}", groups[static_cast<std::size_t>(i)]);
        ++i;
    }
    if (out.empty()) {
        out = "::";
    }
    return out;
}

/// Map an IANA ifType to the canonical link type.
/// Note: NIC teaming (bond) and bridges surface as plain ethernet through
/// IfType; telling them apart needs NDIS metadata and is left for a
/// follow-up, so they currently classify as ethernet here.
nic_type classify_type(::DWORD type) {
    switch (type) {
    case IF_TYPE_ETHERNET_CSMACD:
        return nic_type::ethernet;
    case IF_TYPE_IEEE80211:
        return nic_type::wifi;
    case IF_TYPE_SOFTWARE_LOOPBACK:
        return nic_type::loopback;
    default:
        return nic_type::unknown;
    }
}

/// Map an operational status to the canonical state (Linux operstate vocabulary).
nic_state classify_state(::IF_OPER_STATUS status) {
    switch (status) {
    case IfOperStatusUp:
        return nic_state::up;
    case IfOperStatusDown:
        return nic_state::down;
    case IfOperStatusTesting:
        return nic_state::testing;
    case IfOperStatusDormant:
        return nic_state::dormant;
    case IfOperStatusNotPresent:
        return nic_state::not_present;
    case IfOperStatusLowerLayerDown:
        return nic_state::lower_layer_down;
    default:
        return nic_state::unknown;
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

using glpi_ex_fn = ::BOOL(WINAPI*)(::LOGICAL_PROCESSOR_RELATIONSHIP,
    ::PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, ::PDWORD);
using glpi_fn = ::BOOL(WINAPI*)(::PSYSTEM_LOGICAL_PROCESSOR_INFORMATION, ::PDWORD);

/// Number of records of one relationship kind from GetLogicalProcessorInformationEx.
/// For RelationProcessorCore the logical-processor (thread) count is accumulated
/// into `threads` via the per-core affinity masks.
unsigned relation_count_ex(glpi_ex_fn glpi_ex, ::LOGICAL_PROCESSOR_RELATIONSHIP rel,
        unsigned* threads) {
    ::DWORD len = 0;
    glpi_ex(rel, nullptr, &len);
    if (len == 0) {
        return 0;
    }
    std::vector<unsigned char> buf(len);
    auto* base = reinterpret_cast<::SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data());
    if (glpi_ex(rel, base, &len) == 0) {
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

/// Single-group topology from the legacy GetLogicalProcessorInformation, used on
/// XP SP3 / Server 2003 where the Ex variant is unavailable.
void fill_topology_legacy(cpu_info& info, glpi_fn glpi) {
    ::DWORD len = 0;
    glpi(nullptr, &len);
    if (len == 0) {
        return;
    }
    std::vector<unsigned char> buf(len);
    auto* base = reinterpret_cast<::SYSTEM_LOGICAL_PROCESSOR_INFORMATION*>(buf.data());
    if (glpi(base, &len) == 0) {
        return;
    }
    const std::size_t count = len / sizeof(::SYSTEM_LOGICAL_PROCESSOR_INFORMATION);
    unsigned cores = 0;
    unsigned threads = 0;
    unsigned packages = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const ::SYSTEM_LOGICAL_PROCESSOR_INFORMATION& rec = base[i];
        if (rec.Relationship == RelationProcessorCore) {
            ++cores;
            threads += static_cast<unsigned>(
                std::popcount(static_cast<std::uint64_t>(rec.ProcessorMask)));
        }
        else if (rec.Relationship == RelationProcessorPackage) {
            ++packages;
        }
    }
    if (cores > 0 && packages > 0) {
        info.sockets = packages;
        info.cores_per_socket = cores / packages;
        info.threads_per_core = threads / cores;
    }
}

/// Fill socket/core/thread topology, preferring the multi-group Ex API (Win7+),
/// falling back to the single-group legacy API (XP SP3+), then to nothing.
void fill_topology(cpu_info& info) {
    const auto glpi_ex = load_proc<glpi_ex_fn>(L"kernel32.dll",
        "GetLogicalProcessorInformationEx");
    if (glpi_ex != nullptr) {
        unsigned threads = 0;
        const unsigned cores = relation_count_ex(glpi_ex, RelationProcessorCore, &threads);
        const unsigned packages = relation_count_ex(glpi_ex, RelationProcessorPackage, nullptr);
        if (cores > 0 && packages > 0) {
            info.sockets = packages;
            info.cores_per_socket = cores / packages;
            info.threads_per_core = threads / cores;
            return;
        }
    }
    const auto glpi = load_proc<glpi_fn>(L"kernel32.dll", "GetLogicalProcessorInformation");
    if (glpi != nullptr) {
        fill_topology_legacy(info, glpi);
    }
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

/// Parse an SMBIOS structure table (without the RawSMBIOSData header) into
/// board_info, preferring the baseboard (type 2) and falling back to the system
/// table (type 1) per field.
board_info parse_smbios(const unsigned char* table, std::size_t len) {
    board_info info;
    const unsigned char* p = table;
    const unsigned char* const end = table + len;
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

/// Raw SMBIOS structure table via GetSystemFirmwareTable (Vista+), the
/// RawSMBIOSData header stripped. Empty when the API is unavailable (XP/2003).
std::vector<unsigned char> firmware_smbios() {
    using gsft_fn = ::UINT(WINAPI*)(::DWORD, ::DWORD, ::PVOID, ::DWORD);
    const auto gsft = load_proc<gsft_fn>(L"kernel32.dll", "GetSystemFirmwareTable");
    if (gsft == nullptr) {
        return {};
    }
    constexpr ::DWORD rsmb = 0x52534D42; // 'RSMB'
    const ::UINT size = gsft(rsmb, 0, nullptr, 0);
    if (size < 8) {
        return {};
    }
    std::vector<unsigned char> fw(size);
    const ::UINT got = gsft(rsmb, 0, fw.data(), size);
    if (got < 8 || got > size) {
        return {};
    }
    // RawSMBIOSData header: the table length is a little-endian DWORD at offset
    // 4, and the structure stream begins at offset 8.
    std::uint32_t table_len = 0;
    std::memcpy(&table_len, fw.data() + 4, sizeof(table_len));
    std::size_t avail = static_cast<std::size_t>(got) - 8;
    if (table_len < avail) {
        avail = table_len;
    }
    return std::vector<unsigned char>(fw.begin() + 8, fw.begin() + 8 + avail);
}

/// Raw SMBIOS structure table via the WDM WMI C API in advapi32 (no COM), the
/// XP / Server 2003 fallback. It queries the mssmbios.sys data block directly.
/// The MSSmBios_RawSMBiosTables instance is [u8 Used20][u8 Major][u8 Minor]
/// [u8 DmiRevision][u32 Size][u8 Data[Size]], where Data is the bare structure
/// table. Empty on any failure.
std::vector<unsigned char> wmi_smbios() {
    using wmi_open_fn = ::ULONG(WINAPI*)(::LPGUID, ::ULONG, ::PVOID*);
    using wmi_query_fn = ::ULONG(WINAPI*)(::PVOID, ::ULONG*, ::PVOID);
    using wmi_close_fn = ::ULONG(WINAPI*)(::PVOID);
    const auto open_block = load_proc<wmi_open_fn>(L"advapi32.dll", "WmiOpenBlock");
    const auto query_all = load_proc<wmi_query_fn>(L"advapi32.dll", "WmiQueryAllDataW");
    const auto close_block = load_proc<wmi_close_fn>(L"advapi32.dll", "WmiCloseBlock");
    if (open_block == nullptr || query_all == nullptr || close_block == nullptr) {
        return {};
    }
    // MSSmBios_RawSMBiosTables data-block GUID.
    ::GUID guid = {0x8F680850, 0xA584, 0x11D1,
        {0xBF, 0x38, 0x00, 0xA0, 0xC9, 0x06, 0x29, 0x10}};
    void* block = nullptr;
    if (open_block(&guid, WMIGUID_QUERY, &block) != ERROR_SUCCESS) {
        return {};
    }
    std::vector<unsigned char> result;
    ::ULONG size = 0;
    query_all(block, &size, nullptr); // probe the required buffer size
    if (size >= sizeof(::WNODE_ALL_DATA)) {
        std::vector<unsigned char> buf(size);
        if (query_all(block, &size, buf.data()) == ERROR_SUCCESS) {
            const auto* node = reinterpret_cast<const ::WNODE_ALL_DATA*>(buf.data());
            const std::size_t head = node->DataBlockOffset;
            // Four leading u8 fields then a u32 length precede the table data.
            if (head + 8 <= size) {
                std::uint32_t table_len = 0;
                std::memcpy(&table_len, buf.data() + head + 4, sizeof(table_len));
                const std::size_t start = head + 8;
                if (table_len <= size - start) {
                    result.assign(buf.data() + start, buf.data() + start + table_len);
                }
            }
        }
    }
    close_block(block);
    return result;
}

/// Map a PROCESSOR_ARCHITECTURE_* value to the canonical architecture.
cpu_arch canonical_arch(::WORD arch) {
    switch (arch) {
    case PROCESSOR_ARCHITECTURE_AMD64:
        return cpu_arch::x86_64;
    case PROCESSOR_ARCHITECTURE_ARM64:
        return cpu_arch::aarch64;
    case PROCESSOR_ARCHITECTURE_INTEL:
        return cpu_arch::x86;
    case PROCESSOR_ARCHITECTURE_ARM:
        return cpu_arch::arm;
    default:
        return cpu_arch::unknown;
    }
}

/// Real OS version triple from ntdll!RtlGetVersion, which (unlike the deprecated
/// GetVersionEx) is not clamped by the application manifest.
bool os_version(::RTL_OSVERSIONINFOW& out) {
    using rtl_get_version_fn = ::LONG(WINAPI*)(::PRTL_OSVERSIONINFOW);
    const auto fn = load_proc<rtl_get_version_fn>(L"ntdll.dll", "RtlGetVersion");
    if (fn == nullptr) {
        return false;
    }
    out.dwOSVersionInfoSize = sizeof(out);
    return fn(&out) == 0; // STATUS_SUCCESS
}

/// A REG_SZ value under HKLM\...\Windows NT\CurrentVersion.
std::string current_version_string(const char* value) {
    std::array<char, 256> buf{};
    ::DWORD size = static_cast<::DWORD>(buf.size());
    const ::LSTATUS rc = ::RegGetValueA(HKEY_LOCAL_MACHINE,
        "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", value,
        RRF_RT_REG_SZ, nullptr, buf.data(), &size);
    if (rc != ERROR_SUCCESS) {
        return {};
    }
    return std::string(buf.data());
}

} // namespace

mem_info collect_mem() {
    mem_info info;
    ::MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (::GlobalMemoryStatusEx(&status) != 0) {
        info.total = status.ullTotalPhys;
    }
    info.installed = info.total;
    // GetPhysicallyInstalledSystemMemory is Windows 7+; on older systems the
    // usable total is the best figure available.
    using installed_fn = ::BOOL(WINAPI*)(::PULONGLONG);
    const auto installed_mem = load_proc<installed_fn>(L"kernel32.dll",
        "GetPhysicallyInstalledSystemMemory");
    ::ULONGLONG installed_kb = 0;
    if (installed_mem != nullptr && installed_mem(&installed_kb) != 0 && installed_kb > 0) {
        const std::uint64_t installed = static_cast<std::uint64_t>(installed_kb) * 1024u;
        if (installed >= info.total) {
            info.installed = installed;
        }
    }
    return info;
}

cpu_info collect_cpu() {
    cpu_info info;
    ::SYSTEM_INFO si{};
    ::GetNativeSystemInfo(&si);
    info.arch = canonical_arch(si.wProcessorArchitecture);
    // GetActiveProcessorCount (Windows 7+) spans every processor group; fall
    // back to the single-group count on XP/2003. 0xffff is ALL_PROCESSOR_GROUPS,
    // which is not defined at this target version.
    using active_count_fn = ::DWORD(WINAPI*)(::WORD);
    const auto active_count = load_proc<active_count_fn>(L"kernel32.dll",
        "GetActiveProcessorCount");
    ::DWORD logical = active_count != nullptr ? active_count(static_cast<::WORD>(0xffff)) : 0;
    if (logical == 0) {
        logical = si.dwNumberOfProcessors;
    }
    if (logical > 0) {
        info.logical = static_cast<unsigned>(logical);
    }
    info.model = cpu_model();
    fill_topology(info);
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
    // Use the Vista+ "LH" view explicitly; XP fills a shorter layout, so the
    // fields it lacks (speed/prefix) are read only when Length covers them.
    auto* head = reinterpret_cast<::IP_ADAPTER_ADDRESSES_LH*>(buf.data());
    if (::GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
            reinterpret_cast<::PIP_ADAPTER_ADDRESSES>(head), &size) != ERROR_SUCCESS) {
        return {};
    }
    std::vector<nic_info> nics;
    for (const ::IP_ADAPTER_ADDRESSES_LH* adapter = head; adapter != nullptr;
            adapter = adapter->Next) {
        nic_info nic;
        nic.name = narrow(adapter->FriendlyName);
        nic.mac = format_mac(adapter->PhysicalAddress, adapter->PhysicalAddressLength);
        nic.type = classify_type(adapter->IfType);
        nic.state = classify_state(adapter->OperStatus);
        // TransmitLinkSpeed (bits/s) is a Vista+ field; 0 and the all-ones
        // sentinel both mean "unknown" and are left as zero.
        if (adapter->Length
                    >= offsetof(::IP_ADAPTER_ADDRESSES_LH, TransmitLinkSpeed) + sizeof(::ULONG64)
                && adapter->TransmitLinkSpeed != 0
                && adapter->TransmitLinkSpeed != std::numeric_limits<::ULONG64>::max()) {
            nic.speed = static_cast<std::uint32_t>(adapter->TransmitLinkSpeed / 1'000'000);
        }
        for (const ::IP_ADAPTER_UNICAST_ADDRESS_LH* unicast = adapter->FirstUnicastAddress;
                unicast != nullptr; unicast = unicast->Next) {
            const ::sockaddr* sa = unicast->Address.lpSockaddr;
            if (sa == nullptr) {
                continue;
            }
            // Skip deprecated addresses (rotated-out, still valid but no longer
            // preferred) and temporary privacy addresses (random suffix, rotated
            // periodically for outbound privacy rather than stable inbound
            // reachability). What remains are the stable, currently-preferred
            // addresses the Windows UI shows. Both fields live in the XP layout
            // too, so reading them through the LH view is XP-safe.
            if (unicast->DadState != IpDadStatePreferred
                    || unicast->SuffixOrigin == IpSuffixOriginRandom) {
                continue;
            }
            // OnLinkPrefixLength is also Vista+; guard it the same way.
            const unsigned prefix = unicast->Length
                        >= offsetof(::IP_ADAPTER_UNICAST_ADDRESS_LH, OnLinkPrefixLength) + sizeof(::UINT8)
                ? unicast->OnLinkPrefixLength
                : 0u;
            if (sa->sa_family == AF_INET) {
                ip_addr ip{
                    .addr = format_ipv4(*reinterpret_cast<const ::sockaddr_in*>(sa)),
                    .prefix = prefix,
                };
                ip.scope = classify_scope(ip.addr);
                nic.ipv4.push_back(std::move(ip));
            }
            else if (sa->sa_family == AF_INET6) {
                ip_addr ip{
                    .addr = format_ipv6(*reinterpret_cast<const ::sockaddr_in6*>(sa)),
                    .prefix = prefix,
                };
                ip.scope = classify_scope(ip.addr);
                nic.ipv6.push_back(std::move(ip));
            }
        }
        nics.push_back(std::move(nic));
    }
    return nics;
}

board_info collect_board() {
    // Prefer GetSystemFirmwareTable (Vista+); on XP/2003 read the same raw
    // SMBIOS table through WMI. Both feed the shared structure-table parser.
    std::vector<unsigned char> table = firmware_smbios();
    if (table.empty()) {
        table = wmi_smbios();
    }
    if (table.empty()) {
        return {};
    }
    return parse_smbios(table.data(), table.size());
}

os_info collect_os() {
    os_info info;
    ::RTL_OSVERSIONINFOW version{};
    const bool have_version = os_version(version);
    if (have_version) {
        info.version = std::format("{}.{}.{}", version.dwMajorVersion,
            version.dwMinorVersion, version.dwBuildNumber);
    }
    info.name = current_version_string("ProductName");
    // Windows 11 still reports a "Windows 10" ProductName in the registry;
    // correct it by build number (Windows 11 starts at build 22000).
    if (have_version && version.dwBuildNumber >= 22000u
            && info.name.starts_with("Windows 10")) {
        info.name.replace(0, std::char_traits<char>::length("Windows 10"),
            "Windows 11");
    }
    return info;
}

} // namespace sysinfo
