target("sysinfo")
    set_kind("static")
    -- Windows support is reserved: add a windows.cpp backend defining the
    -- per-category collectors declared in include/sysinfo/sysinfo.hpp.
    add_files("sysinfo.cpp", "posix.cpp")
    add_packages("nlohmann_json", {public = true})
