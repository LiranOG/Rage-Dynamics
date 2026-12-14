#pragma once
#include "core/ffb/eligibility.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace rd::ffb;
using namespace rd::ffb::offline;
#define VERIFY(x) do { if (!(x)) throw std::runtime_error(std::string(#x) + " line " + std::to_string(__LINE__)); } while(false)
inline std::string readConfig(const std::string& key) {
    std::ifstream file("tests/fixtures/ffb02/" + key + ".cfg");
    VERIFY(file);
    return {std::istreambuf_iterator<char>(file), {}};
}
struct Config {
    ConfigError error;
    ConfigSnapshot session = ConfigSnapshot::load(readConfig("session"), error).value();
    SolverConfig solver = SolverConfig::load(readConfig("solver"), error).value();
};
