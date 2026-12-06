/// @file gaussian_blur_csd.cpp
/// @brief CSD multiplier demo: a separable 7-tap Gaussian blur filter
///
/// This is the C++ port of ``csdigit/examples/gaussian_blur_csd.py``.
///
/// The blur kernel is a 7-tap Gaussian with ``sigma = 2`` and an integer scale
/// of ``1024``. The exact kernel is ``[72, 134, 195, 222, 195, 134, 72]``; its
/// coefficients sum to 1024. A separable 2D blur applies this 1D kernel
/// horizontally and vertically, so the 1D adder cost is paid twice.
///
/// For an 8-bit image, the worst-case pre-round output error of a CSD
/// approximation is
///
///     255 * max(P, N) / 1024,
///
/// where ``P`` and ``N`` are the sums of the positive and negative coefficient
/// errors over the full kernel. The demo searches, within a +/-32 coefficient
/// window around the exact kernel, for the minimum total NNZ under two error
/// targets:
///
/// * ``0.5`` LSB: 18 NNZ, worst-case error 0.498 LSB;
/// * ``1.0`` LSB: 16 NNZ, worst-case error 0.996 LSB.
///
/// Usage:
///
///     example_gaussian_blur_csd [output-directory]
///
/// It writes ``gaussian_blur_1d.v`` and ``gaussian_blur_1d_tb.v`` into the
/// output directory (the current directory by default) and simulates them with
/// Icarus Verilog when available.

#include <algorithm>
#include <array>
#include <cmath>
#include <csd/csd.hpp>
#include <csd/csd_multiplier.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

#include "example_common.hpp"

namespace {

    constexpr int SCALE = 1024;
    constexpr int INPUT_WIDTH = 11;
    constexpr int SEARCH_WINDOW = 32;
    constexpr std::array<int, 4> EXACT_INDEPENDENT{222, 195, 134, 72};

    using Kernel4 = std::array<int, 4>;
    using Kernel7 = std::array<int, 7>;
    using Pixels = std::array<int, 7>;

    /// @brief One symmetric CSD kernel approximation
    ///
    /// The independent coefficients are ``(center, +-1, +-2, +-3)``; the full
    /// kernel is ``(a3, a2, a1, a0, a1, a2, a3)``.
    struct Approximation {
        double target_lsb;
        Kernel4 independent;
        Kernel4 weights;
        int positive_error;
        int negative_error;

        /// @brief Return the seven coefficients in image order
        auto full_kernel() const -> Kernel7 {
            return {independent[3], independent[2], independent[1], independent[0],
                    independent[1], independent[2], independent[3]};
        }

        /// @brief Return the NNZ of the full seven-tap kernel
        auto total_nnz() const -> int {
            return weights[0] + 2 * (weights[1] + weights[2] + weights[3]);
        }

        /// @brief Return the worst-case pre-round error in output LSBs
        auto worst_error_lsb() const -> double {
            return 255.0 * std::max(positive_error, negative_error) / SCALE;
        }

        /// @brief Return the adders inside the four coefficient multipliers
        auto coefficient_adders() const -> int {
            return (weights[0] - 1) + (weights[1] - 1) + (weights[2] - 1) + (weights[3] - 1);
        }

        /// @brief Return the adders in the symmetric 1D pass
        auto one_dimensional_adders() const -> int { return 3 + coefficient_adders() + 3 + 1; }

        /// @brief Return the arithmetic cells in the separable 2D filter
        auto two_dimensional_adders() const -> int { return 2 * one_dimensional_adders(); }
    };

    struct ErrorBound {
        int positive;
        int negative;
        double lsb;
    };

    /// @brief Expand a symmetric independent kernel to seven taps
    auto full_kernel(const Kernel4& independent) -> Kernel7 {
        return {independent[3], independent[2], independent[1], independent[0],
                independent[1], independent[2], independent[3]};
    }

    /// @brief Compute the exact worst-case convolution error
    auto worst_error_lsb(const Kernel4& independent) -> ErrorBound {
        auto const d0 = independent[0] - EXACT_INDEPENDENT[0];
        auto const d1 = independent[1] - EXACT_INDEPENDENT[1];
        auto const d2 = independent[2] - EXACT_INDEPENDENT[2];
        auto const d3 = independent[3] - EXACT_INDEPENDENT[3];
        Kernel7 const deltas{d3, d2, d1, d0, d1, d2, d3};

        auto positive = 0;
        auto negative = 0;
        for (auto const delta : deltas) {
            if (delta > 0) {
                positive += delta;
            } else if (delta < 0) {
                negative -= delta;
            }
        }
        return {positive, negative, 255.0 * std::max(positive, negative) / SCALE};
    }

    /// @brief Return the exact, sum-normalized integer Gaussian kernel
    auto exact_approximation() -> Approximation {
        Kernel4 weights{};
        for (std::size_t i = 0; i < weights.size(); ++i) {
            weights[i] = example::count_nnz(csd::to_csd_i(EXACT_INDEPENDENT[i]));
        }
        return {0.0, EXACT_INDEPENDENT, weights, 0, 0};
    }

    /// @brief Find the minimum-NNZ kernel under a worst-case error target
    auto search(double target_lsb) -> std::optional<Approximation> {
        std::optional<Approximation> best;
        for (auto a0 = EXACT_INDEPENDENT[0] - SEARCH_WINDOW;
             a0 <= EXACT_INDEPENDENT[0] + SEARCH_WINDOW; ++a0) {
            for (auto a1 = EXACT_INDEPENDENT[1] - SEARCH_WINDOW;
                 a1 <= EXACT_INDEPENDENT[1] + SEARCH_WINDOW; ++a1) {
                for (auto a2 = EXACT_INDEPENDENT[2] - SEARCH_WINDOW;
                     a2 <= EXACT_INDEPENDENT[2] + SEARCH_WINDOW; ++a2) {
                    auto const remainder = SCALE - a0 - 2 * a1 - 2 * a2;
                    if (remainder % 2 != 0) {
                        continue;
                    }
                    auto const a3 = remainder / 2;
                    if (a3 <= 0 || std::abs(a3 - EXACT_INDEPENDENT[3]) > SEARCH_WINDOW) {
                        continue;
                    }
                    Kernel4 const independent{a0, a1, a2, a3};
                    auto const err = worst_error_lsb(independent);
                    if (err.lsb >= target_lsb) {
                        continue;
                    }
                    Kernel4 weights{};
                    for (std::size_t i = 0; i < weights.size(); ++i) {
                        weights[i] = example::count_nnz(csd::to_csd_i(independent[i]));
                    }
                    Approximation const candidate{target_lsb, independent, weights, err.positive,
                                                  err.negative};
                    if (!best
                        || std::make_tuple(candidate.total_nnz(), candidate.worst_error_lsb(),
                                           candidate.independent)
                               < std::make_tuple(best->total_nnz(), best->worst_error_lsb(),
                                                 best->independent)) {
                        best = candidate;
                    }
                }
            }
        }
        return best;
    }

    /// @brief Generate and rename one CSD multiplier module
    auto multiplier_module(int coefficient) -> std::string {
        auto const csd_str = csd::to_csd_i(coefficient);
        auto module = csd::generate_csd_multiplier(csd_str, INPUT_WIDTH,
                                                   static_cast<int>(csd_str.size()) - 1);
        auto const needle = std::string("module csd_multiplier");
        auto const pos = module.find(needle);
        if (pos != std::string::npos) {
            module.replace(pos, needle.size(), "module csd_mult_" + std::to_string(coefficient));
        }
        return module;
    }

    /// @brief Build the symmetric 1D Gaussian filter and its multipliers
    auto build_verilog(const Approximation& approx) -> std::string {
        auto const a0 = approx.independent[0];
        auto const a1 = approx.independent[1];
        auto const a2 = approx.independent[2];
        auto const a3 = approx.independent[3];

        std::map<int, int> widths;
        for (auto const coefficient : {a0, a1, a2, a3}) {
            auto const csd_str = csd::to_csd_i(coefficient);
            widths[coefficient] = INPUT_WIDTH + static_cast<int>(csd_str.size()) - 1;
        }

        std::string multipliers;
        for (auto const coefficient : {a3, a2, a1, a0}) {
            if (!multipliers.empty()) {
                multipliers += "\n";
            }
            multipliers += multiplier_module(coefficient);
        }

        std::ostringstream top;
        top << "\nmodule gaussian_blur_1d (\n"
            << "    input  [7:0] x0, x1, x2, x3, x4, x5, x6,\n"
            << "    output [7:0] y\n"
            << ");\n"
            << "    wire signed [10:0] s3 = x0 + x6;\n"
            << "    wire signed [10:0] s2 = x1 + x5;\n"
            << "    wire signed [10:0] s1 = x2 + x4;\n"
            << "    wire signed [10:0] s0 = x3;\n\n"
            << "    wire signed [" << (widths[a3] - 1) << ":0] p3_raw;\n"
            << "    wire signed [" << (widths[a2] - 1) << ":0] p2_raw;\n"
            << "    wire signed [" << (widths[a1] - 1) << ":0] p1_raw;\n"
            << "    wire signed [" << (widths[a0] - 1) << ":0] p0_raw;\n\n"
            << "    csd_mult_" << a3 << " m3 (.x(s3), .result(p3_raw));\n"
            << "    csd_mult_" << a2 << " m2 (.x(s2), .result(p2_raw));\n"
            << "    csd_mult_" << a1 << " m1 (.x(s1), .result(p1_raw));\n"
            << "    csd_mult_" << a0 << " m0 (.x(s0), .result(p0_raw));\n\n"
            << "    wire signed [18:0] p3 = p3_raw;\n"
            << "    wire signed [18:0] p2 = p2_raw;\n"
            << "    wire signed [18:0] p1 = p1_raw;\n"
            << "    wire signed [18:0] p0 = p0_raw;\n"
            << "    wire signed [18:0] total = p3 + p2 + p1 + p0;\n"
            << "    wire signed [18:0] rounded = (total + 19'sd512) >>> 10;\n\n"
            << "    assign y = rounded[7:0];\n"
            << "endmodule\n";
        return multipliers + top.str();
    }

    /// @brief Evaluate the integer convolution and round to the nearest output
    auto expected_value(const Kernel7& kernel, const Pixels& pixels) -> int {
        auto sum = 0;
        for (std::size_t i = 0; i < kernel.size(); ++i) {
            sum += kernel[i] * pixels[i];
        }
        return (sum + SCALE / 2) >> 10;
    }

    /// @brief Minimal CPython-compatible MT19937 (seed 42) for stable vectors
    ///
    /// ``random.Random(42).randrange(256)`` uses ``getrandbits(9)`` with
    /// rejection sampling. Reproducing that exactly keeps the generated
    /// testbench byte-identical to the Python demo.
    class PyRandom {
      public:
        explicit PyRandom(std::uint32_t seed) {
            init_genrand(19650218U);
            std::array<std::uint32_t, 1> const key{seed};
            std::size_t i = 1;
            std::size_t j = 0;
            auto k = std::max<std::size_t>(N, key.size());
            for (; k != 0; --k) {
                mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1664525U)) + key[j]
                         + static_cast<std::uint32_t>(j);
                ++i;
                ++j;
                if (i >= N) {
                    mt_[0] = mt_[N - 1];
                    i = 1;
                }
                if (j >= key.size()) {
                    j = 0;
                }
            }
            for (k = N - 1; k != 0; --k) {
                mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1566083941U))
                         - static_cast<std::uint32_t>(i);
                ++i;
                if (i >= N) {
                    mt_[0] = mt_[N - 1];
                    i = 1;
                }
            }
            mt_[0] = 0x80000000U;
            mti_ = N;
        }

        auto next_u32() -> std::uint32_t {
            static constexpr std::uint32_t MATRIX_A = 0x9908b0dfU;
            static constexpr std::uint32_t UPPER_MASK = 0x80000000U;
            static constexpr std::uint32_t LOWER_MASK = 0x7fffffffU;
            if (mti_ >= N) {
                std::size_t kk = 0;
                for (; kk < N - M; ++kk) {
                    auto const y = (mt_[kk] & UPPER_MASK) | (mt_[kk + 1] & LOWER_MASK);
                    mt_[kk] = mt_[kk + M] ^ (y >> 1) ^ ((y & 1U) != 0U ? MATRIX_A : 0U);
                }
                for (; kk < N - 1; ++kk) {
                    auto const y = (mt_[kk] & UPPER_MASK) | (mt_[kk + 1] & LOWER_MASK);
                    mt_[kk] = mt_[kk - (N - M)] ^ (y >> 1) ^ ((y & 1U) != 0U ? MATRIX_A : 0U);
                }
                auto const y = (mt_[N - 1] & UPPER_MASK) | (mt_[0] & LOWER_MASK);
                mt_[N - 1] = mt_[M - 1] ^ (y >> 1) ^ ((y & 1U) != 0U ? MATRIX_A : 0U);
                mti_ = 0;
            }
            auto y = mt_[mti_++];
            y ^= (y >> 11);
            y ^= (y << 7) & 0x9d2c5680U;
            y ^= (y << 15) & 0xefc60000U;
            y ^= (y >> 18);
            return y;
        }

        /// @brief Equivalent to Python's ``random.randrange(256)``
        auto randrange_256() -> int {
            for (;;) {
                auto const r = next_u32() >> 23;  // getrandbits(9)
                if (r < 256U) {
                    return static_cast<int>(r);
                }
            }
        }

      private:
        static constexpr std::size_t N = 624;
        static constexpr std::size_t M = 397;

        void init_genrand(std::uint32_t seed) {
            mt_[0] = seed;
            for (std::size_t i = 1; i < N; ++i) {
                mt_[i] = 1812433253U * (mt_[i - 1] ^ (mt_[i - 1] >> 30))
                         + static_cast<std::uint32_t>(i);
            }
            mti_ = N;
        }

        std::array<std::uint32_t, N> mt_{};
        std::size_t mti_ = N;
    };

    /// @brief Return edge cases and deterministic random 8-bit vectors
    auto test_vectors() -> std::vector<Pixels> {
        std::vector<Pixels> vectors{
            {0, 0, 0, 0, 0, 0, 0},
            {255, 255, 255, 255, 255, 255, 255},
            {128, 128, 128, 128, 128, 128, 128},
            {0, 255, 0, 255, 0, 255, 0},
            {255, 0, 255, 0, 255, 0, 255},
            {0, 0, 0, 255, 0, 0, 0},
            {0, 0, 255, 0, 255, 0, 0},
            {255, 0, 0, 0, 0, 0, 255},
        };
        PyRandom rng(42);
        for (auto n = 0; n < 24; ++n) {
            Pixels pixels{};
            for (auto& pixel : pixels) {
                pixel = rng.randrange_256();
            }
            vectors.push_back(pixels);
        }
        return vectors;
    }

    /// @brief Build a self-checking testbench for the 1D filter
    auto build_testbench(const Approximation& approx) -> std::string {
        auto const kernel = approx.full_kernel();
        auto const vectors = test_vectors();

        std::ostringstream checks;
        for (auto const& pixels : vectors) {
            checks << "        check(8'd" << pixels[0] << ", 8'd" << pixels[1] << ", 8'd"
                   << pixels[2] << ", 8'd" << pixels[3] << ", 8'd" << pixels[4] << ", 8'd"
                   << pixels[5] << ", 8'd" << pixels[6] << ", 8'd" << expected_value(kernel, pixels)
                   << ");\n";
        }

        std::ostringstream tb;
        tb << "\nmodule tb;\n"
           << "    reg  [7:0] x0, x1, x2, x3, x4, x5, x6;\n"
           << "    wire [7:0] y;\n\n"
           << "    gaussian_blur_1d dut (\n"
           << "        .x0(x0), .x1(x1), .x2(x2), .x3(x3),\n"
           << "        .x4(x4), .x5(x5), .x6(x6), .y(y)\n"
           << "    );\n\n"
           << "    task check;\n"
           << "        input [7:0] v0, v1, v2, v3, v4, v5, v6;\n"
           << "        input [7:0] expected;\n"
           << "        begin\n"
           << "            x0 = v0; x1 = v1; x2 = v2; x3 = v3;\n"
           << "            x4 = v4; x5 = v5; x6 = v6;\n"
           << "            #1;\n"
           << "            if (y !== expected) begin\n"
           << "                $display(\"MISMATCH "
              "x=%0d,%0d,%0d,%0d,%0d,%0d,%0d y=%0d expected=%0d\",\n"
           << "                         v0, v1, v2, v3, v4, v5, v6, y, expected);\n"
           << "                $fatal(1, \"Gaussian blur RTL mismatch\");\n"
           << "            end\n"
           << "        end\n"
           << "    endtask\n\n"
           << "    initial begin\n"
           << checks.str() << "        $display(\"PASS: all " << vectors.size()
           << " vectors match the CSD kernel\");\n"
           << "        $finish;\n"
           << "    end\n"
           << "endmodule\n";
        return tb.str();
    }

    /// @brief Format an array like a Python tuple, e.g. ``(222, 195, 134, 72)``
    template <typename T, std::size_t N> auto format_tuple(const std::array<T, N>& values)
        -> std::string {
        std::ostringstream out;
        out << '(';
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i != 0) {
                out << ", ";
            }
            out << values[i];
        }
        out << ')';
        return out.str();
    }

    void print_analysis(const Approximation& exact, const Approximation& one_lsb,
                        const Approximation& half_lsb) {
        auto const exact_kernel = full_kernel(EXACT_INDEPENDENT);
        Kernel7 weights{};
        for (std::size_t i = 0; i < weights.size(); ++i) {
            weights[i] = example::count_nnz(csd::to_csd_i(exact_kernel[i]));
        }
        auto const kernel_sum = [&] {
            auto total = 0;
            for (auto const value : exact_kernel) {
                total += value;
            }
            return total;
        }();

        std::cout << "7-tap Gaussian blur: sigma=2.0, scale=1024, 8-bit pixels\n";
        std::cout << "search window: +/-" << SEARCH_WINDOW
                  << " coefficients around the exact kernel\n";
        std::cout << "exact kernel: " << format_tuple(exact_kernel) << "  (sum=" << kernel_sum
                  << ")\n";
        std::cout << "exact full CSD weights: " << format_tuple(weights) << "\n\n";
        std::cout << "target    coefficients (center first)  weights        NNZ  "
                     "pre-round err  adders 1D/2D  direct 1D/2D\n";
        std::cout << "---------+------------------------------+--------------+----"
                     "+------------+-----------+-------------\n";
        for (auto const& [label, approx] :
             std::initializer_list<std::pair<const char*, const Approximation*>>{
                 {"exact", &exact}, {"<=1 LSB", &one_lsb}, {"<0.5 LSB", &half_lsb}}) {
            std::cout << std::left << std::setw(8) << label << std::right << " | " << std::left
                      << std::setw(28) << format_tuple(approx->independent) << std::right << " | "
                      << std::left << std::setw(12) << format_tuple(approx->weights) << std::right
                      << " | " << std::setw(2) << approx->total_nnz() << " | " << std::fixed
                      << std::setprecision(6) << std::setw(10) << approx->worst_error_lsb() << " | "
                      << std::setw(3) << approx->one_dimensional_adders() << "/" << std::left
                      << std::setw(3) << approx->two_dimensional_adders() << std::right << " | "
                      << std::setw(3) << approx->total_nnz() << "/" << std::left << std::setw(3)
                      << (2 * approx->total_nnz()) << std::right << "\n";
        }
        std::cout << "\nThe direct column is the non-symmetric form: coefficient adders "
                     "+ 6 product adds + 1 round.\n";
        std::cout << "The 2D counts exclude line-buffer registers.\n";

        auto const half_kernel = half_lsb.full_kernel();
        auto const observed = [&] {
            auto worst = 0;
            for (auto const& pixels : test_vectors()) {
                worst = std::max(worst, std::abs(expected_value(half_kernel, pixels)
                                                 - expected_value(exact_kernel, pixels)));
            }
            return worst;
        }();
        std::cout << "observed rounded difference vs exact Gaussian on test vectors: " << observed
                  << " LSB\n";
        std::cout << "The 0.498 LSB bound is pre-round; near a boundary the rounded "
                     "result can differ by 1.\n\n";
        std::cout << "chosen RTL: target <0.5 LSB, coefficients "
                  << format_tuple(half_lsb.independent) << ", NNZ=" << half_lsb.total_nnz()
                  << ", error=" << std::fixed << std::setprecision(6) << half_lsb.worst_error_lsb()
                  << " LSB\n";
    }

}  // namespace

auto main(int argc, char** argv) -> int {
    auto const out_dir = std::filesystem::path(argc > 1 ? argv[1] : ".");

    auto const exact = exact_approximation();
    auto const one_lsb = search(1.0);
    auto const half_lsb = search(0.5);
    if (!one_lsb || !half_lsb) {
        std::cerr << "kernel search failed\n";
        return 1;
    }
    print_analysis(exact, *one_lsb, *half_lsb);

    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);

    auto const dut = out_dir / "gaussian_blur_1d.v";
    auto const testbench = out_dir / "gaussian_blur_1d_tb.v";
    example::write_file(dut, build_verilog(*half_lsb));
    example::write_file(testbench, build_testbench(*half_lsb));
    std::cout << "wrote " << dut.filename().string() << " and " << testbench.filename().string()
              << "\n";
    std::cout.flush();

    return example::simulate(dut, testbench, true) ? 0 : 1;
}
