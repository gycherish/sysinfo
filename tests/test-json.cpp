#include "sysinfo/json.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

TEST_CASE("system_info serializes to json", "[json]") {
    sysinfo::system_info info;
    info.hostname = "demo";
    info.mem.total = 1024;
    info.mem.installed = 2048;
    info.cpu = sysinfo::cpu_info{
        .logical = 8,
        .sockets = 2,
        .cores_per_socket = 2,
        .threads_per_core = 2,
        .model = "Test CPU",
        .arch = sysinfo::cpu_arch::x86_64,
    };
    info.nics.push_back(sysinfo::nic_info{
        .name = "lo",
        .mac = "00:00:00:00:00:00",
        .type = sysinfo::nic_type::loopback,
        .state = sysinfo::nic_state::unknown,
        .speed = 0,
        .ipv4 = {{.addr = "127.0.0.1", .prefix = 8, .scope = sysinfo::ip_scope::loopback}},
        .ipv6 = {{.addr = "::1", .prefix = 128}},
    });
    info.board = sysinfo::board_info{
        .vendor = "ACME",
        .name = "B1",
        .version = "1.0",
        .serial = "",
    };
    info.os = sysinfo::os_info{
        .name = "Demo OS",
        .version = "1.2.3",
    };

    const nlohmann::json j = info;

    CHECK(j.at("version") == "1.0.0");
    CHECK(j.at("hostname") == "demo");
    CHECK(j.at("os").at("name") == "Demo OS");
    CHECK(j.at("os").at("version") == "1.2.3");
    CHECK(j.at("mem").at("total") == 1024);
    CHECK(j.at("mem").at("installed") == 2048);
    CHECK(j.at("cpu").at("logical") == 8);
    CHECK(j.at("cpu").at("sockets") == 2);
    CHECK(j.at("cpu").at("coresPerSocket") == 2);
    CHECK(j.at("cpu").at("threadsPerCore") == 2);
    CHECK(j.at("cpu").at("model") == "Test CPU");
    CHECK(j.at("cpu").at("arch") == "x86_64");
    REQUIRE(j.at("nics").size() == 1);
    const nlohmann::json& nic = j.at("nics").at(0);
    CHECK(nic.at("name") == "lo");
    CHECK(nic.at("mac") == "00:00:00:00:00:00");
    CHECK(nic.at("type") == "loopback");
    CHECK(nic.at("state") == "unknown");
    CHECK(nic.at("speed") == 0);
    CHECK(nic.at("ipv4").at(0).at("addr") == "127.0.0.1");
    CHECK(nic.at("ipv4").at(0).at("prefix") == 8);
    CHECK(nic.at("ipv4").at(0).at("scope") == "loopback");
    CHECK_FALSE(nic.at("ipv4").at(0).contains("cidr"));
    CHECK(j.at("board").at("vendor") == "ACME");
}
