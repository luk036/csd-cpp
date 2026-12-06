/// @file test_csd.cpp
/// @brief Unit tests for CSD conversion functions
///
/// Tests the core CSD library functions including:
/// - to_csd / to_csd_i (decimal to CSD conversion)
/// - to_decimal / to_decimal_i / to_decimal_using_switch (CSD to decimal)
/// - to_csdnnz / to_csdnnz_i (CSD with limited non-zero digits)
/// - Edge cases: negative values, zero, single-character CSD, fractional values

#define DOCTEST_CONFIG_NO_EXCEPTIONS_BUT_WITH_ALL_ASSERTS

#include <doctest/doctest.h>  // for ResultBuilder, CHECK_EQ, TEST_CASE

#include <csd/csd.hpp>  // for to_csd, to_decimal, to_csdnnz, to_decimal_using_switch#include <exception>

using namespace csd;

TEST_CASE("test to_csd") {
    CHECK_EQ(to_csd(28.5, 2), "+00-00.+0");
    CHECK_EQ(to_csd(-0.5, 2), "0.-0");
    CHECK_EQ(to_csd(0.0, 2), "0.00");
    CHECK_EQ(to_csd(0.0, 0), "0.");
}

TEST_CASE("test to_csd_i") {
    CHECK_EQ(to_csd_i(28), "+00-00");
    CHECK_EQ(to_csd_i(-0), "0");
    CHECK_EQ(to_csd_i(-0), "0");
}

TEST_CASE("test to_decimal") {
    CHECK_EQ(to_decimal("+00-00.+"), 28.5);
    CHECK_EQ(to_decimal("0.-"), -0.5);
    CHECK_EQ(to_decimal("0"), 0.0);
    CHECK_EQ(to_decimal("0.0"), 0.0);
    CHECK_EQ(to_decimal("0.+"), 0.5);
    CHECK_EQ(to_decimal("0.-"), -0.5);
    CHECK_THROWS(to_decimal("+00XX-00.+"));
    CHECK_THROWS(to_decimal("+00-00.+XXX"));
}

TEST_CASE("test to_decimal_using_switch") {
    CHECK_EQ(to_decimal_using_switch("+00-00.+"), 28.5);
    CHECK_EQ(to_decimal_using_switch("0.-"), -0.5);
    CHECK_EQ(to_decimal_using_switch("0"), 0.0);
    CHECK_EQ(to_decimal_using_switch("0.0"), 0.0);
    CHECK_EQ(to_decimal_using_switch("0.+"), 0.5);
    CHECK_EQ(to_decimal_using_switch("0.-"), -0.5);
    CHECK_THROWS(to_decimal_using_switch("+00XX-00.+"));
    CHECK_THROWS(to_decimal_using_switch("+00-00.+XXX"));
}

TEST_CASE("test to_csdnnz") {
    CHECK_EQ(to_csdnnz(28.5, 4), "+00-00.+");
    CHECK_EQ(to_csdnnz(-0.5, 4), "0.-");
    CHECK_EQ(to_csdnnz(0.0, 4), "0");
    CHECK_EQ(to_csdnnz(0.5, 4), "0.+");
    CHECK_EQ(to_csdnnz(-0.5, 4), "0.-");
    CHECK_EQ(to_csdnnz(28.5, 2), "+00-00");
    CHECK_EQ(to_csdnnz(28.5, 1), "+00000");
}

TEST_CASE("test to_csdnnz_i") {
    CHECK_EQ(to_csdnnz_i(28, 4), "+00-00");
    CHECK_EQ(to_csdnnz_i(-0, 4), "0");
    CHECK_EQ(to_csdnnz_i(0, 4), "0");
    CHECK_EQ(to_csdnnz_i(28, 2), "+00-00");
    CHECK_EQ(to_csdnnz_i(28, 1), "+00000");
    CHECK_EQ(to_csdnnz_i(158, 2), "+0+00000");
}

TEST_CASE("test to_decimal_i") {
    CHECK_EQ(to_decimal_i("+00-00"), 28);
    CHECK_EQ(to_decimal_i("0"), 0);
    CHECK_EQ(to_decimal_i("+00-00.00+"), 28);
    // CHECK_THROWS(to_decimal_i("+00-00.00+"));
}

TEST_CASE("test to_decimal additional cases") {
    CHECK_EQ(to_decimal("0"), 0.0);
    CHECK_EQ(to_decimal("0.0"), 0.0);
    CHECK_EQ(to_decimal("-0.0"), -2.0);  // Note: This might differ from Python implementation
    CHECK_EQ(to_decimal("+0.-"), 1.5);
    CHECK_THROWS(to_decimal("+00-00.+XXX00+"));
    CHECK_THROWS(to_decimal("+00XXX-00.+00+"));
}

TEST_CASE("test to_csd additional cases") {
    CHECK_EQ(to_csd(28.5, 0), "+00-00.");
    CHECK_EQ(to_csd(-28.5, 2), "-00+00.-0");
}

TEST_CASE("test to_csdnnz additional cases") { CHECK_EQ(to_csdnnz(28.5, 2), "+00-00"); }

TEST_CASE("test to_csdnnz_i additional cases") { CHECK_EQ(to_csdnnz_i(-28, 4), "-00+00"); }

TEST_CASE("test to_csd_i negative values") {
    CHECK_EQ(to_csd_i(-28), "-00+00");
    CHECK_EQ(to_csd_i(-1), "-");
    CHECK_EQ(to_csd_i(-5), "-0-");
    CHECK_EQ(to_csd_i(-158), "-0-000+0");
}

TEST_CASE("test to_csdnnz_i negative values") {
    CHECK_EQ(to_csdnnz_i(-28, 4), "-00+00");
    CHECK_EQ(to_csdnnz_i(-28, 1), "-00000");
    CHECK_EQ(to_csdnnz_i(-158, 2), "-0-00000");
}

TEST_CASE("test to_decimal single char CSD") {
    CHECK_EQ(to_decimal("+"), 1.0);
    CHECK_EQ(to_decimal("-"), -1.0);
}

TEST_CASE("test to_decimal_using_switch single char") {
    CHECK_EQ(to_decimal_using_switch("+"), 1.0);
    CHECK_EQ(to_decimal_using_switch("-"), -1.0);
    CHECK_EQ(to_decimal_using_switch("0"), 0.0);
}

TEST_CASE("test to_decimal_using_pow") {
    CHECK_EQ(to_decimal_using_pow("+00-00.+"), 28.5);
    CHECK_EQ(to_decimal_using_pow("0.-"), -0.5);
    CHECK_EQ(to_decimal_using_pow("0"), 0.0);
    CHECK_EQ(to_decimal_using_pow("0.0"), 0.0);
    CHECK_EQ(to_decimal_using_pow("0.+"), 0.5);
    CHECK_EQ(to_decimal_using_pow("+"), 1.0);
    CHECK_EQ(to_decimal_using_pow("-"), -1.0);
    CHECK_THROWS(to_decimal_using_pow("+00-00.+X00+"));
    CHECK_THROWS(to_decimal_using_pow("+00XXX-00.+00+"));
}

TEST_CASE("to_decimal_using_pow matches to_decimal") {
    // Both conversion strategies must agree, including the fractional part
    // and negative values.
    for (auto const* csd :
         {"+00-00.+", "-00+00.-0", "0.-", "0.0", "-0.0", "+0.-", "+0+00000", "-0-000+0"}) {
        CHECK_EQ(to_decimal_using_pow(csd), to_decimal(csd));
    }
}

TEST_CASE("test to_decimal with negative CSD strings") {
    CHECK_EQ(to_decimal("-00+00"), -28.0);
    CHECK_EQ(to_decimal("-0-"), -5.0);
}
