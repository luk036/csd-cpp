/// @file example_common.hpp
/// @brief Small helpers shared by the CSD example programs
///
/// The examples mirror the Python demos in ``csdigit/examples``: they print an
/// analysis, emit synthesizable Verilog, and optionally simulate it with
/// Icarus Verilog when ``iverilog``/``vvp`` are on the PATH.
#pragma once

#include <algorithm>  // for count
#include <cstdlib>    // for system
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace example {

    /// @brief Count the non-zero digits of a CSD string
    inline auto count_nnz(const std::string& csd) -> int {
        return static_cast<int>(std::count(csd.begin(), csd.end(), '+')
                                + std::count(csd.begin(), csd.end(), '-'));
    }

    /// @brief Check whether an executable is available on the PATH
    inline auto command_exists(const std::string& name) -> bool {
#ifdef _WIN32
        auto const command = "where " + name + " >NUL 2>&1";
#else
        auto const command = "command -v " + name + " >/dev/null 2>&1";
#endif
        return std::system(command.c_str()) == 0;
    }

    /// @brief Write a text file, throwing on failure
    inline void write_file(const std::filesystem::path& path, const std::string& text) {
        std::ofstream out(path, std::ios::binary);
        if (!out) {
            throw std::runtime_error("cannot write " + path.string());
        }
        out << text;
    }

    /// @brief Compile and run a testbench with Icarus Verilog when available
    ///
    /// @param[in] dut        path to the generated design
    /// @param[in] testbench  path to the generated testbench
    /// @param[in] use_top    pass ``-s tb`` so Icarus picks the ``tb`` module
    /// @return true when the simulation passed or could not be run
    inline auto simulate(const std::filesystem::path& dut, const std::filesystem::path& testbench,
                         bool use_top) -> bool {
        if (!command_exists("iverilog") || !command_exists("vvp")) {
            std::cout << "iverilog/vvp not found - generated Verilog was not simulated.\n";
            return true;
        }

        auto const tmp = std::filesystem::temp_directory_path() / "csd_example_sim";
        std::error_code ec;
        std::filesystem::create_directories(tmp, ec);
        auto const binary = tmp / "sim.out";

        auto compile = std::string("iverilog -g2012 ");
        if (use_top) {
            compile += "-s tb ";
        }
        compile += "-o \"" + binary.string() + "\" \"" + dut.string() + "\" \"" + testbench.string()
                   + "\"";
        if (std::system(compile.c_str()) != 0) {
            std::filesystem::remove_all(tmp, ec);
            return false;
        }

        auto const run = "vvp \"" + binary.string() + "\"";
        auto const rc = std::system(run.c_str());
        std::filesystem::remove_all(tmp, ec);
        return rc == 0;
    }

}  // namespace example
