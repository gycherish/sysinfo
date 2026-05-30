target("sysinfo-test")
    set_kind("binary")
    set_default(false)
    add_files("*.cpp")
    add_deps("sysinfo")
    add_packages("catch2", "nlohmann_json")
    -- test-json.cpp exercises the tool's JSON serialization header.
    add_includedirs("$(projectdir)/tools")
    add_tests("default")
