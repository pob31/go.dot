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

#include <wfg/engine/app/Utf8Arguments.h>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shellapi.h>
 #if defined (_MSC_VER)
  #pragma comment (lib, "shell32.lib")
 #endif
#endif

namespace wfg::app
{
    std::string Utf8Arguments::utf8Of (const std::wstring& wide)
    {
       #if defined (_WIN32)
        if (wide.empty())
            return {};

        const auto size = static_cast<int> (wide.size());
        const auto bytes = ::WideCharToMultiByte (CP_UTF8, 0, wide.data(), size, nullptr, 0, nullptr, nullptr);

        if (bytes <= 0)
            return {};

        std::string out (static_cast<std::size_t> (bytes), '\0');
        ::WideCharToMultiByte (CP_UTF8, 0, wide.data(), size, out.data(), bytes, nullptr, nullptr);
        return out;
       #else
        std::string out;

        for (const auto c : wide)
        {
            const auto code = static_cast<unsigned long> (c);

            if (code < 0x80)
            {
                out += static_cast<char> (code);
            }
            else if (code < 0x800)
            {
                out += static_cast<char> (0xC0 | (code >> 6));
                out += static_cast<char> (0x80 | (code & 0x3F));
            }
            else if (code < 0x10000)
            {
                out += static_cast<char> (0xE0 | (code >> 12));
                out += static_cast<char> (0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char> (0x80 | (code & 0x3F));
            }
            else
            {
                out += static_cast<char> (0xF0 | (code >> 18));
                out += static_cast<char> (0x80 | ((code >> 12) & 0x3F));
                out += static_cast<char> (0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char> (0x80 | (code & 0x3F));
            }
        }

        return out;
       #endif
    }

    Utf8Arguments::Utf8Arguments (int& argc, char**& argv)
    {
       #if defined (_WIN32)
        int count = 0;
        auto** wide = ::CommandLineToArgvW (::GetCommandLineW(), &count);

        /*  The command line this process was started with, and only when it
            is the one `main` was handed: the same count of arguments. A
            caller that built its own is left its own. */
        if (wide == nullptr || count <= 0 || count != argc)
        {
            if (wide != nullptr)
                ::LocalFree (wide);

            return;
        }

        text.reserve (static_cast<std::size_t> (count));

        for (int at = 0; at < count; ++at)
            text.push_back (utf8Of (wide[at]));

        ::LocalFree (wide);

        for (auto& one : text)
            pointers.push_back (one.data());

        pointers.push_back (nullptr);     // argv[argc] is null, as main's is

        argc = count;
        argv = pointers.data();
       #else
        (void) argc;
        (void) argv;
       #endif
    }
}
