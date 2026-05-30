#include "sysinfo/json.hpp"
#include "sysinfo/types.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

TEST_CASE("system_info serializes to json", "[json]") {
    sysinfo::system_info info;
    info.hostname = "demo";
    info.mem.total = 1024;
    info.cpu.logical = 4;
    info.nics.push_back(sysinfo::nic_info{
        .name = "lo",
        .mac = "00:00:00:00:00:00",
        .ipv4 = {"127.0.0.1"},
        .ipv6 = {"::1"},
    });
    info.board = sysinfo::board_info{
        .vendor = "ACME",
        .name = "B1",
        .version = "1.0",
        .serial = "",
    };

    const nlohmann::json j = info;

    CHECK(j.at("hostname") == "demo");
    CHECK(j.at("mem").at("total") == 1024);
    CHECK(j.at("cpu").at("logical") == 4);
    REQUIRE(j.at("nics").size() == 1);
    CHECK(j.at("nics").at(0).at("name") == "lo");
    CHECK(j.at("nics").at(0).at("mac") == "00:00:00:00:00:00");
    CHECK(j.at("nics").at(0).at("ipv4").at(0) == "127.0.0.1");
    CHECK(j.at("nics").at(0).at("ipv6").at(0) == "::1");
    CHECK(j.at("board").at("vendor") == "ACME");
}
