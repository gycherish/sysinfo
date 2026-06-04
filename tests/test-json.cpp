#include "sysinfo/types.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

namespace {

sysinfo::system_info make_demo() {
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
    return info;
}

} // namespace

TEST_CASE("system_info serializes to json", "[json]") {
    const nlohmann::json j = make_demo();

    CHECK(j.at("version") == sysinfo::json_schema_version);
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

TEST_CASE("system_info round-trips through json", "[json]") {
    const sysinfo::system_info info = make_demo();
    const nlohmann::json j = info;
    const sysinfo::system_info back = j.get<sysinfo::system_info>();

    CHECK(back.hostname == info.hostname);
    CHECK(back.os.name == info.os.name);
    CHECK(back.os.version == info.os.version);
    CHECK(back.mem.total == info.mem.total);
    CHECK(back.mem.installed == info.mem.installed);
    CHECK(back.cpu.logical == info.cpu.logical);
    CHECK(back.cpu.sockets == info.cpu.sockets);
    CHECK(back.cpu.cores_per_socket == info.cpu.cores_per_socket);
    CHECK(back.cpu.threads_per_core == info.cpu.threads_per_core);
    CHECK(back.cpu.model == info.cpu.model);
    CHECK(back.cpu.arch == info.cpu.arch);
    REQUIRE(back.nics.size() == 1);
    CHECK(back.nics[0].name == "lo");
    CHECK(back.nics[0].type == sysinfo::nic_type::loopback);
    CHECK(back.nics[0].state == sysinfo::nic_state::unknown);
    REQUIRE(back.nics[0].ipv4.size() == 1);
    CHECK(back.nics[0].ipv4[0].addr == "127.0.0.1");
    CHECK(back.nics[0].ipv4[0].prefix == 8);
    CHECK(back.nics[0].ipv4[0].scope == sysinfo::ip_scope::loopback);
    CHECK(back.board.vendor == "ACME");
}

TEST_CASE("from_json keeps defaults for missing fields", "[json]") {
    const nlohmann::json j{{"hostname", "bare"}};
    const sysinfo::system_info info = j.get<sysinfo::system_info>();

    CHECK(info.hostname == "bare");
    CHECK(info.mem.total == 0);
    CHECK(info.cpu.logical == 0);
    CHECK(info.cpu.arch == sysinfo::cpu_arch::unknown);
    CHECK(info.cpu.model.empty());
    CHECK(info.nics.empty());
    CHECK(info.board.vendor.empty());
}
