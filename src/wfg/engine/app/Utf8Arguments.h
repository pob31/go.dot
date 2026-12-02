/*
    This file is part of Go.dot — https://github.com/pob31/go.dot

    Copyright (C) 2026 Pierre-Olivier Boulant

    Go.dot is free software: you can redistribute it and/or modify it under the
    terms of the GNU General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later
    version. Go.dot is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    (LICENSE, at the repository root) for more details.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

/*
    THE COMMAND LINE AS UTF-8, ON EVERY SYSTEM (audit 2026-12-02, A10).

    macOS and Linux hand a program its arguments as UTF-8. Windows hands a
    plain `main` the ANSI code page, and every child Go.dot starts - the video
    renderer, the plugin host, a plugin's editor, the scan - is given a path
    under the user's temp folder, which it reads as UTF-8. For a user named
    Hélène the 'é' arrived as one cp1252 byte, the path named no file, and the
    renderer exited and was started again for ever: no picture on any
    projector. Rebuilt here from the wide command line, before anything reads
    it, so every reader below can take UTF-8 as given.

    Held for as long as the arguments are read: `argv` points into it.

    STD ONLY, so that <windows.h> stays in the .cpp.
*/

#include <string>
#include <vector>

namespace wfg::app
{
    class Utf8Arguments
    {
    public:
        /*  On Windows, `argc` and `argv` are pointed at the command line again,
            as UTF-8. Elsewhere they are left as they are. */
        Utf8Arguments (int& argc, char**& argv);

        Utf8Arguments (const Utf8Arguments&) = delete;
        Utf8Arguments& operator= (const Utf8Arguments&) = delete;

        /*  One wide argument as UTF-8: the conversion, on its own, for a test. */
        static std::string utf8Of (const std::wstring& wide);

    private:
        //  Filled on Windows alone, hence maybe unused.
        [[maybe_unused]] std::vector<std::string> text;
        [[maybe_unused]] std::vector<char*> pointers;
    };
}
