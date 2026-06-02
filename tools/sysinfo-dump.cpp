#include "sysinfo/json.hpp"
#include "sysinfo/sysinfo.hpp"

#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <string>
#include <argparse/argparse.hpp>
#include <nlohmann/json.hpp>

namespace {

/// Which categories the user asked to print.
struct selection {
    bool mem{};
    bool cpu{};
    bool hostname{};
    bool os{};
    bool net{};
    bool board{};
};

std::string human_size(std::uint64_t bytes) {
    constexpr const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit + 1 < 5) {
        value /= 1024.0;
        ++unit;
    }
    return std::format("{:.1f} {}", value, units[unit]);
}

void print_text(const selection& sel) {
    if (sel.hostname) {
        std::cout << std::format("hostname: {}\n", sysinfo::collect_hostname());
    }
    if (sel.os) {
        const sysinfo::os_info os = sysinfo::collect_os();
        std::cout << std::format("os: {} ({})\n",
            os.name.empty() ? "unknown" : os.name,
            os.version.empty() ? "unknown" : os.version);
    }
    if (sel.mem) {
        const sysinfo::mem_info mem = sysinfo::collect_mem();
        std::cout << std::format("memory: {} installed ({}), {} usable ({})\n",
            mem.installed, human_size(mem.installed), mem.total, human_size(mem.total));
    }
    if (sel.cpu) {
        const sysinfo::cpu_info cpu = sysinfo::collect_cpu();
        std::cout << std::format("cpu: {}{}\n",
            cpu.model.empty() ? "unknown" : cpu.model,
            cpu.arch != sysinfo::cpu_arch::unknown
                ? std::format(" [{}]", sysinfo::to_string(cpu.arch))
                : std::string());
        if (cpu.sockets > 0) {
            std::cout << std::format(
                "  {} logical ({} sockets x {} cores/socket x {} threads/core)\n",
                cpu.logical, cpu.sockets, cpu.cores_per_socket, cpu.threads_per_core);
        }
        else {
            std::cout << std::format("  {} logical\n", cpu.logical);
        }
    }
    if (sel.board) {
        const sysinfo::board_info board = sysinfo::collect_board();
        std::cout << std::format("board: vendor=\"{}\" name=\"{}\" version=\"{}\" serial=\"{}\"\n",
            board.vendor, board.name, board.version, board.serial);
    }
    if (sel.net) {
        std::cout << "nics:\n";
        for (const sysinfo::nic_info& nic : sysinfo::collect_nics()) {
            const std::string speed = nic.speed != 0
                ? std::format("{} Mbps", nic.speed)
                : std::string("unknown");
            std::cout << std::format("  {} [{}] state={} speed={} mac={}\n",
                nic.name, sysinfo::to_string(nic.type), sysinfo::to_string(nic.state),
                speed, nic.mac);
            for (const sysinfo::ip_addr& ip : nic.ipv4) {
                std::cout << std::format("    ipv4: {}/{} ({})\n",
                    ip.addr, ip.prefix, sysinfo::to_string(ip.scope));
            }
            for (const sysinfo::ip_addr& ip : nic.ipv6) {
                std::cout << std::format("    ipv6: {}/{} ({})\n",
                    ip.addr, ip.prefix, sysinfo::to_string(ip.scope));
            }
        }
    }
}

void print_json(const selection& sel) {
    nlohmann::json out;
    out["version"] = std::string(sysinfo::json_schema_version);
    if (sel.hostname) {
        out["hostname"] = sysinfo::collect_hostname();
    }
    if (sel.os) {
        out["os"] = sysinfo::collect_os();
    }
    if (sel.mem) {
        out["mem"] = sysinfo::collect_mem();
    }
    if (sel.cpu) {
        out["cpu"] = sysinfo::collect_cpu();
    }
    if (sel.net) {
        out["nics"] = sysinfo::collect_nics();
    }
    if (sel.board) {
        out["board"] = sysinfo::collect_board();
    }
    std::cout << out.dump(2) << "\n";
}

} // namespace

int main(int argc, char** argv) {
    argparse::ArgumentParser program("sysinfo-dump", "0.1.0");
    program.add_description(
        "Collect and print host system information. With no category flag every "
        "category is printed.");
    program.add_argument("--mem").help("physical memory size").flag();
    program.add_argument("--cpu").help("logical cpu count").flag();
    program.add_argument("--hostname").help("host name").flag();
    program.add_argument("--os").help("operating system name and version").flag();
    program.add_argument("--net").help("network interfaces").flag();
    program.add_argument("--board").help("baseboard / motherboard").flag();
    program.add_argument("--json").help("emit JSON instead of human-readable text").flag();

    try {
        program.parse_args(argc, argv);
    }
    catch (const std::exception& e) {
        std::cerr << e.what() << "\n" << program;
        return 1;
    }

    selection sel{
        .mem = program.get<bool>("--mem"),
        .cpu = program.get<bool>("--cpu"),
        .hostname = program.get<bool>("--hostname"),
        .os = program.get<bool>("--os"),
        .net = program.get<bool>("--net"),
        .board = program.get<bool>("--board"),
    };
    if (!(sel.mem || sel.cpu || sel.hostname || sel.os || sel.net || sel.board)) {
        sel = selection{.mem = true, .cpu = true, .hostname = true, .os = true,
            .net = true, .board = true};
    }

    if (program.get<bool>("--json")) {
        print_json(sel);
    }
    else {
        print_text(sel);
    }
    return 0;
}
