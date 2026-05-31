#pragma once

#include "sysinfo/types.hpp"
#include <string>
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

} // namespace sysinfo
