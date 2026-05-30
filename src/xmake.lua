target("sysinfo")
    set_kind("static")
    add_files("sysinfo.cpp")
    if is_plat("windows", "mingw") then
        add_files("windows.cpp")
        add_syslinks("iphlpapi", "ws2_32", "advapi32", {public = true})
    else
        add_files("posix.cpp")
    end
