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
    SECTION("cpu architecture round-trips through its string form") {
        const sysinfo::cpu_info cpu = sysinfo::collect_cpu();
        CHECK(sysinfo::from_string<sysinfo::cpu_arch>(sysinfo::to_string(cpu.arch)) == cpu.arch);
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

TEST_CASE("ip addresses are classified by scope", "[sysinfo]") {
    using sysinfo::ip_scope;
    CHECK(sysinfo::classify_scope("127.0.0.1") == ip_scope::loopback);
    CHECK(sysinfo::classify_scope("169.254.1.1") == ip_scope::link_local);
    CHECK(sysinfo::classify_scope("10.0.0.1") == ip_scope::private_);
    CHECK(sysinfo::classify_scope("172.16.5.4") == ip_scope::private_);
    CHECK(sysinfo::classify_scope("172.32.0.1") == ip_scope::global); // outside 172.16/12
    CHECK(sysinfo::classify_scope("192.168.1.152") == ip_scope::private_);
    CHECK(sysinfo::classify_scope("8.8.8.8") == ip_scope::global);
    CHECK(sysinfo::classify_scope("::1") == ip_scope::loopback);
    CHECK(sysinfo::classify_scope("fe80::e949:6903:222d:b111") == ip_scope::link_local);
    CHECK(sysinfo::classify_scope("fdae:6cf6:e33e::b29") == ip_scope::private_);
    CHECK(sysinfo::classify_scope("2408:820c:8f8a:43b0::b29") == ip_scope::global);
}

TEST_CASE("enum string conversions are stable and round-trip", "[sysinfo]") {
    using namespace sysinfo;
    // Exact contract strings.
    CHECK(to_string(cpu_arch::x86_64) == "x86_64");
    CHECK(to_string(nic_type::loopback) == "loopback");
    CHECK(to_string(nic_state::not_present) == "notpresent");
    CHECK(to_string(nic_state::lower_layer_down) == "lowerlayerdown");
    CHECK(to_string(ip_scope::private_) == "private");
    // Parsing, including the unknown fallback.
    CHECK(from_string<nic_state>("up") == nic_state::up);
    CHECK(from_string<nic_type>("ethernet") == nic_type::ethernet);
    CHECK(from_string<cpu_arch>("bogus") == cpu_arch::unknown);
    CHECK(from_string<ip_scope>("") == ip_scope::unknown);
    // Every enumerator round-trips name -> value.
    for (cpu_arch a : {cpu_arch::unknown, cpu_arch::x86, cpu_arch::x86_64,
            cpu_arch::arm, cpu_arch::aarch64}) {
        CHECK(from_string<cpu_arch>(to_string(a)) == a);
    }
    for (nic_state s : {nic_state::unknown, nic_state::up, nic_state::down,
            nic_state::testing, nic_state::dormant, nic_state::not_present,
            nic_state::lower_layer_down}) {
        CHECK(from_string<nic_state>(to_string(s)) == s);
    }
}
