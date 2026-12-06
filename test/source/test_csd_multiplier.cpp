/// @file test_csd_multiplier.cpp
/// @brief Unit tests for CSD multiplier Verilog code generation
///
/// Tests the Verilog code generation from CSD representations:
/// - Basic structural tests (valid modules, endmodule boundaries)
/// - LCSRe optimization (repeated pattern detection and sharing)
/// - Cross-CSE optimization (patterns shared across multiple coefficients)
/// - Edge cases: all zeros, single non-zero, invalid inputs, width mismatches

#include <doctest/doctest.h>

#include <csd/csd_multiplier.hpp>
#include <stdexcept>
#include <string>

using namespace csd;

namespace {
    template <typename F> auto error_message_of(F&& thunk) -> std::string {
        try {
            thunk();
        } catch (const std::invalid_argument& e) {
            return e.what();
        } catch (...) {
            return "<wrong exception type>";
        }
        return "<no exception>";
    }
}  // namespace

// ---------------------------------------------------------------------------
// Basic structural tests
// ---------------------------------------------------------------------------

TEST_CASE("csd_multiplier basic valid") {
    auto v = generate_csd_multiplier("+0-", 8, 2);
    CHECK(v.find("module csd_multiplier") != std::string::npos);
    CHECK(v.find("endmodule") != std::string::npos);
    CHECK(v.find("input signed [7:0] x") != std::string::npos);
    CHECK(v.find("output signed [9:0] result") != std::string::npos);
    CHECK(v.find("assign result = x_shift2 - x_shift0") != std::string::npos);
}

TEST_CASE("csd_multiplier positive only") {
    auto v = generate_csd_multiplier("+0+", 4, 2);
    CHECK(v.find("assign result = x_shift2 + x_shift0") != std::string::npos);
}

TEST_CASE("csd_multiplier negative only") {
    // Leading minus must be preserved
    auto v = generate_csd_multiplier("-0-", 8, 2);
    CHECK(v.find("assign result = -x_shift2 - x_shift0") != std::string::npos);
}

TEST_CASE("csd_multiplier all zeros") {
    auto v = generate_csd_multiplier("000", 8, 2);
    CHECK(v.find("assign result = 0;") != std::string::npos);
    CHECK(v.find("x_shift") == std::string::npos);
}

TEST_CASE("csd_multiplier single non-zero") {
    auto v = generate_csd_multiplier("+00", 8, 2);
    CHECK(v.find("assign result") != std::string::npos);
    CHECK(v.find("x_shift2") != std::string::npos);
}

TEST_CASE("csd_multiplier invalid chars") {
    CHECK_THROWS_AS(generate_csd_multiplier("123", 8, 2), std::invalid_argument);
}

TEST_CASE("csd_multiplier invalid length") {
    CHECK_THROWS_AS(generate_csd_multiplier("+0-", 8, 3), std::invalid_argument);
}

// ---------------------------------------------------------------------------
// LCSRe optimization tests
// ---------------------------------------------------------------------------

TEST_CASE("csd_multiplier flat when pattern nnz is 1") {
    // "+0" has only 1 non-zero digit - should NOT be optimized
    auto v = generate_csd_multiplier("+00-00+0", 8, 7);
    CHECK(v.find("_pat") == std::string::npos);
    CHECK(v.find("x_shift7 - x_shift4 + x_shift1") != std::string::npos);
}

TEST_CASE("csd_multiplier double repeat optimization") {
    // +0-0+0-0: repeated "+0-0" (2 nnz) at positions 0 and 4
    auto v = generate_csd_multiplier("+0-0+0-0", 8, 7);
    CHECK(v.find("_pat") != std::string::npos);
    CHECK(v.find("_pat = x_shift7 - x_shift5") != std::string::npos);
    CHECK(v.find("(_pat >>> 4)") != std::string::npos);
    CHECK(v.find("LCSRe") != std::string::npos);
}

TEST_CASE("csd_multiplier triple repeat optimization") {
    // +0-0+0-0+0-0: repeated "+0-0" at positions 0, 4, 8
    auto v = generate_csd_multiplier("+0-0+0-0+0-0", 8, 11);
    CHECK(v.find("_pat") != std::string::npos);
    CHECK(v.find("(_pat >>> 4)") != std::string::npos);
    CHECK(v.find("(_pat >>> 8)") != std::string::npos);
}

TEST_CASE("csd_multiplier longer pattern repeat") {
    // +00-00+00-00: repeated "+00-00" (2 nnz, 5 chars) at positions 0 and 6
    auto v = generate_csd_multiplier("+00-00+00-00", 8, 11);
    CHECK(v.find("_pat") != std::string::npos);
    CHECK(v.find("_pat = x_shift11 - x_shift8") != std::string::npos);
    CHECK(v.find("(_pat >>> 6)") != std::string::npos);
}

TEST_CASE("csd_multiplier leading minus no optimization") {
    // CSD starting with '-' and no repeated pattern
    auto v = generate_csd_multiplier("-0-", 8, 2);
    CHECK(v.find("_pat") == std::string::npos);
    CHECK(v.find("-x_shift2 - x_shift0") != std::string::npos);
}

TEST_CASE("csd_multiplier pattern with leading minus") {
    // Repeated pattern starting with '-': -0+0-0+0
    auto v = generate_csd_multiplier("-0+0-0+0", 8, 7);
    CHECK(v.find("_pat") != std::string::npos);
    CHECK(v.find("_pat = -x_shift7 + x_shift5") != std::string::npos);
    CHECK(v.find("(_pat >>> 4)") != std::string::npos);
}

TEST_CASE("csd_multiplier no optimization for single occurrence") {
    // CSD with unique pattern throughout - no repeat = flat
    auto v = generate_csd_multiplier("+0-+00-0", 8, 7);
    CHECK(v.find("_pat") == std::string::npos);
}

TEST_CASE("csd_multiplier pat wire width matches output") {
    // output_width = 8 + 7 = 15, so wire signed [14:0]
    auto v = generate_csd_multiplier("+0-0+0-0", 8, 7);
    CHECK(v.find("[14:0] _pat") != std::string::npos);
}

TEST_CASE("csd_multiplier repeat with trailing gap") {
    // Repeated pattern followed by non-repeating suffix
    auto v = generate_csd_multiplier("+0-0+0-0+0", 8, 9);
    CHECK(v.find("_pat") != std::string::npos);
    CHECK(v.find("(_pat >>> 4)") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Edge cases
// ---------------------------------------------------------------------------

TEST_CASE("csd_multiplier very short CSD") {
    // Length-1 CSD
    auto v = generate_csd_multiplier("+", 8, 0);
    CHECK(v.find("assign result = x_shift0") != std::string::npos);
}

TEST_CASE("csd_multiplier all minus signs") {
    auto v = generate_csd_multiplier("---", 8, 2);
    CHECK(v.find("_pat") == std::string::npos);  // pattern has 3 nnz but
                                                 // no repeat of same substring
}

TEST_CASE("csd_multiplier always has proper module boundaries") {
    auto v = generate_csd_multiplier("+0-0+0-0", 8, 7);
    // Must start with module and end with endmodule
    CHECK(v.find("\nmodule csd_multiplier") != std::string::npos);
    CHECK(v.find("endmodule\n") != std::string::npos);
}

TEST_CASE("csd_multiplier lcsre comment present when optimized") {
    auto v = generate_csd_multiplier("+0-0+0-0", 8, 7);
    CHECK(v.find("LCSRe") != std::string::npos);
}

TEST_CASE("csd_multiplier no lcsre comment when flat") {
    auto v = generate_csd_multiplier("+00-00+0", 8, 7);
    CHECK(v.find("LCSRe") == std::string::npos);
}

// ---------------------------------------------------------------------------
// Cross-CSE (generate_csd_multipliers) tests
// ---------------------------------------------------------------------------

TEST_CASE("csd_multipliers empty coeffs") {
    CHECK_THROWS_AS(generate_csd_multipliers({}), std::invalid_argument);
}

TEST_CASE("csd_multipliers width mismatch") {
    std::vector<MultiplierSpec> coeffs = {{"a", "+0-00", 8, 4}, {"b", "0+0-0", 16, 4}};
    CHECK_THROWS_AS(generate_csd_multipliers(coeffs), std::invalid_argument);
}

TEST_CASE("csd_multipliers length mismatch") {
    std::vector<MultiplierSpec> coeffs = {{"a", "+0-00", 8, 4}, {"b", "+0-0", 8, 4}};
    CHECK_THROWS_AS(generate_csd_multipliers(coeffs), std::invalid_argument);
}

TEST_CASE("csd_multipliers invalid chars") {
    std::vector<MultiplierSpec> coeffs = {{"a", "+0-00", 8, 4}, {"b", "12+00", 8, 4}};
    CHECK_THROWS_AS(generate_csd_multipliers(coeffs), std::invalid_argument);
}

TEST_CASE("csd_multipliers shared pattern cross-CSE") {
    // coeff1: "+0-00" nnz=2, coeff2: "0+0-0" nnz=2 - share "+0-" (nnz=2)
    std::vector<MultiplierSpec> coeffs = {{"c1", "+0-00", 8, 4}, {"c2", "0+0-0", 8, 4}};
    auto v = generate_csd_multipliers(coeffs);
    CHECK(v.find("_cse_0") != std::string::npos);
    CHECK(v.find("Cross-CSE") != std::string::npos);
    CHECK(v.find("module csd_filter") != std::string::npos);
    CHECK(v.find("endmodule") != std::string::npos);
    CHECK(v.find("c1") != std::string::npos);
    CHECK(v.find("c2") != std::string::npos);
    CHECK(v.find("x_shift4") != std::string::npos);
}

TEST_CASE("csd_multipliers no shared pattern") {
    // Both coeffs have only 1 non-zero digit - no pattern with nnz >= 2
    std::vector<MultiplierSpec> coeffs = {{"a", "+0000", 8, 4}, {"b", "0+000", 8, 4}};
    auto v = generate_csd_multipliers(coeffs);
    CHECK(v.find("_cse_0") == std::string::npos);
    CHECK(v.find("module csd_filter") != std::string::npos);
}

TEST_CASE("csd_multipliers custom module name") {
    std::vector<MultiplierSpec> coeffs = {{"a", "+0-00", 8, 4}};
    auto v = generate_csd_multipliers(coeffs, "my_mult");
    CHECK(v.find("module my_mult") != std::string::npos);
}

TEST_CASE("csd_multipliers single coefficient") {
    std::vector<MultiplierSpec> coeffs = {{"single", "+0-", 8, 2}};
    auto v = generate_csd_multipliers(coeffs);
    CHECK(v.find("module csd_filter") != std::string::npos);
    CHECK(v.find("x_shift2") != std::string::npos);
    CHECK(v.find("x_shift0") != std::string::npos);
    CHECK(v.find("_cse_0") == std::string::npos);
}

TEST_CASE("csd_multipliers all zero coefficient") {
    // All-zero coefficient should produce wire = 0
    std::vector<MultiplierSpec> coeffs = {{"zero", "00000", 8, 4}};
    auto v = generate_csd_multipliers(coeffs);
    CHECK(v.find("zero = 0") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Shared validator error messages
// ---------------------------------------------------------------------------

TEST_CASE("validate_csd accepts valid strings") {
    CHECK_NOTHROW(validate_csd("+0-", 2));
    CHECK_NOTHROW(validate_csd("0", 0));
}

TEST_CASE("validate_csd rejects length mismatch") {
    auto const msg = error_message_of([] { validate_csd("+0-", 3); });
    CHECK(msg.find("doesn't match max_power") != std::string::npos);
}

TEST_CASE("validate_csd rejects invalid chars") {
    auto const msg = error_message_of([] { validate_csd("1+0", 2); });
    CHECK(msg.find("can only contain") != std::string::npos);
}

TEST_CASE("validate_csd appends context") {
    auto const msg = error_message_of([] { validate_csd("1+0", 2, "for coefficient 'h0'"); });
    CHECK(msg.find("for coefficient 'h0'") != std::string::npos);
}

TEST_CASE("csd_multiplier invalid chars reports format rule") {
    auto const msg = error_message_of([] { generate_csd_multiplier("123", 8, 2); });
    CHECK(msg.find("can only contain") != std::string::npos);
}

TEST_CASE("csd_multiplier invalid length reports max_power") {
    auto const msg = error_message_of([] { generate_csd_multiplier("+0-", 8, 3); });
    CHECK(msg.find("doesn't match max_power") != std::string::npos);
}

TEST_CASE("csd_multipliers invalid chars names the coefficient") {
    std::vector<MultiplierSpec> coeffs = {{"a", "+0-00", 8, 4}, {"b", "12+00", 8, 4}};
    auto const msg = error_message_of([&] { generate_csd_multipliers(coeffs); });
    CHECK(msg.find("for coefficient 'b'") != std::string::npos);
}

TEST_CASE("csd_multipliers length mismatch names the coefficient") {
    std::vector<MultiplierSpec> coeffs = {{"a", "+0-00", 8, 4}, {"b", "+0-0", 8, 4}};
    auto const msg = error_message_of([&] { generate_csd_multipliers(coeffs); });
    CHECK(msg.find("for coefficient 'b'") != std::string::npos);
}
