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

#include <wfg/engine/oscquery/RequestGuard.h>

#include <algorithm>
#include <array>

namespace wfg::oscquery::guard
{
    namespace
    {
        std::string_view trimmed (std::string_view text)
        {
            const auto blank = [] (char c) { return c == ' ' || c == '\t'; };

            while (! text.empty() && blank (text.front()))
                text.remove_prefix (1);

            while (! text.empty() && blank (text.back()))
                text.remove_suffix (1);

            return text;
        }

        std::string lowered (std::string_view text)
        {
            std::string out (text);

            for (auto& c : out)
                if (c >= 'A' && c <= 'Z')
                    c = static_cast<char> (c - 'A' + 'a');

            return out;
        }

        bool onlyOf (std::string_view text, std::string_view allowed)
        {
            return std::all_of (text.begin(), text.end(),
                                [allowed] (char c) { return allowed.find (c) != std::string_view::npos; });
        }

        //  ":" and one to five digits.
        bool isPortSuffix (std::string_view text)
        {
            return text.size() >= 2 && text.size() <= 6 && text.front() == ':' && onlyOf (text.substr (1), "0123456789");
        }

        bool isIpv4 (std::string_view host)
        {
            int parts = 0;

            while (true)
            {
                const auto dot = host.find ('.');
                const auto part = host.substr (0, dot);

                if (part.empty() || part.size() > 3 || ! onlyOf (part, "0123456789"))
                    return false;

                int value = 0;

                for (const auto c : part)
                    value = value * 10 + (c - '0');

                if (value > 255)
                    return false;

                ++parts;

                if (dot == std::string_view::npos)
                    break;

                host.remove_prefix (dot + 1);
            }

            return parts == 4;
        }

        std::string_view firstLabelOf (std::string_view name)
        {
            return name.substr (0, name.find ('.'));
        }

        /*  THE SUFFIXES NO PUBLIC DNS SERVES: multicast DNS's own, the home
            network's (RFC 8375), and the ones routers and offices hand out,
            which ICANN reserved or will not delegate. A page from outside
            cannot be given a name under one. */
        bool underPrivateSuffix (std::string_view host)
        {
            static constexpr std::array<std::string_view, 8> suffixes {
                ".local", ".localhost", ".lan", ".home", ".corp", ".internal", ".localdomain", ".home.arpa" };

            return std::any_of (suffixes.begin(), suffixes.end(), [host] (std::string_view suffix)
            {
                return host.size() > suffix.size() && host.substr (host.size() - suffix.size()) == suffix;
            });
        }

        bool isLoopback (std::string_view host)
        {
            return host == "localhost" || host == "127.0.0.1" || host == "::1";
        }
    }

    std::string hostOf (std::string_view authority)
    {
        const auto text = trimmed (authority);

        if (text.empty())
            return {};

        //  An IPv6 address, in the brackets a port needs it in.
        if (text.front() == '[')
        {
            const auto close = text.find (']');

            if (close == std::string_view::npos)
                return {};

            const auto rest = text.substr (close + 1);
            const auto inside = text.substr (1, close - 1);

            if ((! rest.empty() && ! isPortSuffix (rest)) || inside.find (':') == std::string_view::npos
                  || ! onlyOf (inside, "0123456789abcdefABCDEF:.%"))
                return {};

            return lowered (inside);
        }

        auto name = text;

        if (const auto colon = text.find (':'); colon != std::string_view::npos)
        {
            if (! isPortSuffix (text.substr (colon)))
                return {};

            name = text.substr (0, colon);
        }

        if (! name.empty() && name.back() == '.')
            name.remove_suffix (1);

        if (name.empty() || name.front() == '.' || name.find ("..") != std::string_view::npos
              || ! onlyOf (name, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-_"))
            return {};

        return lowered (name);
    }

    bool hostIsOurs (const std::string* host, std::string_view computerName)
    {
        //  NO HOST AT ALL is a client too small to send one, and never a browser.
        if (host == nullptr || trimmed (*host).empty())
            return true;

        const auto name = hostOf (*host);

        if (name.empty())
            return false;

        if (isLoopback (name) || name.find (':') != std::string::npos || isIpv4 (name))
            return true;

        if (name.find ('.') == std::string::npos || underPrivateSuffix (name))
            return true;

        /*  A NAME WITH DOTS UNDER A PUBLIC SUFFIX - a venue whose network has a
            real domain - is ours when it starts with this computer's name. A
            page that points a name of its own here would have to know it. */
        const auto own = lowered (firstLabelOf (trimmed (computerName)));
        return ! own.empty() && firstLabelOf (name) == own;
    }

    bool handshakeTaken (const std::string* host, const std::string* origin, std::string_view computerName)
    {
        if (! hostIsOurs (host, computerName))
            return false;

        if (origin == nullptr)
            return true;

        const auto said = lowered (trimmed (*origin));
        std::string_view from = said;

        if (from.rfind ("http://", 0) == 0)
            from.remove_prefix (7);
        else if (from.rfind ("https://", 0) == 0)
            from.remove_prefix (8);
        else
            return false;       // "null" - a sandboxed frame, a file: page - with every other scheme

        if (from.empty() || from.find ('/') != std::string_view::npos)
            return false;

        //  A PAGE THIS COMPUTER SERVES TO ITSELF, on any port.
        if (isLoopback (hostOf (from)))
            return true;

        //  THIS PORT'S OWN PAGE: the host and the port the request itself was sent to.
        return host != nullptr && from == lowered (trimmed (*host));
    }
}
