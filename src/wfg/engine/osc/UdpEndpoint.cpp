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

#include <wfg/engine/osc/UdpEndpoint.h>

#include <wfg/engine/monitor/TrafficTap.h>
#include <wfg/engine/osc/SocketBuffers.h>

#include <juce_core/juce_core.h>

namespace wfg::osc
{
    namespace
    {
        /*  How long a blocked read waits before looking at the stop flag.

            The only reason it is bounded at all: a socket with nothing arriving
            would otherwise sit in the kernel until something did, and stop()
            would wait with it. A tenth of a second is imperceptible on the way
            out and costs ten wake-ups a second on an idle port. */
        constexpr int readTimeoutMs = 100;
    }

    //==============================================================================
    bool isIpv4Literal (std::string_view text) noexcept
    {
        int parts = 0, digits = 0, value = 0;

        for (const auto c : text)
        {
            if (c == '.')
            {
                if (digits == 0 || ++parts > 3)
                    return false;

                digits = 0;
                value = 0;
            }
            else if (c >= '0' && c <= '9')
            {
                value = value * 10 + (c - '0');

                if (++digits > 3 || value > 255)
                    return false;
            }
            else
            {
                return false;
            }
        }

        return parts == 3 && digits > 0;
    }

    //==============================================================================
    std::string Datagram::origin() const
    {
        return "udp:" + senderIp + ":" + std::to_string (senderPort);
    }

    //==============================================================================
    UdpEndpoint::UdpEndpoint() = default;

    UdpEndpoint::~UdpEndpoint()
    {
        stop();
    }

    //==============================================================================
    bool UdpEndpoint::start (int portToBind, Handler handler)
    {
        if (worker.joinable() || handler == nullptr)
            return false;

        auto bound = std::make_unique<juce::DatagramSocket>();

        /*  A PORT OF ITS OWN (spatcore's PR #46; namespace draft §209). JUCE
            lets every datagram socket share its port, and on Windows and Linux
            two programs that both do then hold the same one: the messages go to
            either, and nothing says so. Refused at the start is said. */
        bound->setEnablePortReuse (false);

        if (! bound->bindToPort (portToBind))
            return false;

        socket = std::move (bound);
        port.store (socket->getBoundPort(), std::memory_order_relaxed);

        /*  ROOM FOR A BURST (namespace draft §88, AVA): a processor's capture of
            seventy inputs arrives as 190 datagrams back to back, past the 64 KB
            the system gives, and a cue paced at the device's limit still leaves
            a thousand a second from this same socket. */
        const auto buffers = askForBuffers (socket->getRawSocketHandle(), receiveBufferWanted, sendBufferWanted);
        receiveBytes.store (buffers.receive, std::memory_order_relaxed);

        /*  Written before the thread exists, and never written again while it
            runs. That is the whole of the synchronisation story for the
            handler: there is no setter, so there is nothing to race with. */
        onDatagram = std::move (handler);

        stopping.store (false, std::memory_order_relaxed);
        running.store (true, std::memory_order_relaxed);
        worker = std::thread ([this] { run(); });

        return true;
    }

    void UdpEndpoint::stop()
    {
        if (! worker.joinable())
        {
            socket.reset();
            return;
        }

        stopping.store (true, std::memory_order_relaxed);

        /*  shutdown() before the join, or the thread could be inside a read
            that nothing is going to satisfy and the join would wait out the
            timeout for no reason. */
        if (socket != nullptr)
            socket->shutdown();

        worker.join();
        running.store (false, std::memory_order_relaxed);

        socket.reset();
        onDatagram = nullptr;
    }

    //==============================================================================
    void UdpEndpoint::run()
    {
        std::vector<std::uint8_t> buffer (static_cast<std::size_t> (maxDatagramSize));

        while (! stopping.load (std::memory_order_relaxed))
        {
            const auto ready = socket->waitUntilReady (true, readTimeoutMs);

            if (ready < 0)
                break;                  // the socket is gone

            if (ready == 0)
                continue;               // nothing arrived; look at the flag again

            juce::String senderIp;
            int senderPort = 0;

            const auto bytesRead = socket->read (buffer.data(), maxDatagramSize, false,
                                                 senderIp, senderPort);

            if (bytesRead < 0)
            {
                errors.fetch_add (1, std::memory_order_relaxed);
                continue;
            }

            if (bytesRead == 0)
                continue;

            /*  A zero-length datagram is legal UDP and is not an OSC packet;
                it is counted as received and handed on, because deciding what
                bytes mean is the codec's job and not this one's. */
            Datagram datagram;
            datagram.bytes.assign (buffer.begin(),
                                   buffer.begin() + static_cast<std::ptrdiff_t> (bytesRead));
            datagram.senderIp = senderIp.toStdString();
            datagram.senderPort = senderPort;

            //  Shown to the monitor as it arrived, before anybody has judged it.
            if (auto* watching = tap.load (std::memory_order_acquire); watching != nullptr && watching->isListening())
                watching->record (monitor::Direction::in, monitor::Medium::osc, monitor::Road::udp,
                                  monitor::peerText (datagram.senderIp, senderPort).view(),
                                  datagram.bytes.data(), datagram.bytes.size());

            received.fetch_add (1, std::memory_order_relaxed);
            onDatagram (std::move (datagram));
        }
    }

    //==============================================================================
    bool UdpEndpoint::send (const std::string& host, int destinationPort,
                            const std::uint8_t* data, std::size_t size)
    {
        if (data == nullptr || size == 0 || destinationPort <= 0)
            return false;

        /*  A NUMBER, OR NOTHING IS SENT (audit 2026-12-24, A38). Most callers
            are on the tick thread, and the socket resolves a name before it
            writes: a device typed as `desk.example` on a network whose DNS
            does not answer stopped the tick, and GO and Esc with it, for ten
            seconds a send. The send fails as one to nobody does, and
            `loadMountFromBundle` says why on the device's own line. */
        if (! isIpv4Literal (host))
            return false;

        /*  A sender of its own when this endpoint is not receiving, so a caller
            can send without binding anything - which is what a test driving
            another endpoint needs, and what an outbound-only client is. Made
            only then (namespace draft §88): made for every datagram, as it was,
            a socket was opened, set up and closed beside each of a big cue's
            five thousand sends from the bound one. */
        int written = 0;

        if (socket != nullptr)
        {
            written = socket->write (juce::String (host), destinationPort, data, static_cast<int> (size));
        }
        else
        {
            juce::DatagramSocket sender;
            written = sender.write (juce::String (host), destinationPort, data, static_cast<int> (size));
        }

        //  What left, shown to the monitor: a send the socket refused did not cross the wire.
        if (written == static_cast<int> (size))
            if (auto* watching = tap.load (std::memory_order_acquire); watching != nullptr && watching->isListening())
                watching->record (monitor::Direction::out, monitor::Medium::osc, monitor::Road::udp,
                                  monitor::peerText (host, destinationPort).view(), data, size);

        return written == static_cast<int> (size);
    }

    bool UdpEndpoint::send (const std::string& host, int destinationPort,
                            const std::vector<std::uint8_t>& bytes)
    {
        return send (host, destinationPort, bytes.data(), bytes.size());
    }
}
