/*
 * Copyright (C) 2018, Nils Moehrle
 * All rights reserved.
 *
 * This software may be modified and distributed under the terms
 * of the BSD 3-Clause license. See the LICENSE.txt file for details.
 */

#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct FileSelection
{
    std::vector<std::filesystem::path> paths;
    std::string label;
};

/* Shows a small draggable window carrying `selection.paths` as an OS-level
 * file drag source. Implemented once per platform (backend_qt.cpp on
 * Linux/macOS, backend_win32.cpp on Windows) and blocks until the window
 * is closed. */
int runBackend(int argc, char **argv, const FileSelection &selection);
