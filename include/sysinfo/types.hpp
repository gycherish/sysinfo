#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sysinfo {

/// Physical memory information.
struct mem_info {
    std::uint64_t total{};     ///< Kernel-usable physical memory in bytes.
    std::uint64_t installed{}; ///< Physically installed memory in bytes (>= total).
};

/// Processor information, including the socket/core/thread topology.
struct cpu_info {
    unsigned logical{};          ///< Online logical processors (hardware threads).
    unsigned sockets{};          ///< Physical CPU packages (sockets).
    unsigned cores_per_socket{}; ///< Physical cores in each socket.
    unsigned threads_per_core{}; ///< Logical threads per physical core (SMT factor).
    std::string model;           ///< Processor model name.
    std::string arch;            ///< Canonical ISA name: "x86_64", "aarch64", "x86", "arm".
};

/// An IP address together with its network prefix length (CIDR suffix).
struct ip_addr {
    std::string addr;  ///< Textual address (e.g. "192.168.1.10").
    unsigned prefix{}; ///< Network prefix length, i.e. the "/24" in CIDR.
};

/// A single network interface (NIC).
struct nic_info {
    std::string name;          ///< Interface name (e.g. "eth0").
    std::string mac;           ///< Hardware address as "aa:bb:cc:dd:ee:ff".
    std::string type;          ///< Link type: "ethernet", "loopback", "wifi", ...
    std::string state;         ///< Operational state: "up", "down", "unknown", ...
    std::uint32_t speed{};     ///< Link speed in Mbps; 0 when unknown.
    std::vector<ip_addr> ipv4; ///< IPv4 addresses with prefix length.
    std::vector<ip_addr> ipv6; ///< IPv6 addresses with prefix length.
};

/// Motherboard / baseboard information (DMI).
struct board_info {
    std::string vendor;  ///< Manufacturer.
    std::string name;    ///< Product name.
    std::string version; ///< Version.
    std::string serial;  ///< Serial number (may be empty without privileges).
};

/// Operating-system identification.
struct os_info {
    std::string name;    ///< Product / distribution name (e.g. "Windows 11 Pro", "Ubuntu 22.04 LTS").
    std::string version; ///< "10.0.<build>" on Windows; kernel release on POSIX.
};

/// Aggregated system information for a host.
struct system_info {
    std::string hostname;
    os_info os;
    mem_info mem;
    cpu_info cpu;
    std::vector<nic_info> nics;
    board_info board;
};

} // namespace sysinfo
