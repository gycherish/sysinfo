#pragma once

#include "sysinfo/types.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace sysinfo {

/// Total physical memory of the host.
mem_info collect_mem();

/// Online logical processor count.
cpu_info collect_cpu();

/// Host name. Empty if it cannot be determined.
std::string collect_hostname();

/// Operating-system name and version. Fields are empty when they cannot be
/// determined on the current platform.
os_info collect_os();

/// All network interfaces with their addresses and hardware address.
std::vector<nic_info> collect_nics();

/// Motherboard / baseboard information. Fields are empty when unavailable
/// (for example a serial number that requires elevated privileges).
board_info collect_board();

/// Collect every category above into a single aggregate.
///
/// Each field is gathered on a best-effort basis: values that cannot be
/// determined on the current platform are left empty or zero rather than
/// raising an error.
system_info collect_all();

/// Classify an IP address by reachability scope from its textual form. Accepts
/// canonical lowercase IPv4 or IPv6 text; returns ip_scope::unknown when it does
/// not match a known range.
ip_scope classify_scope(std::string_view addr);

/// Stable string name of an enumerator — the JSON / text-output contract. The
/// exact value sets are documented on each enum in types.hpp.
std::string_view to_string(cpu_arch value);
std::string_view to_string(nic_type value);
std::string_view to_string(nic_state value);
std::string_view to_string(ip_scope value);

/// Parse a name produced by to_string back to its enumerator. Unrecognised text
/// yields E::unknown.
template <class E>
E from_string(std::string_view name);
template <> cpu_arch from_string<cpu_arch>(std::string_view name);
template <> nic_type from_string<nic_type>(std::string_view name);
template <> nic_state from_string<nic_state>(std::string_view name);
template <> ip_scope from_string<ip_scope>(std::string_view name);

} // namespace sysinfo
