target("sysinfo-dump")
    set_kind("binary")
    add_files("sysinfo-dump.cpp")
    add_deps("sysinfo")
    add_packages("argparse", "nlohmann_json")
    if is_plat("mingw") then
        add_ldflags("-static", {force = true})
    end
