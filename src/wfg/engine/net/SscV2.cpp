// This file is part of Go.dot — https://github.com/pob31/go.dot
//
// Copyright (C) 2026 Pierre-Olivier Boulant
//
// Go.dot is free software: you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the Free Software
// Foundation, either version 3 of the License, or (at your option) any later
// version. Go.dot is distributed in the hope that it will be useful, but
// WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
// or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
// (LICENSE, at the repository root) for more details.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <wfg/engine/net/SscV2.h>

#include <wfg/engine/json/JsonValue.h>
#include <wfg/engine/json/JsonWrite.h>
#include <wfg/engine/net/Http.h>
#include <wfg/engine/net/TlsStream.h>
#include <wfg/engine/pair/Hold.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>

namespace wfg::net
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        constexpr int connectMs = 3000;
        constexpr int answerMs = 5000;
        constexpr std::size_t maxWaiting = 512;
        constexpr auto firstPause = std::chrono::milliseconds (500);
        constexpr auto longestPause = std::chrono::milliseconds (8000);

        /*  A stream that has said nothing for this long is taken for dead:
            a base station that went away without closing leaves a socket
            no read will ever end. */
        constexpr auto silence = std::chrono::seconds (60);

        const char* const subscriptions = "/api/ssc/state/subscriptions";

        bool sameWish (const SscV2Wanted& a, const SscV2Wanted& b)
        {
            return a.host == b.host && a.port == b.port && a.user == b.user && a.password == b.password
                && normalisedFingerprint (a.pin) == normalisedFingerprint (b.pin) && a.rx == b.rx && a.tx == b.tx
                && a.subscribe == b.subscribe;
        }

        /*  The rest of a response once its head is in: by its length, its
            chunks, or until the far end closes. */
        bool readBody (TlsStream& tls, std::string& buffer, const ResponseHead& head, std::string& body, std::string& problem)
        {
            const auto deadline = Clock::now() + std::chrono::milliseconds (answerMs);
            ChunkDecoder chunks;

            if (head.chunked)
                body = chunks.feed (buffer);
            else
                body = buffer;
            buffer.clear();

            const auto done = [&]
            {
                if (head.chunked)
                    return chunks.finished || ! chunks.problem.empty();
                if (head.contentLength >= 0)
                    return static_cast<long long> (body.size()) >= head.contentLength;
                return head.status == 204 || head.status == 304;
            };

            while (! done())
            {
                if (Clock::now() > deadline)
                {
                    problem = "the answer took too long";
                    return false;
                }

                std::string got;
                const auto n = tls.read (got, 50);

                if (n < 0)
                {
                    //  No length and no chunks: the close is the body's end.
                    if (! head.chunked && head.contentLength < 0)
                        return true;
                    problem = tls.problem();
                    return false;
                }

                body += head.chunked ? chunks.feed (got) : got;
            }

            if (head.contentLength >= 0 && static_cast<long long> (body.size()) > head.contentLength)
            {
                buffer = body.substr (static_cast<std::size_t> (head.contentLength));
                body.resize (static_cast<std::size_t> (head.contentLength));
            }

            if (! chunks.problem.empty())
            {
                problem = chunks.problem;
                return false;
            }

            return true;
        }

        std::optional<ResponseHead> readHead (TlsStream& tls, std::string& buffer, std::string& problem)
        {
            const auto deadline = Clock::now() + std::chrono::milliseconds (answerMs);

            for (;;)
            {
                if (auto head = takeHead (buffer, problem))
                    return head;

                if (! problem.empty())
                    return std::nullopt;

                if (Clock::now() > deadline)
                {
                    problem = "no answer came";
                    return std::nullopt;
                }

                if (tls.read (buffer, 50) < 0)
                {
                    problem = tls.problem();
                    return std::nullopt;
                }
            }
        }
    }

    struct SscV2Table::Worker
    {
        SscV2Wanted wanted;
        std::atomic<bool> stopping { false };
        std::atomic<bool> finished { false };

        mutable std::mutex lock;
        std::condition_variable woken;
        std::deque<std::string> outgoing;
        std::deque<SscV2Heard> heard;
        SscV2State state;
        std::thread thread;

        //  The worker's own, never touched by the tick.
        std::unique_ptr<TlsStream> stream;
        std::string streamBuffer;
        bool streamChunked = false;
        ChunkDecoder chunks;
        EventParser events;
        Clock::time_point lastHeard;
        std::unique_ptr<TlsStream> requests;
        std::string requestBuffer;
        std::deque<std::string> internal;
        bool closed = false;

        /*  WITH RX OFF, WHETHER IT IS THERE (audit 2026-12-27, osc-3): there is no
            stream to say, so the requests' own connection does. Made before
            anything is asked of it, and again after any that could not be. */
        bool reachable = false;

        /*  With Rx off (`stayReachable`): when the requests' connection was made, when the
            device was last known to be there, whether it closes each one after its answer,
            and how long to wait before the next try. */
        Clock::time_point madeAt {}, knownAt {};
        bool closesEach = false;
        bool hasAnswered = false;       // on the connection there is now
        std::chrono::milliseconds pause = firstPause;

        void setState (const char* now, std::string problem)
        {
            const std::lock_guard<std::mutex> held (lock);
            state.state = now;
            state.problem = std::move (problem);
        }

        void keep (std::string kind, std::string path, std::string text)
        {
            const std::lock_guard<std::mutex> held (lock);
            if (heard.size() < maxWaiting)
                heard.push_back ({ wanted.id, std::move (kind), std::move (path), std::move (text) });
        }

        /*  `forWork`: a command waiting ends it. NOT THE PAUSE BETWEEN TRIES
            (audit 2026-12-26, B53): with one waiting, a station restarting got
            hundreds of attempts a second. */
        void waitFor (std::chrono::milliseconds length, bool forWork = true)
        {
            std::unique_lock<std::mutex> held (lock);
            woken.wait_for (held, length, [this, forWork] { return stopping.load() || (forWork && ! outgoing.empty()); });
        }

        //  What was asked of a device that is not there is not asked of it later.
        void forgetOutgoing()
        {
            const std::lock_guard<std::mutex> held (lock);
            outgoing.clear();
        }

        /*  A CONNECTION, TRUSTED OR NOT AT ALL: the handshake, then the
            fingerprint against the pin - before anything is written. */
        std::unique_ptr<TlsStream> openTrusted (std::string& problem)
        {
            auto tls = std::make_unique<TlsStream>();

            if (! tls->open (wanted.host, wanted.port, connectMs, problem))
                return nullptr;

            {
                const std::lock_guard<std::mutex> held (lock);
                state.certificate = tls->fingerprint();
            }

            if (wanted.pin.empty())
            {
                problem = "not trusted yet: its certificate's SHA-256 is " + tls->fingerprint()
                        + " - trust it to go on";
                return nullptr;
            }

            if (normalisedFingerprint (wanted.pin) != normalisedFingerprint (tls->fingerprint()))
            {
                problem = "the certificate is not the one trusted: it is " + tls->fingerprint()
                        + " - another box, or this one reset";
                return nullptr;
            }

            return tls;
        }

        std::string requestText (const std::string& method, const std::string& path, const std::string& body,
                                 const std::string& accept) const
        {
            return requestOf (method, wanted.host, path, wanted.user, wanted.password, accept, body);
        }

        bool openStream (std::string& problem)
        {
            stream = openTrusted (problem);
            if (stream == nullptr)
                return false;

            streamBuffer.clear();

            if (! stream->write (requestText ("GET", subscriptions, {}, "text/event-stream")))
            {
                problem = stream->problem();
                stream.reset();
                return false;
            }

            const auto head = readHead (*stream, streamBuffer, problem);

            if (! head.has_value() || head->status != 200)
            {
                if (head.has_value())
                    problem = head->status == 401 ? std::string ("the device refused the login (HTTP 401)")
                                                  : "the subscription was refused: HTTP " + std::to_string (head->status)
                                                    + " " + head->reason;
                stream.reset();
                return false;
            }

            streamChunked = head->chunked;
            closed = false;
            chunks = ChunkDecoder {};
            events = EventParser {};
            lastHeard = Clock::now();
            hearStream (streamBuffer);
            streamBuffer.clear();
            return true;
        }

        void hearStream (const std::string& bytes)
        {
            const auto text = streamChunked ? chunks.feed (bytes) : bytes;

            for (const auto& event : events.feed (text))
            {
                if (event.name == "open")
                {
                    /*  THE SESSION, named: what to watch is added to it, and the
                        base station answers each with its values as they are
                        (SSCv2 2.3: "MUST report the initial values of the newly
                        added resources"). */
                    const auto parsed = json::parse (event.data);
                    const auto* uuid = parsed.ok() ? parsed.value->find ("sessionUUID") : nullptr;

                    if (uuid == nullptr || ! uuid->isString())
                        continue;

                    json::Array paths;
                    for (const auto& path : wanted.subscribe)
                        paths.emplace_back (path);

                    internal.push_back (std::string ("PUT ") + subscriptions + "/" + uuid->asString() + "/add\n"
                                        + json::write (json::Value (std::move (paths))));
                    continue;
                }

                //  The base station ending the session: opened again.
                if (event.name == "close")
                {
                    closed = true;
                    continue;
                }

                if (! event.data.empty())
                    keep ("event", {}, event.data);
            }
        }

        /*  ONE REQUEST, on the requests' own connection: the answer heard as
            a reply to its path, or said as an error. */
        void send (const std::string& rendered)
        {
            const auto newline = rendered.find ('\n');
            const auto line = rendered.substr (0, newline);
            const auto body = newline == std::string::npos ? std::string {} : rendered.substr (newline + 1);
            const auto space = line.find (' ');

            if (space == std::string::npos)
                return;

            const auto method = line.substr (0, space);
            const auto path = line.substr (space + 1);

            for (int attempt = 0; attempt < 2; ++attempt)
            {
                std::string problem;

                if (requests == nullptr)
                {
                    requests = openTrusted (problem);
                    requestBuffer.clear();

                    if (requests == nullptr)
                    {
                        reachable = false;
                        keep ("error", path, problem);
                        return;
                    }

                    madeAt = Clock::now();
                    hasAnswered = false;
                }

                if (! requests->write (requestText (method, path, body, {})))
                {
                    requests.reset();
                    continue;
                }

                const auto head = readHead (*requests, requestBuffer, problem);
                std::string answer;

                if (! head.has_value() || ! readBody (*requests, requestBuffer, *head, answer, problem))
                {
                    requests.reset();

                    //  A kept-alive connection the far end had dropped: once more on a new one.
                    if (attempt == 0 && ! head.has_value())
                        continue;

                    reachable = false;
                    keep ("error", path, problem);
                    return;
                }

                closesEach = head->closes;
                hasAnswered = true;
                knownAt = Clock::now();
                pause = firstPause;

                if (head->closes)
                    requests.reset();

                if (head->status >= 200 && head->status < 300)
                {
                    if (! answer.empty())
                        keep ("reply", path, answer);
                }
                else
                {
                    keep ("error", path, "HTTP " + std::to_string (head->status) + " " + head->reason
                                       + (answer.empty() ? std::string {} : ": " + answer.substr (0, 200)));
                }

                return;
            }

            reachable = false;
            keep ("error", path, "the device's connection went away");
        }

        /*  WITH RX OFF AND NOTHING TO SEND, WHETHER IT IS STILL THERE (proofread
            2026-12-28, 05-network 7). Nothing else reads the requests' connection
            then, so a station gone since the last command read as open until the
            next, which was taken, reported sent and thrown away. Its end is no
            proof - a station may close one left idle - so it is dialled again at
            once, and what is asked meanwhile goes out on the new one. Bytes
            nobody asked for are an end too: they would be read as the next
            answer.

            ONE THAT CLOSES EACH AFTER ITS ANSWER leaves none to read (audit
            2027-01-02, C67), and was never known to be gone: one is made every ten
            seconds, to see that it can be, and let go of. And ONE THAT TAKES A
            CONNECTION AND DROPS IT - at its limit of sessions, or starting up - is
            not reached: it was dialled again at once, eighteen times a second. One that
            has answered something was no such, whenever it closes after. */
        void stayReachable()
        {
            constexpr auto standing = std::chrono::seconds (1);
            constexpr auto unheard = std::chrono::seconds (10);
            std::string unasked;
            std::string problem;
            const auto now = Clock::now();

            if (requests == nullptr ? now - knownAt < unheard : requests->read (unasked, 0) == 0)
            {
                if (requests != nullptr && now - madeAt >= standing)
                    pause = firstPause;

                waitFor (std::chrono::milliseconds (50));
                return;
            }

            const auto isDropped = requests != nullptr && ! closesEach && ! hasAnswered && now - madeAt < standing;
            requests.reset();

            if (isDropped)
            {
                problem = "the device closes each connection as it is made";
            }
            else
            {
                requests = openTrusted (problem);
                requestBuffer.clear();
                madeAt = knownAt = Clock::now();
                hasAnswered = false;

                if (requests != nullptr)
                {
                    if (closesEach)
                        requests.reset();

                    return;
                }
            }

            reachable = false;
            setState ("retrying", problem);
            forgetOutgoing();

            if (isDropped)
            {
                waitFor (pause, false);
                pause = std::min (pause * 2, longestPause);
            }
        }

        void run()
        {
            while (! stopping)
            {
                if (wanted.rx && stream == nullptr)
                {
                    setState ("opening", {});
                    std::string problem;

                    if (! openStream (problem))
                    {
                        setState ("retrying", problem);
                        forgetOutgoing();
                        waitFor (pause, false);
                        pause = std::min (pause * 2, longestPause);
                        continue;
                    }

                    pause = firstPause;
                    forgetOutgoing();
                    setState ("open", {});
                }
                else if (! wanted.rx && wanted.tx && ! reachable)
                {
                    std::string problem;

                    if (requests == nullptr)
                    {
                        requests = openTrusted (problem);
                        requestBuffer.clear();
                    }

                    forgetOutgoing();

                    if (requests == nullptr)
                    {
                        setState ("retrying", problem);
                        waitFor (pause, false);
                        pause = std::min (pause * 2, longestPause);
                        continue;
                    }

                    //  The pause is as it was until this one has stood, or answered.
                    reachable = true;
                    madeAt = knownAt = Clock::now();
                    hasAnswered = false;
                    setState ("open", {});
                }

                if (stream != nullptr)
                {
                    std::string got;
                    const auto n = stream->read (got, 20);

                    if (n < 0 || closed || Clock::now() - lastHeard > silence)
                    {
                        setState ("retrying", n < 0 ? stream->problem()
                                                    : closed ? std::string ("the device closed the subscription")
                                                             : std::string ("the device went silent"));
                        stream.reset();
                        requests.reset();
                        forgetOutgoing();
                        waitFor (pause, false);
                        continue;
                    }

                    if (n > 0)
                    {
                        lastHeard = Clock::now();
                        hearStream (got);
                    }
                }

                std::string next;

                if (! internal.empty())
                {
                    next = std::move (internal.front());
                    internal.pop_front();
                }
                else
                {
                    const std::lock_guard<std::mutex> held (lock);
                    if (! outgoing.empty())
                    {
                        next = std::move (outgoing.front());
                        outgoing.pop_front();
                    }
                }

                if (! next.empty())
                    send (next);
                else if (stream == nullptr)
                    stayReachable();
            }

            stream.reset();
            requests.reset();
            setState ("closed", {});
            finished = true;
        }

        void stop()
        {
            {
                const std::lock_guard<std::mutex> held (lock);
                stopping = true;
            }
            woken.notify_all();
        }
    };

    SscV2Table::SscV2Table() = default;

    SscV2Table::~SscV2Table()
    {
        for (auto& [id, worker] : workers)
            worker->stop();
        for (auto& worker : retired)
            worker->stop();
        for (auto& [id, worker] : workers)
            if (worker->thread.joinable())
                worker->thread.join();
        for (auto& worker : retired)
            if (worker->thread.joinable())
                worker->thread.join();
    }

    void SscV2Table::reap()
    {
        retired.erase (std::remove_if (retired.begin(), retired.end(), [] (const std::shared_ptr<Worker>& worker)
                                       {
                                           if (! worker->finished)
                                               return false;
                                           if (worker->thread.joinable())
                                               worker->thread.join();
                                           return true;
                                       }),
                       retired.end());
    }

    void SscV2Table::reconcile (const std::vector<SscV2Wanted>& wanted)
    {
        const std::lock_guard<std::mutex> held (lock);
        reap();

        std::map<std::string, const SscV2Wanted*> byId;
        for (const auto& wish : wanted)
            if (! wish.host.empty() && wish.port > 0)
                byId[wish.id] = &wish;

        for (auto it = workers.begin(); it != workers.end();)
        {
            const auto found = byId.find (it->first);

            if (found == byId.end() || ! sameWish (it->second->wanted, *found->second))
            {
                it->second->stop();
                retired.push_back (it->second);
                it = workers.erase (it);
            }
            else
            {
                ++it;
            }
        }

        for (const auto& [id, wish] : byId)
        {
            if (workers.count (id) != 0)
                continue;

            auto worker = std::make_shared<Worker>();
            worker->wanted = *wish;
            auto* raw = worker.get();
            worker->thread = std::thread ([raw] { raw->run(); });
            workers[id] = std::move (worker);
        }
    }

    bool SscV2Table::request (const std::string& id, const std::string& rendered)
    {
        if (pair::isHeld (hold))
            return true;

        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);

        if (found == workers.end() || ! found->second->wanted.tx)
            return false;

        auto& worker = *found->second;
        {
            const std::lock_guard<std::mutex> workerHeld (worker.lock);

            /*  REFUSED WHILE IT IS AWAY, as every other link refuses (B53): kept,
                five hundred of them went out when it came back, a mute from
                minutes ago over what a hand had set since. */
            if (worker.state.state != "open")
                return false;

            if (worker.outgoing.size() >= maxWaiting)
                return false;
            worker.outgoing.push_back (rendered);
        }
        worker.woken.notify_all();
        return true;
    }

    std::vector<SscV2Heard> SscV2Table::take (std::size_t perDevice)
    {
        std::vector<SscV2Heard> out;
        const std::lock_guard<std::mutex> held (lock);

        for (auto& [id, worker] : workers)
        {
            const std::lock_guard<std::mutex> workerHeld (worker->lock);
            for (std::size_t n = 0; n < perDevice && ! worker->heard.empty(); ++n)
            {
                out.push_back (std::move (worker->heard.front()));
                worker->heard.pop_front();
            }
        }

        return out;
    }

    SscV2State SscV2Table::stateOf (const std::string& id) const
    {
        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);

        if (found == workers.end())
            return {};

        const std::lock_guard<std::mutex> workerHeld (found->second->lock);
        return found->second->state;
    }
}
