#include "support/test_harness.hpp"

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    std::string_view group, name;
    if (argc == 2 && std::string_view(argv[1]) == "--list") {
        for (const auto& test : bessel::test::cases()) std::cout << test.name << '\t' << test.group << '\n';
        return bessel::test::cases().empty() ? 2 : 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--group") group = argv[2];
    else if (argc == 3 && std::string_view(argv[1]) == "--case") name = argv[2];
    else if (argc != 1) {
        std::cerr << "usage: bessel_core_tests [--list | --group NAME | --case NAME]\n";
        return 2;
    }
    unsigned run = 0, failed = 0;
    for (const auto& test : bessel::test::cases()) {
        if ((!group.empty() && group != test.group) || (!name.empty() && name != test.name)) continue;
        ++run;
        try { test.run(); std::cout << "PASS " << test.name << '\n'; }
        catch (const std::exception& error) { ++failed; std::cerr << "FAIL " << test.name << ": " << error.what() << '\n'; }
        catch (...) { ++failed; std::cerr << "FAIL " << test.name << ": unknown exception\n"; }
    }
    if (run == 0) { std::cerr << "ERROR: no tests selected\n"; return 2; }
    std::cout << run << " cases, " << failed << " failures\n";
    return failed == 0 ? 0 : 1;
}
