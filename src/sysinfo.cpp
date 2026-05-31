#include "sysinfo/sysinfo.hpp"

namespace sysinfo {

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
