#pragma once
#include "../src/platform.hpp"

inline std::filesystem::path test_directory() {
    auto base = std::filesystem::temp_directory_path() / "brie-test";
    for (int attempt = 0; attempt < 32; ++attempt) {
        auto directory = brie::temporary_name(base);
        std::error_code error;
        if (std::filesystem::create_directory(directory, error)) return directory;
        if (error && error != std::errc::file_exists)
            throw std::filesystem::filesystem_error("Cannot create test directory", directory, error);
    }
    throw std::runtime_error("Cannot allocate a test directory");
}
