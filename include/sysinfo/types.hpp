#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sysinfo {

/// Physical memory information.
struct mem_info {
    std::uint64_t total{}; ///< Total physical memory in bytes.
};

/// Processor information.
struct cpu_info {
    unsigned logical{}; ///< Number of online logical processors.
};

/// A single network interface (NIC).
struct nic_info {
    std::string name;              ///< Interface name (e.g. "eth0").
    std::string mac;               ///< Hardware address as "aa:bb:cc:dd:ee:ff".
    std::vector<std::string> ipv4; ///< IPv4 addresses in dotted-decimal form.
    std::vector<std::string> ipv6; ///< IPv6 addresses in textual form.
};

/// Motherboard / baseboard information (DMI).
struct board_info {
    std::string vendor;  ///< Manufacturer.
    std::string name;    ///< Product name.
    std::string version; ///< Version.
    std::string serial;  ///< Serial number (may be empty without privileges).
};

/// Aggregated system information for a host.
struct system_info {
    std::string hostname;
    mem_info mem;
    cpu_info cpu;
    std::vector<nic_info> nics;
    board_info board;
};

} // namespace sysinfo
