// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version.
// Refer to the license.txt file included.

#include <catch2/catch_test_macros.hpp>

#include "citra_cli/citra_cli.h"

TEST_CASE("CLI option detection ignores unrelated long options", "[cli]") {
    char executable[] = "azahar";
    char windowed[] = "--windowed";
    char game[] = "game.app";
    char* argv[]{executable, windowed, game};

    REQUIRE_FALSE(CitraCLI::CheckForOptions(CitraCLI::cli_capture_optstring, 3, argv));
}

TEST_CASE("CLI option detection recognizes compression short options", "[cli]") {
    char executable[] = "azahar";
    char windowed[] = "--windowed";
    char compress[] = "-c";
    char game[] = "game.z3ds";
    char* argv[]{executable, windowed, compress, game};

    REQUIRE(CitraCLI::CheckForOptions(CitraCLI::compression_ops_optstring, 4, argv));
}
