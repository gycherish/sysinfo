set_xmakever("3.0.0")
set_project("sysinfo")
set_version("0.1.0", {build = "%Y%m%d"})
set_languages("c++23")
set_encodings("utf-8")
set_warnings("all", "error")

add_repositories("repo https://gitee.com/gycherish/xrepo.git")
add_requires("nlohmann_json", "argparse", "catch2")

add_rules("mode.debug", "mode.release")
add_includedirs("include")

-- Link the mingw C/C++ runtime statically, so the tools and tests run outside
-- an msys2 shell instead of failing to start on a missing
-- libstdc++/libgcc/libwinpthread.
if is_plat("mingw") then
    add_ldflags("-static", {force = true})
end

includes("src")
includes("tools")
includes("tests")
