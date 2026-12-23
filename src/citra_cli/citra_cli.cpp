// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#undef _UNICODE

#include <string_view>

#include "citra_cli/citra_cli.h"
#include "citra_cli/compression_cli.h"

namespace CitraCLI {

bool CheckForOptions(const char* optstring, int argc, char* argv[]) {
    // This is only a dispatcher check. Running getopt here makes it interpret
    // letters inside unrelated long options (for example the "o" in
    // --windowed) as short options and can route the launch into the wrong CLI.
    for (int arg_index = 1; arg_index < argc; ++arg_index) {
        const std::string_view argument{argv[arg_index]};
        if (argument == "--") {
            break;
        }
        if (argument.size() < 2 || argument[0] != '-' || argument[1] == '-') {
            continue;
        }

        for (std::size_t option_index = 1; option_index < argument.size(); ++option_index) {
            const char option = argument[option_index];
            for (std::size_t spec_index = 0; optstring[spec_index] != '\0'; ++spec_index) {
                if (optstring[spec_index] == ':' || optstring[spec_index] != option) {
                    continue;
                }
                return true;
            }
        }
    }
    return false;
}

int ParseCommand(int argc, char* argv[]) {
    if (CheckForOptions(compression_ops_optstring, argc, argv)) {
        return ParseCompressionCommand(argc, argv);
    }
}

} // namespace CitraCLI
