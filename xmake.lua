set_version("1.1.7")

-- Termux/Android: xmake may resolve system fmt/spdlog/abseil whose include
-- dir is $PREFIX/include. Added as `-isystem`, that dir shadows libc++'s
-- C wrappers (<string.h>, <math.h>, ...). Treat external package headers as
-- normal `-I` so the compiler keeps its own libc++ search order.
if os.getenv("PREFIX") then
    set_policy("package.include_external_headers", false)
end
set_languages("c++17")

-- MSVC has no gcov runtime, so only add the coverage mode where it can work.
if is_plat("windows") then
    add_rules("mode.debug", "mode.release")
else
    add_rules("mode.debug", "mode.release", "mode.coverage")
end

add_requires("doctest", "fmt", "spdlog", "nanobench", "cxxopts")

option("tests")
    set_default(true)
    set_showmenu(true)
    set_description("Build the doctest suite")
option_end()

option("benchmarks")
    set_default(false)
    set_showmenu(true)
    set_description("Build the nanobench micro-benchmarks")
option_end()

option("standalone")
    set_default(true)
    set_showmenu(true)
    set_description("Build the standalone examples")
option_end()

option("examples")
    set_default(true)
    set_showmenu(true)
    set_description("Build the C++ ports of the Python examples")
option_end()

-- Coverage is gcov-based (GCC/Clang). MSVC has no gcov runtime, so warn instead
-- of silently pretending the build is instrumented.
if is_mode("coverage") and is_plat("windows") then
    print("warning: coverage mode requires GCC/Clang (gcov); MSVC builds will not be instrumented")
end

add_includedirs("include")

if is_mode("release") then
    set_optimize("fastest")
end

if is_plat("linux") then
    set_warnings("all", "error")
    -- Termux/Android ships its libc++ headers under $PREFIX
    local prefix = os.getenv("PREFIX")
    if prefix then
        add_cxflags("-Wno-unused-command-line-argument", {force = true})
        add_sysincludedirs(prefix .. "/include/c++/v1", {public = true})
    end
elseif is_plat("windows") then
    add_cxflags("/EHsc /W4 /WX /wd4702", {force = true})
end

target("Csd")
    set_kind("static")
    add_files("source/csd.cpp", "source/lcsre.cpp", "source/csd_multiplier.cpp")
    add_headerfiles("include/(csd/**.hpp)")
    add_includedirs("include", {public = true})
    add_rules("utils.install.cmake_importfiles")

target("CsdLogger")
    set_kind("static")
    add_deps("Csd")
    add_files("source/logger.cpp")
    add_packages("spdlog")
    add_includedirs("include", {public = true})
    add_rules("utils.install.cmake_importfiles")

if has_config("benchmarks") then
    target("check_verilog")
        add_deps("Csd")
        add_files("bench/check_verilog.cpp")
        add_packages("fmt")

    target("bench_csd")
        add_deps("Csd")
        add_files("bench/bench_csd.cpp")
        add_packages("nanobench")

    target("test_switch")
        add_deps("Csd")
        add_files("bench/BM_switch.cpp")
        add_packages("nanobench")
end

if has_config("tests") then
    target("test_csd")
        add_deps("Csd")
        add_files("test/source/*.cpp")
        add_packages("doctest")
        add_tests("default")

        -- rapidcheck is optionally provided by a CMake build (build_test/, build/).
        -- Its compiled configuration must match the xmake mode, otherwise the MSVC
        -- runtime (_ITERATOR_DEBUG_LEVEL, MD vs MDd) mismatches at link time.
        local rapidcheck_cfg = is_mode("debug") and "Debug" or "Release"
        local rapidcheck_dir = path.join(os.projectdir(), "build_test", "_deps", "rapidcheck-src")
        local rapidcheck_lib_dir = path.join(os.projectdir(), "build_test", "_deps", "rapidcheck-build")
        if is_plat("windows") then
            rapidcheck_lib_dir = path.join(rapidcheck_lib_dir, rapidcheck_cfg)
        end

        -- Fallback to build directory if build_test doesn't exist
        if not os.isdir(rapidcheck_dir) then
            rapidcheck_dir = path.join(os.projectdir(), "build", "_deps", "rapidcheck-src")
            rapidcheck_lib_dir = path.join(os.projectdir(), "build", "_deps", "rapidcheck-build")
            if is_plat("windows") then
                rapidcheck_lib_dir = path.join(rapidcheck_lib_dir, rapidcheck_cfg)
            end
        end

        if os.isdir(rapidcheck_dir) and os.isdir(rapidcheck_lib_dir) then
            add_includedirs(path.join(rapidcheck_dir, "include"))
            add_linkdirs(rapidcheck_lib_dir)
            add_links("rapidcheck")
            add_defines("RAPIDCHECK_H")
        end
end

if has_config("standalone") then
    target("csd_cli")
        add_deps("Csd")
        add_files("standalone/source/main.cpp")
        add_packages("cxxopts")

    target("csd_cli_spdlog")
        add_deps("CsdLogger")
        add_files("standalone/source/main_with_spdlog.cpp")
        add_packages("cxxopts", "spdlog")
end

if has_config("examples") then
    target("example_temperature_c_to_f")
        set_kind("binary")
        add_deps("Csd")
        add_files("examples/temperature_c_to_f.cpp")
        add_includedirs("examples")

    target("example_gaussian_blur_csd")
        set_kind("binary")
        add_deps("Csd")
        add_files("examples/gaussian_blur_csd.cpp")
        add_includedirs("examples")
end
