#pragma once
#include "problem.hpp"
#include <filesystem>

bool isProblemFile(const std::filesystem::path& path);
Problem readProblemFile(const std::filesystem::path& path);
