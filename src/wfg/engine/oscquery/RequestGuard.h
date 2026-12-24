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
    Which requests the OSCQuery port answers at all (audit 2026-12-24).

    THE PORT HAS NO PASSWORD, and that is decided (AGB): whoever can reach it
    on the show's network is taken, and keeping that network closed is the
    operator's. What nobody decided is a WEB PAGE: a browser on the show
    machine, or on any computer of that network, reaches the port too, and a
    page it has open from anywhere may ask it to - the browser carries the
    request across the very boundary the closed network is. So the port refuses
    what only a browser on somebody else's page sends, and nothing else:

      * AN ORIGIN THAT IS NOT THIS PORT'S OWN. A browser says, on every
        WebSocket handshake, which page is asking. Go.dot's own page is served
        from this port, so its Origin names the host and port the request was
        sent to; a page from anywhere else names its own. A page served by this
        computer to itself (a loopback Origin) is the operator's own software
        and is taken. A client that is not a browser - the tablet's app,
        another Go.dot, a console, a script - sends no Origin and is asked
        nothing.

      * A HOST THAT IS NOBODY'S NAME FOR THIS MACHINE. A page may point a
        public name of its own at an address inside the network (DNS
        rebinding), and the browser then takes the port for that page's own:
        same Origin, and readable. What gives it away is the Host header,
        which still says the public name. Taken: no Host at all (no browser
        omits it), an IP address, localhost, a name with no dot, a name under
        a suffix no public DNS serves (`.local` above all - Go.dot's own
        announcement is one), and a name whose first label is this computer's.
        Refused: anything else, which is a public name that is not ours.

    The agent's port is spatcore's and has rules of its own, stricter: it is
    this computer's only (mcp/AgentServer.h).

    Pure, and std only: the server hands it two header values.
*/

#include <string>
#include <string_view>

namespace wfg::oscquery::guard
{
    /*  The host of `name`, `name:port`, `[v6]` or `[v6]:port` - lower case,
        brackets and one closing dot dropped; empty when the text is none of
        those. */
    std::string hostOf (std::string_view authority);

    /** Whether a request whose Host header is `host` (null: none sent) names this machine. */
    bool hostIsOurs (const std::string* host, std::string_view computerName);

    /*  Whether a WebSocket handshake is taken: its Host as above, and its
        Origin, when it sent one, this port's own or a loopback one. */
    bool handshakeTaken (const std::string* host, const std::string* origin, std::string_view computerName);
}
