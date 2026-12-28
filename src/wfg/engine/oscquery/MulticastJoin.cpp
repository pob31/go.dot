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

#include <wfg/engine/oscquery/MulticastJoin.h>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <winsock2.h>
 #include <ws2tcpip.h>
#else
 #include <arpa/inet.h>
 #include <netinet/in.h>
 #include <sys/socket.h>
#endif

#include <cerrno>
#include <cstring>

namespace wfg::oscquery::multicast
{
    namespace
    {
       #if defined (_WIN32)
        using Handle = SOCKET;
        using Length = int;
       #else
        using Handle = int;
        using Length = socklen_t;
       #endif

        Handle handleOf (int handle) noexcept
        {
            return static_cast<Handle> (handle);
        }

        bool addressOf (const std::string& text, in_addr& out) noexcept
        {
            return inet_pton (AF_INET, text.c_str(), &out) == 1;
        }
    }

    bool join (int handle, const std::string& group, const std::string& interfaceAddress)
    {
        ip_mreq request;
        std::memset (&request, 0, sizeof (request));

        if (handle < 0 || ! addressOf (group, request.imr_multiaddr) || ! addressOf (interfaceAddress, request.imr_interface))
            return false;

        if (setsockopt (handleOf (handle), IPPROTO_IP, IP_ADD_MEMBERSHIP,
                        reinterpret_cast<const char*> (&request), static_cast<Length> (sizeof (request))) == 0)
            return true;

        /*  IN IT ALREADY IS IN IT (audit 2026-12-27, osc-5): a cable out and in
            again takes the address away and leaves the adapter, and the system has
            kept the membership. Read as a refusal, that network was asked nothing
            and told nothing until Go.dot was started again. */
        /*  WINDOWS SAYS WSAEINVAL OF IT (asked of Windows 11, proofread
            2026-12-28, C2) - not the word the others have, nor the one its own
            documentation gives, WSAEADDRNOTAVAIL, which is what it says of an
            address this machine has not. Both addresses were read above, so
            there is nothing else for it to find invalid. */
       #if defined (_WIN32)
        const auto why = WSAGetLastError();
        return why == WSAEINVAL || why == WSAEADDRINUSE;
       #else
        return errno == EADDRINUSE;
       #endif
    }

    bool sendFrom (int handle, const std::string& interfaceAddress)
    {
        in_addr address;
        std::memset (&address, 0, sizeof (address));

        if (handle < 0 || ! addressOf (interfaceAddress, address))
            return false;

        return setsockopt (handleOf (handle), IPPROTO_IP, IP_MULTICAST_IF,
                           reinterpret_cast<const char*> (&address), static_cast<Length> (sizeof (address))) == 0;
    }

    bool setHops (int handle, int hops)
    {
        if (handle < 0)
            return false;

       #if defined (_WIN32)
        const DWORD value = static_cast<DWORD> (hops);
       #else
        const unsigned char value = static_cast<unsigned char> (hops);
       #endif

        return setsockopt (handleOf (handle), IPPROTO_IP, IP_MULTICAST_TTL,
                           reinterpret_cast<const char*> (&value), static_cast<Length> (sizeof (value))) == 0;
    }
}
