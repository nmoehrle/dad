/*
 * Copyright (C) 2018, Nils Moehrle
 * All rights reserved.
 *
 * This software may be modified and distributed under the terms
 * of the BSD 3-Clause license. See the LICENSE.txt file for details.
 */

#include "backend.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

#ifdef _WIN32
// A narrow main() receives argv re-encoded to the ANSI code page on
// Windows, which is lossy for non-ASCII paths; re-fetch the real command
// line as UTF-16 instead. Kept as raw strings, not paths: one possible
// argument is the "-" stdin sentinel, which isn't a file path at all.
std::vector<std::wstring> commandLineArgs(int, char **)
{
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    std::vector<std::wstring> args(argv + 1, argv + argc);

    LocalFree(argv);
    return args;
}
#else
std::vector<std::string> commandLineArgs(int argc, char **argv)
{
    return std::vector<std::string>(argv + 1, argv + argc);
}
#endif

/* Returns the extension shared by all paths, or an empty string if there
 * are none, or they don't all share one. */
std::string commonExtension(const std::vector<std::filesystem::path> &paths)
{
    if (paths.empty() || paths.front().extension().empty())
    {
        return std::string();
    }

    const std::filesystem::path extension = paths.front().extension();
    for (const auto &path : paths)
    {
        if (path.extension() != extension)
        {
            return std::string();
        }
    }

    return extension.string();
}

/* Reads file paths from argv, or from stdin (one path per line) if no
 * arguments are given, or if the sole argument is "-". Paths are resolved
 * to absolute paths. */
FileSelection collectFileSelection(int argc, char **argv)
{
    std::vector<std::filesystem::path> paths;

    const auto args = commandLineArgs(argc, argv);
    const bool readStdin = args.empty() || (args.size() == 1 && args[0].size() == 1 && args[0][0] == '-');

    if (readStdin)
    {
        std::string line;
        while (std::getline(std::cin, line))
        {
            if (!line.empty())
            {
                paths.push_back(std::filesystem::absolute(line));
            }
        }
    }
    else
    {
        for (const auto &arg : args)
        {
            paths.push_back(std::filesystem::absolute(arg));
        }
    }

    const std::string extension = commonExtension(paths);

    FileSelection selection;
    selection.label = std::to_string(paths.size()) + " " + (extension.empty() ? "" : extension + " ") +
        (paths.size() == 1 ? "file" : "files");
    selection.paths = std::move(paths);
    return selection;
}

} // namespace

int main(int argc, char **argv)
{
    const auto selection = collectFileSelection(argc, argv);
    return runBackend(argc, argv, selection);
}
