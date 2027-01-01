// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <array>
#include <chrono>
#include <filesystem>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "common/file_util.h"
#include "common/string_util.h"

namespace {
namespace fs = std::filesystem;

struct TempUserPathRoot {
    fs::path path = fs::temp_directory_path() /
                    ("azahar-user-path-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    TempUserPathRoot() {
        fs::create_directories(path);
    }

    ~TempUserPathRoot() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

struct RestoreUserPath {
    std::string path = FileUtil::GetUserPath(FileUtil::UserPath::UserDir);
    ~RestoreUserPath() {
        FileUtil::SetUserPath(path);
    }
};
} // namespace

TEST_CASE("SplitFilename83 Sanity", "[common]") {
    std::string filename = "long_ass_file_name.cci";
    std::array<char, 9> short_name;
    std::array<char, 4> extension;

    FileUtil::SplitFilename83(filename, short_name, extension);

    filename = Common::ToUpper(filename);
    std::string expected_short_name = filename.substr(0, 6).append("~1");
    std::string expected_extension = filename.substr(filename.find('.') + 1, 3);

    REQUIRE(std::memcmp(short_name.data(), expected_short_name.data(), short_name.size()) == 0);
    REQUIRE(std::memcmp(extension.data(), expected_extension.data(), extension.size()) == 0);
}

TEST_CASE("SetUserPath rebuilds all paths and detects escaped storage", "[common][paths]") {
    TempUserPathRoot temp;
    RestoreUserPath restore;
    const fs::path profile_a = temp.path / "profile-a";
    const fs::path profile_b = temp.path / "profile-b";
    const fs::path external = temp.path / "external";
    fs::create_directories(external);

    FileUtil::SetUserPath(profile_a.string());
    REQUIRE(FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir) ==
            (profile_a / "config").generic_string() + "/");

    FileUtil::SetUserPath(profile_b.string());
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::UserDir) ==
          profile_b.generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir) ==
          (profile_b / "config").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::CacheDir) ==
          (profile_b / "cache").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::CheatsDir) ==
          (profile_b / "cheats").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::DLLDir) ==
          (profile_b / "external_dlls").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::DumpDir) ==
          (profile_b / "dump").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::IconsDir) ==
          (profile_b / "icons").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::LoadDir) ==
          (profile_b / "load").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir) ==
          (profile_b / "sdmc").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir) ==
          (profile_b / "nand").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) ==
          (profile_b / "sysdata").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::LogDir) ==
          (profile_b / "log").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::StatesDir) ==
          (profile_b / "states").generic_string() + "/");
    CHECK(FileUtil::GetUserPath(FileUtil::UserPath::ShaderDir) ==
          (profile_b / "shaders").generic_string() + "/");
    CHECK(FileUtil::GetDefaultUserPath(FileUtil::UserPath::ConfigDir) ==
          (profile_b / "config").generic_string() + "/");
    CHECK(FileUtil::AreUserPathsWithin(profile_b.string()));

    FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir, external.string());
    std::vector<FileUtil::UserPath> outside;
    CHECK_FALSE(FileUtil::AreUserPathsWithin(profile_b.string(), &outside));
    CHECK(std::find(outside.begin(), outside.end(), FileUtil::UserPath::NANDDir) !=
          outside.end());

    FileUtil::SetUserPath(profile_b.string());
    const fs::path sdmc = profile_b / "sdmc";
    fs::remove_all(sdmc);
    std::error_code symlink_error;
    fs::create_directory_symlink(external, sdmc, symlink_error);
    if (!symlink_error) {
        outside.clear();
        CHECK_FALSE(FileUtil::AreUserPathsWithin(profile_b.string(), &outside));
        CHECK(std::find(outside.begin(), outside.end(), FileUtil::UserPath::SDMCDir) !=
              outside.end());
        fs::remove(sdmc);
    }
}

#if defined(__APPLE__)

TEST_CASE("NormalizeNFDToNFC Sanity", "[common]") {
    const std::string decomposed = "i\xCC\x81";
    const std::string composed = "\xC3\xAD";

    REQUIRE(Common::NormalizeNFDToNFC(decomposed) == composed);
}
#endif
