// tests/support/test_main.cpp — shared main() for every test executable. Owner: A (WP-0 Starter).
#include "test_harness.hpp"

int main(int argc, char** argv) { return cpulp::test::run_main(argc, argv); }
