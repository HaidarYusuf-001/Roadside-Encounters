-- RoadsideEncounters: SKSE plugin build (requires xmake >= 3.0.0)
set_xmakever("3.0.0")
set_project("RoadsideEncounters")
set_version("0.11.0")
set_license("GPL-3.0-or-later")
set_arch("x64")
set_languages("c++23")
set_warnings("allextra")
set_encodings("utf-8")

-- Force the xmake-managed Windows package so an unrelated MSYS/system zlib cannot
-- be selected without exposing its headers to the MSVC toolchain. Keep it static
-- because this dependency is embedded into the SKSE plugin.
add_requires("zlib 1.3.1", {system = false, configs = {shared = false}})

add_rules("mode.debug", "mode.releasedbg")
add_rules("plugin.vsxmake.autoupdate")
set_defaultmode("releasedbg")

-- Build one CommonLibSSE-NG binary for SE and AE, including the supported GOG runtime layouts.
-- VR is intentionally disabled for this project.
set_config("skyrim_se", true)
set_config("skyrim_ae", true)
set_config("skyrim_vr", false)

if not os.isfile("lib/commonlibsse-ng/xmake.lua") then
    raise("CommonLibSSE-NG is missing. Run scripts/Setup-Dependencies.ps1 first.")
end

includes("lib/commonlibsse-ng")

target("RoadsideEncounters", function()
    set_kind("shared")
    add_deps("commonlibsse-ng")
    add_packages("zlib")

    -- CommonLibSSE-NG generates the SKSE plugin declaration and runtime compatibility metadata.
    add_rules("commonlibsse-ng.plugin", {
        name = "RoadsideEncounters",
        author = "RoadsideEncounters contributors",
        contact = "",
        description = "Road-based encounters during fast travel, planned before the engine transition."
    })

    set_pcxxheader("src/PCH.h")
    add_includedirs("src", "lib/skse-mcp/include")
    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN")
    add_files("src/*.cpp")
    add_headerfiles("src/*.h")
end)
