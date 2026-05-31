#include "sysinfo/sysinfo.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("individual collectors report sane values", "[sysinfo]") {
    SECTION("physical memory is reported") {
        const sysinfo::mem_info mem = sysinfo::collect_mem();
        CHECK(mem.total > 0);
        // Installed memory includes reserved regions, so it never undershoots.
        CHECK(mem.installed >= mem.total);
    }
    SECTION("cpu topology is consistent when available") {
        const sysinfo::cpu_info cpu = sysinfo::collect_cpu();
        CHECK(cpu.logical >= 1);
        if (cpu.sockets > 0) {
            CHECK(cpu.cores_per_socket >= 1);
            CHECK(cpu.threads_per_core >= 1);
            CHECK(cpu.sockets * cpu.cores_per_socket * cpu.threads_per_core == cpu.logical);
        }
    }
    SECTION("cpu architecture is reported") {
        const sysinfo::cpu_info cpu = sysinfo::collect_cpu();
        // Architecture may be empty on an unrecognised platform; when present
        // it must be one of the canonical names.
        if (!cpu.arch.empty()) {
            CHECK((cpu.arch == "x86_64" || cpu.arch == "aarch64"
                || cpu.arch == "x86" || cpu.arch == "arm"));
        }
    }
    SECTION("hostname is present") {
        CHECK_FALSE(sysinfo::collect_hostname().empty());
    }
    SECTION("operating system can be queried") {
        // A version is always derivable (kernel release / Windows build);
        // the name may fall back, so only the version is asserted.
        const sysinfo::os_info os = sysinfo::collect_os();
        CHECK_FALSE(os.version.empty());
    }
    SECTION("at least one network interface is present") {
        // The loopback interface always exists on a running host.
        CHECK_FALSE(sysinfo::collect_nics().empty());
    }
    SECTION("board info can be queried without error") {
        // Fields may be empty (e.g. inside a VM), so only the call must succeed.
        (void)sysinfo::collect_board();
    }
}

TEST_CASE("collect_all aggregates every category", "[sysinfo]") {
    const sysinfo::system_info info = sysinfo::collect_all();

    CHECK_FALSE(info.hostname.empty());
    CHECK(info.mem.total > 0);
    CHECK(info.cpu.logical >= 1);
    CHECK_FALSE(info.nics.empty());
    CHECK_FALSE(info.os.version.empty());
}
