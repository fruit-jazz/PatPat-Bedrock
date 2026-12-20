add_rules("mode.debug", "mode.release")

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

-- PatPat is a client-only mod: it patches rendering and input of Minecraft Bedrock (GDK).
add_requires("levilamina 26.60.9", {configs = {target_type = "client"}})
add_requires("levibuildscript")

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

-- Keep in step with lip.toml; CI checks both against the release tag.
local version = "1.1.0"

target("PatPat")
    set_version(version)
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = version, modPlatform = "client"})
    add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
    set_exceptions("none") -- To avoid conflicts with /EHa.
    add_cxflags("/EHa", "/utf-8", "/W4", "/w44265", "/w44289", "/w44296", "/w45263", "/w44738", "/w45204")
    add_cxflags(
        "/EHs",
        "-Wno-microsoft-cast",
        "-Wno-invalid-offsetof",
        "-Wno-c++2b-extensions",
        "-Wno-microsoft-include",
        "-Wno-overloaded-virtual",
        "-Wno-ignored-qualifiers",
        "-Wno-missing-field-initializers",
        "-Wno-potentially-evaluated-expression",
        "-Wno-pragma-system-header-outside-header",
        {tools = {"clang_cl"}}
    )
    set_toolchains("clang-cl")
    add_packages("levilamina")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_headerfiles("src/**.h")
    add_files("src/**.cpp")
    add_includedirs("src")

    -- Ship the resource pack (hand textures, sounds, animations) next to the mod
    -- and as a ready-to-import .mcpack.
    after_build(function (target)
        import("utils.archive")
        local bindir = path.join(os.projectdir(), "bin")
        local packdir = path.join(os.projectdir(), "resource_pack")
        local outdir = path.join(bindir, target:name())
        os.mkdir(outdir)
        os.tryrm(path.join(outdir, "resource_pack"))
        os.cp(packdir, path.join(outdir, "resource_pack"))

        local mcpack = path.join(bindir, "PatPat.mcpack")
        local packzip = path.join(bindir, "PatPat-pack.zip")
        os.tryrm(mcpack)
        os.tryrm(packzip)
        archive.archive(packzip, ".", {curdir = packdir, recurse = true})
        os.mv(packzip, mcpack)

        -- Example custom animation pack.
        local example = path.join(bindir, "PatPat-Piston-Example.mcpack")
        local examplezip = path.join(bindir, "PatPat-Piston-Example.zip")
        os.tryrm(example)
        os.tryrm(examplezip)
        archive.archive(examplezip, ".", {curdir = path.join(os.projectdir(), "examples", "piston_animation"), recurse = true})
        os.mv(examplezip, example)

        -- Mod archive for lip and LeviLauncher's "import mod" (contains the PatPat/ folder).
        local modzip = path.join(bindir, target:name() .. "-" .. target:version() .. "-client-windows-x64.zip")
        os.tryrm(path.join(bindir, target:name() .. "-*.zip"))
        archive.archive(modzip, target:name(), {curdir = bindir, recurse = true})
        cprint("${bright green}[PatPat]${clear} %s, %s", mcpack, modzip)
    end)
