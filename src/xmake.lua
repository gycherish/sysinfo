target("sysinfo")
    set_kind("static")
    add_files("sysinfo.cpp")
    add_packages("nlohmann_json", {public = true})
    if is_plat("windows", "mingw") then
        add_files("windows.cpp")
        add_syslinks("iphlpapi", "advapi32", {public = true})
    else
        add_files("posix.cpp")
    end
    if is_plat("mingw") then
        add_ldflags("-static", {force = true})
    end
