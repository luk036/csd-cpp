/// @file temperature_c_to_f.cpp
/// @brief CSD multiplier demo: Celsius to Fahrenheit for an AC display
///
/// This is the C++ port of ``csdigit/examples/temperature_c_to_f.py``.
///
/// The display shows integer degrees Fahrenheit:
///
///     F = round(9/5 * C + 32)
///
/// A CSD constant multiplier computes ``a * x`` from ``x <<< p`` terms, where
/// the constant ``a`` has only ``nnz`` non-zero digits (``nnz - 1`` adders).
/// Since ``9/5 = 1.8`` is not a dyadic rational, the demo searches for a
/// fixed-point approximation ``a / 2**k`` and then emits
///
///     F = (a * C + 32 * 2**k + 2**(k-1)) >> k
///
/// using csd::generate_csd_multiplier for ``a * C``. The final add folds the
/// ``+32`` offset and the rounding term into one constant.
///
/// Usage:
///
///     example_temperature_c_to_f [output-directory]
///
/// It prints the nnz sweep, writes ``temperature_c_to_f.v`` and
/// ``temperature_c_to_f_tb.v`` into the output directory (the current
/// directory by default), and simulates the testbench with Icarus Verilog when
/// ``iverilog``/``vvp`` are available.

#include <algorithm>
#include <cmath>
#include <csd/csd.hpp>
#include <csd/csd_multiplier.hpp>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <tuple>

#include "example_common.hpp"

namespace {

    constexpr int C_MIN = -9;
    constexpr int C_MAX = 30;
    constexpr int MAX_NNZ = 6;
    constexpr int K_MAX = 12;
    constexpr int SEARCH_WINDOW = 64;
    constexpr int INPUT_WIDTH = 8;
    constexpr int READINGS = C_MAX - C_MIN + 1;

    /// @brief One candidate fixed-point approximation of 9/5
    struct Approximation {
        int budget;        ///< Maximum number of non-zero digits
        int coefficient;   ///< Integer CSD coefficient ``a``
        int scale;         ///< Number of fractional bits ``k``
        std::string csd;   ///< CSD string of ``a``
        double max_error;  ///< Maximum pre-rounding error
        int mismatches;    ///< Number of wrong Fahrenheit readings
    };

    struct SearchResult {
        std::map<int, Approximation> exact;        ///< Best exact per budget
        std::map<int, Approximation> best_effort;  ///< Best effort per budget
    };

    /// @brief Return the correctly rounded Fahrenheit reading
    auto ideal_display(int celsius) -> int { return (18 * celsius + 325) / 10; }

    /// @brief Floor division by a power of two (matches Python's ``>>``)
    auto asr(int numerator, int scale) -> int {
        auto const divisor = 1 << scale;
        if (numerator >= 0) {
            return numerator / divisor;
        }
        return -((-numerator + divisor - 1) / divisor);
    }

    /// @brief Evaluate the fixed-point datapath built by the generated Verilog
    auto hardware_display(int celsius, int coefficient, int scale) -> int {
        auto const offset = 32 * (1 << scale) + ((scale != 0) ? (1 << (scale - 1)) : 0);
        return asr(coefficient * celsius + offset, scale);
    }

    /// @brief Measure an approximation against the ideal display
    auto evaluate(int coefficient, int scale) -> std::pair<double, int> {
        auto const ratio = static_cast<double>(coefficient) / static_cast<double>(1 << scale);
        auto max_error = 0.0;
        auto mismatches = 0;
        for (auto celsius = C_MIN; celsius <= C_MAX; ++celsius) {
            max_error = std::max(max_error,
                                 std::fabs(ratio * static_cast<double>(celsius) - 1.8 * celsius));
            if (hardware_display(celsius, coefficient, scale) != ideal_display(celsius)) {
                ++mismatches;
            }
        }
        return {max_error, mismatches};
    }

    /// @brief Sweep scale and coefficient for every nnz budget
    auto search() -> SearchResult {
        SearchResult result;
        for (auto budget = 1; budget <= MAX_NNZ; ++budget) {
            std::optional<Approximation> exact_candidate;
            std::optional<Approximation> effort_candidate;
            for (auto scale = 0; scale <= K_MAX; ++scale) {
                auto const target = 1.8 * static_cast<double>(1 << scale);
                auto const rounded = static_cast<int>(std::lround(target));
                auto const low = std::max(1, rounded - SEARCH_WINDOW);
                auto const high = rounded + SEARCH_WINDOW;
                for (auto coefficient = low; coefficient <= high; ++coefficient) {
                    auto const csd = csd::to_csd_i(coefficient);
                    if (example::count_nnz(csd) > budget) {
                        continue;
                    }
                    auto const [max_error, mismatches] = evaluate(coefficient, scale);
                    Approximation const candidate{budget, coefficient, scale,
                                                  csd,    max_error,   mismatches};
                    if (mismatches == 0
                        && (!exact_candidate
                            || std::make_tuple(max_error, scale, coefficient) < std::make_tuple(
                                   exact_candidate->max_error, exact_candidate->scale,
                                   exact_candidate->coefficient))) {
                        exact_candidate = candidate;
                    }
                    if (!effort_candidate
                        || std::make_tuple(mismatches, max_error, scale, coefficient)
                               < std::make_tuple(
                                   effort_candidate->mismatches, effort_candidate->max_error,
                                   effort_candidate->scale, effort_candidate->coefficient)) {
                        effort_candidate = candidate;
                    }
                }
            }
            if (exact_candidate) {
                result.exact.emplace(budget, *exact_candidate);
            }
            if (effort_candidate) {
                result.best_effort.emplace(budget, *effort_candidate);
            }
        }
        return result;
    }

    /// @brief Build the multiplier plus the temperature converter top module
    auto build_verilog(const Approximation& approx) -> std::string {
        auto const max_power = static_cast<int>(approx.csd.size()) - 1;
        auto const multiplier = csd::generate_csd_multiplier(approx.csd, INPUT_WIDTH, max_power);
        auto const product_width = INPUT_WIDTH + max_power;
        auto const offset
            = 32 * (1 << approx.scale) + ((approx.scale != 0) ? (1 << (approx.scale - 1)) : 0);

        std::ostringstream top;
        top << "\nmodule temperature_c_to_f (\n"
            << "    input  signed [" << (INPUT_WIDTH - 1) << ":0] celsius,\n"
            << "    output signed [7:0] fahrenheit\n"
            << ");\n\n"
            << "    wire signed [" << (product_width - 1) << ":0] product;\n"
            << "    csd_multiplier mul (.x(celsius), .result(product));\n\n"
            << "    // 32 * 2**k (the +32 offset) plus 2**(k-1) (round to nearest)\n"
            << "    localparam signed [15:0] OFFSET = 16'sd" << offset << ";\n"
            << "    wire signed [15:0] rounded = product + OFFSET;\n\n"
            << "    assign fahrenheit = rounded >>> " << approx.scale << ";\n"
            << "endmodule\n";
        return multiplier + top.str();
    }

    /// @brief Build a self-checking testbench for the whole Celsius range
    auto build_testbench() -> std::string {
        std::ostringstream tb;
        tb << "\nmodule tb;\n"
           << "    reg signed [" << (INPUT_WIDTH - 1) << ":0] celsius;\n"
           << "    wire signed [7:0] fahrenheit;\n"
           << "    integer i;\n"
           << "    integer expected;\n"
           << "    integer errors;\n\n"
           << "    temperature_c_to_f dut (.celsius(celsius), .fahrenheit(fahrenheit));\n\n"
           << "    initial begin\n"
           << "        errors = 0;\n"
           << "        for (i = " << C_MIN << "; i <= " << C_MAX << "; i = i + 1) begin\n"
           << "            celsius = i;\n"
           << "            #1;\n"
           << "            expected = (18 * i + 325) / 10;\n"
           << "            if (fahrenheit !== expected) begin\n"
           << "                errors = errors + 1;\n"
           << "                $display(\"MISMATCH c=%0d f=%0d expected=%0d\", celsius, "
              "fahrenheit, expected);\n"
           << "            end\n"
           << "        end\n"
           << "        if (errors == 0)\n"
           << "            $display(\"PASS: all " << READINGS
           << " readings match round(9/5*C+32)\");\n"
           << "        else\n"
           << "            $fatal(1, \"FAIL: %0d mismatches\", errors);\n"
           << "        $finish;\n"
           << "    end\n"
           << "endmodule\n";
        return tb.str();
    }

    void print_analysis(const SearchResult& result, const Approximation& chosen) {
        std::cout << "Celsius -> Fahrenheit with a CSD constant multiplier\n";
        std::cout << "input range: " << C_MIN << " .. " << C_MAX
                  << " degC,  output: integer degF\n\n";
        std::cout << "nnz budget | coefficient | scale | CSD          | max |error| | "
                     "wrong readings\n";
        std::cout << "-----------+-------------+-------+--------------+-------------+----"
                     "-----------\n";
        for (auto budget = 1; budget <= MAX_NNZ; ++budget) {
            auto const exact_it = result.exact.find(budget);
            auto const is_exact = exact_it != result.exact.end();
            auto const& candidate = is_exact ? exact_it->second : result.best_effort.at(budget);
            auto const* label = is_exact ? "exact" : "best effort";
            std::cout << std::right << std::setw(10) << budget << " | " << std::setw(11)
                      << candidate.coefficient << " | " << std::setw(5) << candidate.scale << " | "
                      << std::left << std::setw(12) << candidate.csd << std::right << " | "
                      << std::fixed << std::setprecision(6) << std::setw(11) << candidate.max_error
                      << " | " << std::setw(2) << candidate.mismatches << "/40  " << label << "\n";
        }
        std::cout << "\n";

        std::cout << "minimum nnz for exact 1 degF display: " << chosen.budget
                  << " (a=" << chosen.coefficient << ", k=" << chosen.scale << ")\n";
        std::cout << "  a/2**k = " << chosen.coefficient << "/" << (1 << chosen.scale) << " = "
                  << std::fixed << std::setprecision(8)
                  << (static_cast<double>(chosen.coefficient)
                      / static_cast<double>(1 << chosen.scale))
                  << " (9/5 = 1.8)\n";
        std::cout << "  CSD " << chosen.csd << ": " << chosen.budget << " non-zero digits -> "
                  << (chosen.budget - 1) << " adders\n";
        auto const offset
            = 32 * (1 << chosen.scale) + ((chosen.scale != 0) ? (1 << (chosen.scale - 1)) : 0);
        std::cout << "  datapath: F = (" << chosen.coefficient << "*C + " << offset << ") >>> "
                  << chosen.scale << "\n";
        std::cout << "  total adders: " << (chosen.budget - 1) << " (multiply) + 1 "
                  << "(offset/rounding) = " << chosen.budget << "\n\n";

        if (chosen.budget > 3) {
            auto const& three = result.best_effort.at(3);
            std::cout << "for comparison, 3 nnz (" << three.csd << ", " << three.coefficient << "/"
                      << (1 << three.scale) << ") misses " << three.mismatches
                      << "/40 readings by 1 degF\n\n";
        }
    }

}  // namespace

auto main(int argc, char** argv) -> int {
    auto const out_dir = std::filesystem::path(argc > 1 ? argv[1] : ".");

    auto const result = search();
    auto const& chosen = result.exact.begin()->second;
    print_analysis(result, chosen);

    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);

    auto const dut = out_dir / "temperature_c_to_f.v";
    auto const testbench = out_dir / "temperature_c_to_f_tb.v";
    example::write_file(dut, build_verilog(chosen));
    example::write_file(testbench, build_testbench());
    std::cout << "wrote " << dut.filename().string() << " and " << testbench.filename().string()
              << "\n";
    std::cout.flush();

    return example::simulate(dut, testbench, false) ? 0 : 1;
}
