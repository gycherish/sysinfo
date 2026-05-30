#include "sysinfo/sysinfo.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("individual collectors report sane values", "[sysinfo]") {
    SECTION("physical memory is reported") {
        CHECK(sysinfo::collect_mem().total > 0);
    }
    SECTION("at least one logical cpu is reported") {
        CHECK(sysinfo::collect_cpu().logical >= 1);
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
