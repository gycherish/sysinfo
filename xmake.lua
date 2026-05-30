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

includes("src")
includes("tools")
includes("tests")
