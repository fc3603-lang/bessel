#include "../../tools/render/number.hpp"
#include "support/test_harness.hpp"
#include <limits>
#include <locale>

BESSEL_TEST(offline_numbers_decimal_grammar_range_and_classic_locale, "smoke") {
    CHECK(offline::parseNumber<int>("-12") == -12);
    CHECK(offline::parseNumber<unsigned>("42") == 42);
    CHECK(!offline::parseNumber<unsigned>("-1"));
    CHECK(offline::parseNumber<double>(".125") == .125);
    CHECK(offline::parseNumber<float>("1.5e+1") == 15);
    CHECK(offline::parseNumber<double>("0e-9999") == 0);
    CHECK(offline::parseNumber<float>("1e-45").value_or(0) > 0);
    CHECK(offline::parseNumber<double>("4.9406564584124654e-324") ==
          std::numeric_limits<double>::denorm_min());
    CHECK(offline::parseNumber<double>("1e-323").value_or(0) > 0);
    for (auto s : {"", "+1", " 1", "1 ", "1,5", "0x1", "nan", "inf", "1e", "1e1000", "1e-9999"})
        CHECK(!offline::parseNumber<double>(s));
    struct Comma : std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
    };
    struct Reset {
        std::locale previous = std::locale();
        ~Reset() { std::locale::global(previous); }
    } reset;
    std::locale::global(std::locale(std::locale::classic(), new Comma));
    CHECK(offline::parseNumber<double>("1.5") == 1.5);
    CHECK(!offline::parseNumber<double>("1,5"));
}
