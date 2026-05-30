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
    SECTION("hostname is present") {
        CHECK_FALSE(sysinfo::collect_hostname().empty());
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
}
