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

#include <wfg/engine/oscquery/OscQueryServer.h>

#include <wfg/engine/monitor/TrafficTap.h>
#include <wfg/engine/oscquery/RequestGuard.h>
#include <wfg/engine/oscquery/Subscriptions.h>

#include <wfg/engine/json/JsonValue.h>
#include <wfg/engine/json/JsonWrite.h>
#include <wfg/engine/osc/OscAddress.h>

#include <juce_simpleweb/juce_simpleweb.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace wfg::oscquery
{
    namespace
    {
        /*  THE QUERY COMES FROM `request->query_string`, NOT FROM THE PATH.

            Simple-Web-Server splits them when it parses the request line
            (common/utility.hpp:254-275): `path` is everything up to the `?` and
            `query_string` is everything after it. An earlier version of this
            file searched `path` for a `?`, found none, and therefore treated
            every attribute query as a plain GET - `?VALUE` on a container came
            back as 200 with the whole subtree instead of 204, and `?HOST_INFO`
            returned the tree instead of the host block. Both looked like
            working replies, which is what made it worth a comment.

            Nothing here re-parses or re-encodes either field. juce::URL would
            turn OSCQuery's bare `?HOST_INFO` into `?HOST_INFO=`, which no
            server matching the spec will recognise; WFS-DIY hit exactly that
            and abandoned juce::URL in its own OSCQuery client. */

        /*  An OSCQuery attribute query is a BARE key: `?VALUE`, not `?VALUE=`.
            Anything carrying a `=` or a `&` is a form submission, which this
            server has no notion of, and is refused rather than half-read. */
        bool isBareKey (const std::string& query)
        {
            return ! query.empty()
                     && query.find ('=') == std::string::npos
                     && query.find ('&') == std::string::npos;
        }

        constexpr const char* jsonMime = "application/json";
        constexpr const char* textMime = "text/plain";

        /*  WHERE THE CLIENT LIVES, and it is reserved rather than merely used.

            `/ui` is not an OSCQuery address on this server: a request for it is
            answered with a file before anything looks in the tree. A mount that
            declared this prefix would therefore be published and unreachable at
            once - visible in a tree dump and answering HTML to anybody who
            asked for it over HTTP - so the mount reader refuses it, the same
            answer it already gives to a prefix of "/". */
        constexpr const char* clientPrefix = "/ui";

        /*  THE PREFIX ITSELF, OR THE PREFIX AND A SLASH - one rule for `/ui`
            and for every route, so the two cannot come to disagree about where
            a prefix ends. Comparing the leading letters alone is the version
            that is easy to write and wrong: a route at `/media` would answer
            for `/mediaserver`, which is somebody's perfectly ordinary address,
            and the tree would never hear of it. */
        bool isAtOrUnder (std::string_view path, std::string_view prefix)
        {
            return path.substr (0, prefix.size()) == prefix
                     && (path.size() == prefix.size() || path[prefix.size()] == '/');
        }

        /*  A slash first, at least one character after it, and no slash last.
            An empty prefix would match every path there is, `/` the same, and
            a trailing slash would make `isAtOrUnder` want two. */
        bool isRoutePrefix (const std::string& prefix)
        {
            return prefix.size() > 1 && prefix.front() == '/' && prefix.back() != '/';
        }

        /*  The four statuses a route may answer, and 500 for the rest (see
            `RouteReply`). */
        SimpleWeb::StatusCode statusCodeFor (int status)
        {
            switch (status)
            {
                case 200: return SimpleWeb::StatusCode::success_ok;
                case 400: return SimpleWeb::StatusCode::client_error_bad_request;
                case 404: return SimpleWeb::StatusCode::client_error_not_found;
                default:  break;
            }

            return SimpleWeb::StatusCode::server_error_internal_server_error;
        }

        /*  The fields the server writes itself, whatever a route puts in its
            `headers`: the type from `contentType`, and the length - or its
            absence - from the body. */
        bool isServersOwnField (const std::string& name)
        {
            return SimpleWeb::case_insensitive_equal (name, "Content-Type")
                     || SimpleWeb::case_insensitive_equal (name, "Content-Length")
                     || SimpleWeb::case_insensitive_equal (name, "Transfer-Encoding");
        }

        /*  WHAT A ROUTE THAT THREW IS ANSWERED WITH, whatever it threw: a 500,
            one line of text, and `no-store` like every refusal a route writes
            for itself. A failure is the least lasting answer there is - the
            next request may well succeed - and a browser that kept this one
            would go on showing it after whatever threw had stopped throwing.
            The reason is fixed text and never `what()`: a message written for
            whoever debugs the handler is not one to hand to anybody who can
            reach the port - and what `answerRoute`'s second catch catches has
            no `what()` to give. */
        RouteReply failedRoute()
        {
            RouteReply reply;
            reply.status = 500;
            reply.contentType = textMime;
            reply.body = "the route failed while answering\n";
            reply.headers.emplace_back ("Cache-Control", "no-store");
            return reply;
        }

        /*  The content type for a file, by extension. Unknown is served as
            bytes rather than guessed at: a browser told the wrong type does
            something confidently wrong. */
        std::string mimeFor (const juce::File& file)
        {
            const auto extension = file.getFileExtension().toLowerCase();

            if (extension == ".html")  return "text/html; charset=utf-8";
            if (extension == ".js")    return "text/javascript; charset=utf-8";

            /*  `.mjs` IS `.js`, and it has to be said out loud because a
                browser refuses a module served as anything else. The console
                becomes a set of ES modules loaded from this directory with no
                build step (§3.17), and an `import` whose reply carries
                `application/octet-stream` is blocked before it is parsed - a
                failure that shows up as a blank page and a console line about
                a MIME type, never as a 404, so the missing extension reads as
                a bug in the client. */
            if (extension == ".mjs")   return "text/javascript; charset=utf-8";

            if (extension == ".css")   return "text/css; charset=utf-8";
            if (extension == ".json")  return "application/json";
            if (extension == ".svg")   return "image/svg+xml";
            if (extension == ".png")   return "image/png";
            if (extension == ".woff2") return "font/woff2";

            return "application/octet-stream";
        }
    }

    //==========================================================================
    struct OscQueryServer::Impl final : public SimpleWebSocketServer::Listener,
                                        public SimpleWebSocketServer::RequestHandler
    {
        SimpleWebSocketServer server;
        Subscriptions subscriptions;
        Namespace* target = nullptr;
        OscQueryServer* owner = nullptr;

        /*  Read on an HTTP thread and written before the server starts, which
            is the only ordering this needs: `serveClientFrom` is called while
            the engine is being wired and never again. */
        juce::File clientDirectory;

        /*  The same ordering, and this time enforced rather than trusted:
            `serveRoute` refuses to add one while the server runs, because a
            vector the HTTP thread is walking must not grow under it. Starting
            the server thread is what publishes these to it. */
        struct Route
        {
            std::string prefix;
            RouteHandler handler;
        };

        std::vector<Route> routes;

        /*  The side door and its prefix (`setPeerDoor`), set before the server
            starts and read on its thread, as the routes are. */
        std::string doorPrefix;
        PeerDoor* door = nullptr;

        /*  THE STREAMS (namespace draft §68, ANQ, ANR): which connections asked
            for a bundle a tick, of which subtree, and how many of the frames
            already handed to each are not yet written to its socket. Touched
            from two threads, as the subscriptions are - STREAM, UNSTREAM and a
            close on the server's, the per-tick send on the tick thread - under
            one lock held for a map operation and never across a send.

            THE COUNT IS SHARED with the send's completion, which runs on the
            server's thread when the frame has gone to the socket, or when the
            connection failed and every queued frame is answered at once. A
            fresh STREAM gets a fresh count: the old frames still in flight
            then answer one nobody reads, which is harmless. */
        struct Stream
        {
            std::string prefix;
            std::shared_ptr<std::atomic<int>> unsent = std::make_shared<std::atomic<int>> (0);
        };

        std::mutex streamsMutex;
        std::map<ConnectionId, Stream> streams;

        /*  WHO SAID HELLO (namespace draft §68, ANT): a remote's own identifier
            and the name somebody gave it, by connection, under the streams'
            lock. A fact about tonight and never about the show: nothing here
            reaches the document or the log, and a connection's entry goes with
            it. */
        struct Hello
        {
            std::string id;
            std::string name;
        };

        std::map<ConnectionId, Hello> hellos;

        /*  Every frame of the stream carries the tick first, under this address
            whatever the prefix: it is the heartbeat (ANQ). */
        static constexpr const char* tickAddress = "/godot/engine/tick";

        /*  ANR's ceiling: two seconds of ticks handed to a connection and not
            yet written. Not the frames on the wire - the socket's own buffer
            holds far more than a hundred small ones - so a connection this far
            behind has had its buffer full for a while. */
        static constexpr int streamBacklog = 100;

        /*  AND ANYTHING ELSE SENT TO A CONNECTION (audit 2026-12-26, B136): a
            tablet asleep with its socket open was let go by the stream and went
            on being queued every cue's news, for as long as the connection
            lasted. Counted whatever they carry; this many not yet written, or a
            stream given up, and nothing more is queued for it but the close.

            AND NONE WRITTEN FOR A WHILE (audit 2026-12-27, osc-1). Sixty cues
            deleted are eight thousand addresses that go in one tick, a frame
            each, and the one thread that writes them had not begun: a page that
            read everything was cut off, and the backup's link with it. One that
            is reading has something written every moment. Past `mostBytes` it is
            given up all the same, or a tablet asleep would hold as much as three
            seconds of news can weigh. */
        static constexpr int mostUnsent = 4000;
        static constexpr std::int64_t stuckMs = 3000;
        static constexpr std::int64_t mostBytes = 64 * 1024 * 1024;

        struct Backlog
        {
            std::atomic<int> unsent { 0 };
            std::atomic<std::int64_t> bytes { 0 };
            std::atomic<std::int64_t> wroteAt { 0 };        ///< the steady clock's milliseconds when one last went
            std::atomic<bool> givenUp { false };
        };

        static std::int64_t nowMs() noexcept
        {
            return std::chrono::duration_cast<std::chrono::milliseconds> (
                       std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        std::mutex backlogsMutex;
        std::map<std::string, std::shared_ptr<Backlog>> backlogs;     ///< by juce_simpleweb's own name for a connection

        std::shared_ptr<Backlog> backlogOf (const std::string& connection)
        {
            const std::lock_guard<std::mutex> held (backlogsMutex);
            auto& known = backlogs[connection];

            if (known == nullptr)
                known = std::make_shared<Backlog>();

            return known;
        }

        void forgetBacklog (const std::string& connection)
        {
            const std::lock_guard<std::mutex> held (backlogsMutex);
            backlogs.erase (connection);
        }

        /** Queued, and counted until it is written; false for a connection given up. */
        template <typename Connection>
        bool sendCounted (const std::string& name, const std::shared_ptr<Connection>& connection,
                          std::shared_ptr<WsServer::OutMessage> message, unsigned char opcode)
        {
            const auto backlog = backlogOf (name);

            if (backlog->givenUp.load (std::memory_order_relaxed))
                return false;

            const auto waiting = backlog->unsent.load (std::memory_order_relaxed);

            if (waiting >= mostUnsent
                  && (nowMs() - backlog->wroteAt.load (std::memory_order_relaxed) > stuckMs
                        || backlog->bytes.load (std::memory_order_relaxed) >= mostBytes))
            {
                backlog->givenUp.store (true, std::memory_order_relaxed);
                connection->send_close (1008, "too far behind - connect again");
                return false;
            }

            //  From nothing waiting, the time counts from here.
            if (waiting <= 0)
                backlog->wroteAt.store (nowMs(), std::memory_order_relaxed);

            const auto weighs = static_cast<std::int64_t> (message->size());
            backlog->unsent.fetch_add (1, std::memory_order_relaxed);
            backlog->bytes.fetch_add (weighs, std::memory_order_relaxed);
            connection->send (std::move (message),
                              [backlog, weighs] (const SimpleWeb::error_code&)
                              {
                                  backlog->unsent.fetch_sub (1, std::memory_order_relaxed);
                                  backlog->bytes.fetch_sub (weighs, std::memory_order_relaxed);
                                  backlog->wroteAt.store (nowMs(), std::memory_order_relaxed);
                              },
                              opcode);
            return true;
        }

        /*  Whether raw OSC bytes are a message under the door's prefix, read
            before decoding: an OSC message begins with its address. And from
            RD.7 a bundle whose first message is one - a tick's stream from a
            leader at the other end of a connection it dialled: `#bundle`, its
            time tag, the first element's size, then that element (20 bytes in). */
        bool forTheDoor (const std::uint8_t* bytes, std::size_t size) const noexcept
        {
            if (doorPrefix.empty() || bytes == nullptr)
                return false;

            const auto under = [this] (const std::uint8_t* at, std::size_t left)
            {
                return left > doorPrefix.size() && std::memcmp (at, doorPrefix.data(), doorPrefix.size()) == 0;
            };

            static constexpr char bundleHead[8] = { '#', 'b', 'u', 'n', 'd', 'l', 'e', 0 };
            constexpr std::size_t firstElement = 20;

            if (size > firstElement && std::memcmp (bytes, bundleHead, sizeof (bundleHead)) == 0)
                return under (bytes + firstElement, size - firstElement);

            return under (bytes, size);
        }

        /*  THIS COMPUTER'S NAME, read once: what a Host header may say besides
            an address (RequestGuard.h). */
        const std::string computerName = juce::SystemStats::getComputerName().toStdString();

        static const std::string* headerOf (const SimpleWeb::CaseInsensitiveMultimap& header, const char* name)
        {
            const auto found = header.find (name);
            return found != header.end() ? &found->second : nullptr;
        }

        Impl()
        {
            server.addWebSocketListener (this);

            /*  A WEB PAGE FROM SOMEWHERE ELSE OPENS NO WEBSOCKET HERE (audit
                2026-12-24; RequestGuard.h): refused at the handshake with a
                403, before there is a connection to send a command down. */
            server.acceptHandshake = [this] (const SimpleWeb::CaseInsensitiveMultimap& header)
            {
                return guard::handshakeTaken (headerOf (header, "Host"), headerOf (header, "Origin"), computerName);
            };
        }

        ~Impl() override
        {
            server.removeWebSocketListener (this);
            server.removeHTTPRequestHandler (this);
        }

        //======================================================================
        //  HTTP.
        bool handleHTTPRequest (std::shared_ptr<HttpServer::Response> response,
                                std::shared_ptr<HttpServer::Request> request) override
        {
            if (target == nullptr)
                return false;

            /*  A REQUEST SENT TO A NAME THAT IS NOT THIS MACHINE'S is a page's,
                by way of a public name pointed here (RequestGuard.h): it reads
                nothing. 421, the status for a request that reached the wrong
                server, and a sentence for the person whose own odd name for
                this computer it turns out to be. */
            if (! guard::hostIsOurs (headerOf (request->header, "Host"), computerName))
            {
                response->write (SimpleWeb::StatusCode::client_error_misdirection_required,
                                 "Go.dot answers to its IP address, to localhost and to this computer's own name\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            if (request->method != "GET")
            {
                /*  405 and not 404. The resource is there; the verb is not one
                    this server has. A client told 404 would conclude the node
                    had gone away and stop asking. */
                response->write (SimpleWeb::StatusCode::client_error_method_not_allowed,
                                 "Go.dot serves GET only\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            const auto& path = request->path;
            const auto& query = request->query_string;

            /*  THE CLIENT COMES FIRST, before anything consults the tree, so
                that `/ui` is a file and not an address. It is answered here
                rather than after a failed lookup because "no such node" is a
                different and misleading thing to tell somebody who asked for a
                page. */
            if (isAtOrUnder (path, clientPrefix))
                return serveClient (response, path);

            /*  THEN THE ROUTES, still before the tree, and for the reasons
                `serveRoute` gives: a route is not an address, so it takes its
                query as it comes - `?HOST_INFO` included, which on a route's
                path is that route's to refuse - and it is answered without a
                snapshot and without the pattern refusal below. */
            for (const auto& route : routes)
                if (isAtOrUnder (path, route.prefix))
                    return answerRoute (response, route.handler, path, query);

            //  ?HOST_INFO is a question about the SERVER, and takes no path.
            if (query == "HOST_INFO")
            {
                tree::OscQueryJson::HostInfo info;
                info.oscPort = target->oscPort();
                info.wsPort = owner != nullptr ? owner->boundPort() : 0;

                response->write (SimpleWeb::StatusCode::success_ok,
                                 tree::OscQueryJson::hostInfo (info),
                                 { { "Content-Type", jsonMime } });
                return true;
            }

            const auto snapshot = target->snapshot();

            if (snapshot == nullptr)
            {
                response->write (SimpleWeb::StatusCode::server_error_service_unavailable,
                                 "no snapshot has been published yet\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            /*  A pattern is refused before anything looks it up, and with a
                reason that says which thing was wrong. Go.dot resolves an
                address to exactly one node; a client that put a star where a
                cue identifier belongs has asked for something Go.dot does not
                do, rather than named a node that is not there, and 404 would
                send it looking for a typo. */
            if (osc::containsWildcard (path))
            {
                response->write (SimpleWeb::StatusCode::client_error_bad_request,
                                 "Go.dot does not dispatch address patterns\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            if (! query.empty())
                return attributeQuery (response, snapshot, path, query);

            const auto json = tree::OscQueryJson::describe (*snapshot, path);

            if (json.empty())
            {
                response->write (SimpleWeb::StatusCode::client_error_not_found,
                                 "no such node: " + path + "\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            response->write (SimpleWeb::StatusCode::success_ok, json,
                             { { "Content-Type", jsonMime } });
            return true;
        }

        bool serveClient (std::shared_ptr<HttpServer::Response> response,
                          const std::string& path)
        {
            if (clientDirectory == juce::File())
            {
                response->write (SimpleWeb::StatusCode::client_error_not_found,
                                 "no client is being served here. Start the engine with "
                                 "--ui=<directory> to serve one.\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            auto relative = path.substr (std::string (clientPrefix).size());

            while (! relative.empty() && relative.front() == '/')
                relative.erase (relative.begin());

            if (relative.empty())
                relative = "index.html";

            /*  NO WAY OUT OF THE DIRECTORY, and the check is on the path once
                tidied rather than on the text of the request. Refusing strings
                that contain ".." is the version everybody writes and it is not
                enough: an encoding the request parser has already unescaped
                walks straight past it. `getChildFile` folds every ".." away and
                `isAChildOf` asks whether what is left lies under the directory,
                which stops a ".." and an absolute path. Both compare path text:
                a symbolic link the operator put inside the --ui directory is
                followed, deliberately.

                This server binds an interface and answers anybody who can reach
                it - that is what makes a tablet work - so "it is only ever
                localhost" is not a thing to rely on. */
            const auto file = clientDirectory.getChildFile (juce::String (relative));

            if (! file.isAChildOf (clientDirectory) || ! file.existsAsFile())
            {
                response->write (SimpleWeb::StatusCode::client_error_not_found,
                                 "no such file: " + relative + "\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            /*  BYTES, AND NOT TEXT, because `mimeFor` above already promises
                `.png` and `.woff2`. `loadFileAsString` decodes what it reads as
                UTF-8 and re-encodes it on the way out, which is the identity
                only for a file that was valid UTF-8 to begin with; a PNG is
                not, so every byte the decoder cannot place came back as a
                replacement character and the image arrived corrupt with a 200
                and the right content type in front of it. Nothing said so,
                which is what made it worth paying before a client shipped an
                icon. */
            juce::MemoryBlock bytes;

            if (! file.loadFileAsData (bytes))
            {
                /*  500 and not 404: `existsAsFile` said it is there a moment
                    ago, so a failure now is a permission or a device, and
                    telling a client the file is missing sends it looking for
                    the wrong thing. */
                response->write (SimpleWeb::StatusCode::server_error_internal_server_error,
                                 "could not read: " + relative + "\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            /*  THE TWO-ARGUMENT CONSTRUCTOR IS HALF THE POINT of this change,
                and it is the silent half. A `std::string` built from a `const
                char*` alone stops at the first zero byte, and the ninth byte of
                every PNG is one - the top of the length in front of IHDR - so
                the pointer-only form would have served eight bytes of a
                four-kilobyte image, and served them with a 200. The length
                comes from the block instead, and `string_view` carries it
                through `Response::write` as far as `Content-Length`. */
            const auto* const raw = static_cast<const char*> (bytes.getData());
            const std::string served (raw != nullptr ? raw : "", bytes.getSize());

            /*  NOT CACHED, because the page is being edited while the engine is
                running and a stale copy after a refresh is a minute of somebody
                wondering why their change did nothing. */
            response->write (SimpleWeb::StatusCode::success_ok, served,
                             { { "Content-Type", mimeFor (file) },
                               { "Cache-Control", "no-store" } });
            return true;
        }

        bool answerRoute (std::shared_ptr<HttpServer::Response> response,
                          const RouteHandler& handler,
                          const std::string& path,
                          const std::string& query)
        {
            RouteReply reply;

            /*  INSIDE A CATCH, which nothing else in this file needs: the tree
                and the client directory are this server's own code, and a
                handler is not. The two arms are not worth the same, and what
                each is worth is what the layers below would have done without
                it:

                  * A `std::exception` is caught by juce_simpleweb as well,
                    round the function it hands every request to, and the
                    request is then dropped: the client reads its connection
                    closed and no reply at all. So the first arm buys a 500 and
                    a reason where there would have been an empty reply to
                    guess at - and nothing more, because the thread was never
                    in danger.

                  * Anything else - an int, a string literal, a library's own
                    type that does not derive from `std::exception` - passes
                    that catch, passes the one in juce_simpleweb's
                    `initServer`, which names `std::exception` too, leaves the
                    io service's `run()`, and is swallowed by `juce::Thread`
                    with an assertion and nothing else. The thread that ends
                    quietly is the one that carries every WebSocket: every
                    surface loses its subscriptions without a close frame,
                    while the server goes on saying it is connected - and
                    because it says so, the next `stop()` spins for ever in
                    juce_simpleweb's `stopInternal`, waiting for a flag only
                    the dead thread would have cleared. So the second arm is
                    the one that keeps the port alive and `stop()` returnable:
                    a colour bar that failed to build must not take every
                    subscription, and then the engine's shutdown, down with it.

                Either way the reply is the same 500, and the next request is
                answered as usual. */
            try
            {
                reply = handler (path, query);
            }
            catch (const std::exception&)
            {
                reply = failedRoute();
            }
            catch (...)
            {
                reply = failedRoute();
            }

            SimpleWeb::CaseInsensitiveMultimap fields { { "Content-Type", reply.contentType } };

            for (const auto& [name, value] : reply.headers)
                if (! isServersOwnField (name))
                    fields.emplace (name, value);

            /*  The body as a `string_view` of the whole string, so its zero
                bytes go out with the rest and `Content-Length` counts them -
                the same care `serveClient` above takes for a PNG. */
            response->write (statusCodeFor (reply.status), reply.body, fields);
            return true;
        }

        bool attributeQuery (std::shared_ptr<HttpServer::Response> response,
                             const std::shared_ptr<const tree::TreeSnapshot>& snapshot,
                             const std::string& path,
                             const std::string& query)
        {
            if (! isBareKey (query))
            {
                response->write (SimpleWeb::StatusCode::client_error_bad_request,
                                 "an OSCQuery attribute query is a bare key, "
                                 "such as ?VALUE\n",
                                 { { "Content-Type", textMime } });
                return true;
            }

            const auto attribute = tree::OscQueryJson::attribute (*snapshot, path, query);

            switch (attribute.result)
            {
                case tree::OscQueryJson::AttributeResult::found:
                    response->write (SimpleWeb::StatusCode::success_ok, attribute.json,
                                     { { "Content-Type", jsonMime } });
                    return true;

                case tree::OscQueryJson::AttributeResult::noSuchNode:
                    response->write (SimpleWeb::StatusCode::client_error_not_found,
                                     "no such node: " + path + "\n",
                                     { { "Content-Type", textMime } });
                    return true;

                case tree::OscQueryJson::AttributeResult::noSuchAttribute:
                    response->write (SimpleWeb::StatusCode::client_error_bad_request,
                                     "not an OSCQuery attribute: " + query + "\n",
                                     { { "Content-Type", textMime } });
                    return true;

                case tree::OscQueryJson::AttributeResult::notPresent:
                    /*  204 No Content, and the distinction is the point. The
                        node is real and the attribute is real; this node just
                        does not carry it. 404 would say the node is gone and a
                        JSON `null` would say the value IS null. */
                    response->write (SimpleWeb::StatusCode::success_no_content, "");
                    return true;
            }

            return false;
        }

        //======================================================================
        //  WebSocket.
        void connectionClosed (const juce::String& id, int, const juce::String&) override
        {
            const ConnectionId connection = originOf (id);

            subscriptions.drop (connection);
            forgetBacklog (id.toStdString());

            {
                const std::lock_guard<std::mutex> lock (streamsMutex);
                streams.erase (connection);
                hellos.erase (connection);
            }

            /*  And the touches. A surface that crashed mid-gesture would
                otherwise leave a node gated against everybody for the rest of
                the show (PRD 3.16). */
            if (target != nullptr)
                target->forget (connection);

            //  And the side door: a backup's connection gone is a follower gone (RD.5).
            if (door != nullptr)
                door->peerClosed (connection);
        }

        void connectionError (const juce::String& id, int, const juce::String&) override
        {
            connectionClosed (id, 0, {});
        }

        /*  Text frames are OSCQuery's control protocol: LISTEN and IGNORE, and
            Go.dot's STREAM and UNSTREAM (namespace draft §68). */
        void messageReceived (const juce::String& id, const juce::String& message) override
        {
            const ConnectionId connection = originOf (id);
            const auto parsed = json::parse (message.toStdString());

            if (! parsed.value.has_value() || ! parsed.value->isObject())
                return;

            const auto* command = parsed.value->find ("COMMAND");
            const auto* data = parsed.value->find ("DATA");

            if (command == nullptr || ! command->isString()
                || data == nullptr || ! data->isString())
                return;

            const auto& address = data->asString();

            /*  HELLO is not an address: `<id>\t<name>` (ANT). An id is what the
                remote drew at install, so a tablet is the same tablet across
                reconnects; one with no id, or a tab or a line break inside
                either part, is not kept - each would break the one-a-line,
                tab-separated row it is read back from. */
            if (command->asString() == "HELLO")
            {
                const auto tab = address.find ('\t');
                Hello hello { address.substr (0, tab), tab == std::string::npos ? std::string {} : address.substr (tab + 1) };

                const auto clean = [] (const std::string& part)
                {
                    return part.find_first_of ("\t\r\n") == std::string::npos;
                };

                if (hello.id.empty() || ! clean (hello.id) || ! clean (hello.name))
                    return;

                const std::lock_guard<std::mutex> lock (streamsMutex);
                hellos.insert_or_assign (connection, std::move (hello));
                return;
            }

            /*  A pattern is not a subscription. The decoder refuses patterns
                everywhere else, and accepting one here would make this the only
                place in the engine where a wildcard meant something. */
            if (! osc::isValidAddress (address))
                return;

            if (command->asString() == "LISTEN")
                subscriptions.listen (connection, address);
            else if (command->asString() == "IGNORE")
                subscriptions.ignore (connection, address);
            else if (command->asString() == "STREAM")
            {
                /*  ONE PREFIX PER CONNECTION: a second STREAM replaces the
                    first, from the next tick (ANQ). */
                const std::lock_guard<std::mutex> lock (streamsMutex);
                streams.insert_or_assign (connection, Stream { address });
            }
            else if (command->asString() == "UNSTREAM")
            {
                const std::lock_guard<std::mutex> lock (streamsMutex);
                streams.erase (connection);
            }
        }

        /*  Binary frames are OSC: a node write or a command. */
        void dataReceived (const juce::String& id, const juce::MemoryBlock& data) override
        {
            if (target == nullptr)
                return;

            const auto* const bytes = static_cast<const std::uint8_t*> (data.getData());
            const auto forDoor = forTheDoor (bytes, data.getSize());

            if (owner != nullptr)
            {
                owner->inbound.fetch_add (1, std::memory_order_relaxed);

                /*  Shown to the monitor as it arrived, a malformed frame included
                    - but not the redundancy link's, ten pings a second that are
                    no page's traffic. */
                if (auto* watching = owner->tap.load (std::memory_order_acquire);
                      ! forDoor && watching != nullptr && watching->isListening())
                    watching->record (monitor::Direction::in, monitor::Medium::osc, monitor::Road::page,
                                      id.toStdString(), bytes, data.getSize());
            }

            const auto decoded = osc::decode (bytes, data.getSize());

            /*  A malformed frame is dropped here and NOT forwarded. It never
                became a command, so there is nothing to reject; the engine's
                `X` record is written by whoever owns the log, from the reason
                and the bytes. Guessing at it would be inventing a message the
                client never sent, which is the one thing the codec exists to
                refuse. */
            if (! decoded.ok)
                return;

            /*  THE SIDE DOOR (RD.5): a message under its prefix is the link's -
                a hello, a ping - and never a write. It does not become an event
                and is in no log; with no door it is dropped, for the same
                reason. From RD.7 a bundle that opens with one is the link's too:
                a tick's stream from a leader that dialled this machine. */
            if (forDoor)
            {
                if (door != nullptr)
                    door->peerMessage (originOf (id), decoded.packet);

                return;
            }

            target->write (originOf (id), decoded.packet);
        }

        //======================================================================
        /*  juce_simpleweb's connection id is already `<ip>:<port>`
            (SimpleWebSocketServer.cpp:275), which is exactly the shape the
            event log's origin wants. Prefixed rather than rebuilt so the two
            can never drift. */
        static ConnectionId originOf (const juce::String& id)
        {
            return "ws:" + id.toStdString();
        }
    };

    //==========================================================================
    OscQueryServer::OscQueryServer() : impl (std::make_unique<Impl>())
    {
        impl->owner = this;
    }

    OscQueryServer::~OscQueryServer()
    {
        stop();
    }

    //==========================================================================
    void OscQueryServer::serveClientFrom (const juce::File& directory)
    {
        impl->clientDirectory = directory;
    }

    void OscQueryServer::serveRoute (std::string prefix, RouteHandler handler)
    {
        if (running.load (std::memory_order_relaxed) || ! isRoutePrefix (prefix) || ! handler)
            return;

        impl->routes.push_back ({ std::move (prefix), std::move (handler) });
    }

    void OscQueryServer::setPeerDoor (std::string prefix, PeerDoor* door)
    {
        if (running.load (std::memory_order_relaxed))
            return;

        impl->doorPrefix = std::move (prefix);
        impl->door = door;
    }

    bool OscQueryServer::sendTo (const std::string& origin, const std::uint8_t* data, std::size_t size)
    {
        if (! running.load (std::memory_order_relaxed) || origin.rfind ("ws:", 0) != 0)
            return false;

        if (! sendBinary (origin.substr (3), data, size))
            return false;

        outbound.fetch_add (1, std::memory_order_relaxed);
        return true;
    }

    bool OscQueryServer::sendBinary (const std::string& connectionId, const std::uint8_t* data, std::size_t size)
    {
        /*  ONE LOOKUP UNDER THE MAP'S OWN LOCK, and a copy of the pointer that
            keeps the connection alive while it is written to. juce_simpleweb's
            own `sendTo` asks `contains` and then `operator[]` under two separate
            locks, and a connection that closed between the two is a null
            pointer called - on the tick thread, which is where pushes and the
            link's records are sent from. */
        const auto connection = impl->server.connectionMap[juce::String (connectionId)];

        if (connection == nullptr)
            return false;

        auto message = std::make_shared<WsServer::OutMessage>();
        message->write (reinterpret_cast<const char*> (data), static_cast<std::streamsize> (size));
        return impl->sendCounted (connectionId, connection, std::move (message), 130);   // 130: one binary frame
    }

    bool OscQueryServer::start (int portToBind, Namespace& nameSpace)
    {
        if (running.load (std::memory_order_relaxed))
            return false;

        if (portToBind < 0)
            return false;

        impl->target = &nameSpace;
        impl->server.addHTTPRequestHandler (impl.get());

        /*  THE SAME PORT AGAIN AT ONCE, on Linux and macOS (namespace draft §58,
            RD.5): a main that went away and is started again must come back on
            5010 straight away, where its backup is dialling, and not a minute
            later. A server that stops closes its connections first, and each
            one it closed lingers in TIME_WAIT on this port; without
            SO_REUSEADDR a POSIX bind refuses the port while any does. With it,
            the bind is let past those and still refused beside another server
            listening on the port, so two serves on one machine still collide
            as they should. NOT ON WINDOWS, where the same option lets a second
            process listen on a port somebody already holds - and where a
            lingering connection never stood in a listener's way. */
       #if defined (_WIN32)
        constexpr auto reuseAddress = false;
       #else
        constexpr auto reuseAddress = true;
       #endif

        impl->server.start (portToBind, {}, {}, reuseAddress);

        /*  isConnected is set from the server's own thread once asio has bound.
            Waited on rather than assumed: a caller that started making requests
            immediately would race the bind and see connection refused.

            The port is waited on SEPARATELY, and it is not redundant.
            isConnected is set in the server thread's body immediately after
            http->start() has POSTED httpStartCallback - before ioService->run()
            has had a chance to dispatch it, and that callback is the only thing
            that ever writes the granted port. So a caller released by
            isConnected alone can read the port asked for rather than the one
            granted, which for an ephemeral bind is 0. It then reports success
            with a port nobody is listening on, and every request against it
            fails with a status of 0 - which is what reddened macOS CI, at
            whichever test case happened to lose the race.

            Only 0 has to be excluded. A caller that named a port already has it
            in `port` before the thread starts, so this waits on nothing extra;
            a granted port is never 0. */
        const auto ready = [this] { return impl->server.isConnected && impl->server.port != 0; };

        for (int i = 0; i < 2000 && ! ready(); ++i)
            juce::Thread::sleep (5);

        if (! ready())
        {
            impl->server.stop();
            impl->server.removeHTTPRequestHandler (impl.get());
            impl->target = nullptr;
            return false;
        }

        /*  The port the server actually got, which is only the same as the one
            asked for when a non-zero one was asked for. Read from the module
            rather than echoed back from the argument: that echo is exactly the
            bug the fork fix removed, and reproducing it here would put it back
            one layer up. */
        port.store (impl->server.port, std::memory_order_relaxed);
        running.store (true, std::memory_order_relaxed);
        return true;
    }

    void OscQueryServer::stop()
    {
        if (! running.exchange (false, std::memory_order_relaxed))
            return;

        impl->server.removeHTTPRequestHandler (impl.get());
        impl->server.stop();
        impl->target = nullptr;
        port.store (0, std::memory_order_relaxed);
    }

    //==========================================================================
    void OscQueryServer::publishChanges (const tree::TreeDiff& diff,
                                         const tree::TreeSnapshot& current,
                                         const std::string& causedBy)
    {
        if (! running.load (std::memory_order_relaxed) || impl->target == nullptr)
            return;

        /*  Structure first, then values. A client told that a node's value
            changed before it has been told the node exists has to guess; told
            in this order it never does. */
        /*  QUOTED, as JSON says (namespace draft §130, BGA): `"` and `\` are
            printable and allowed in an OSC address, and a mounted device's
            address with one in it went out as a frame no client could parse -
            its tree then went stale with nothing said. */
        for (const auto& address : diff.added)
            broadcastText ("{\"COMMAND\": \"PATH_ADDED\", \"DATA\": " + json::quote (address) + "}");

        for (const auto& address : diff.removed)
            broadcastText ("{\"COMMAND\": \"PATH_REMOVED\", \"DATA\": " + json::quote (address) + "}");

        for (const auto& address : diff.valueChanged)
        {
            /*  WHO LISTENS FIRST (namespace draft §88): a GO of a cue of 5,300
                messages changes 5,300 values, and each was looked up and
                encoded before anybody was asked whether they listened. */
            const auto listeners = impl->subscriptions.listenersOf (address);

            if (listeners.empty())
                continue;

            const auto* node = current.find (address);

            if (node == nullptr || node->values.empty())
                continue;

            /*  ONE message per node per tick, carrying the value it HAS now -
                not the succession it passed through during the tick. That is
                the whole of the coalescing, and it falls out of reading the
                published snapshot rather than the stream of writes. */
            const auto packet = osc::Packet::message (address, node->values);

            std::string error;
            const auto encoded = osc::encode (packet, error);

            if (! encoded.has_value())
                continue;       // a value the wire cannot carry; nothing to send

            for (const auto& connection : listeners)
            {
                if (! impl->target->shouldPush (connection, address, causedBy))
                    continue;

                if (! sendBinary (connection.substr (3), encoded->data(), encoded->size()))   // drop "ws:"
                    continue;

                outbound.fetch_add (1, std::memory_order_relaxed);

                if (auto* watching = tap.load (std::memory_order_acquire);
                      watching != nullptr && watching->isListening())
                    watching->record (monitor::Direction::out, monitor::Medium::osc, monitor::Road::page,
                                      std::string_view (connection).substr (3), encoded->data(), encoded->size());
            }
        }

        publishStreams (diff, current);
    }

    //==========================================================================
    namespace
    {
        /*  Under a stream's prefix: the prefix itself, or anything below it at
            a slash - `/godot` takes `/godot/cue/...` and not `/godotish`. */
        bool isUnder (const std::string& address, const std::string& prefix)
        {
            if (address.size() < prefix.size() || address.compare (0, prefix.size(), prefix) != 0)
                return false;

            return address.size() == prefix.size() || prefix == "/" || address[prefix.size()] == '/';
        }

        /*  One tick's bundle for one prefix: the tick first, then every node
            under the prefix that appeared or changed, with the value it has
            now. A node with no value - a container - says nothing.

            A VALUE THE WIRE CANNOT CARRY costs its own message and not the
            tick: the bundle is encoded whole first, as it nearly always
            succeeds, and only when it fails is each message tried alone and
            the ones that fail left out. */
        std::optional<std::vector<std::uint8_t>> encodeTick (const tree::TreeDiff& diff,
                                                             const tree::TreeSnapshot& current,
                                                             const std::string& prefix,
                                                             const char* tickAddress)
        {
            std::vector<osc::Packet> elements;
            elements.reserve (1 + diff.added.size() + diff.valueChanged.size());
            elements.push_back (osc::Packet::message (tickAddress, { osc::Value::int64 (current.tick()) }));

            const auto add = [&] (const std::vector<std::string>& addresses)
            {
                for (const auto& address : addresses)
                {
                    if (address == tickAddress || ! isUnder (address, prefix))
                        continue;

                    const auto* node = current.find (address);

                    if (node == nullptr || node->values.empty())
                        continue;

                    elements.push_back (osc::Packet::message (address, node->values));
                }
            };

            add (diff.added);
            add (diff.valueChanged);

            std::string error;

            if (auto whole = osc::encode (osc::Packet::bundle (osc::TimeTag {}, elements), error))
                return whole;

            std::vector<osc::Packet> carried;

            for (auto& element : elements)
                if (osc::encode (element, error).has_value())
                    carried.push_back (std::move (element));

            return osc::encode (osc::Packet::bundle (osc::TimeTag {}, std::move (carried)), error);
        }
    }

    void OscQueryServer::publishStreams (const tree::TreeDiff& diff, const tree::TreeSnapshot& current)
    {
        std::vector<std::pair<ConnectionId, Impl::Stream>> streaming;

        {
            const std::lock_guard<std::mutex> lock (impl->streamsMutex);

            if (impl->streams.empty())
                return;

            streaming.assign (impl->streams.begin(), impl->streams.end());
        }

        /*  ENCODED ONCE A TICK FOR EVERY CONNECTION ON A PREFIX (ANR), and
            nearly always there is one prefix: `/godot`. */
        std::map<std::string, std::shared_ptr<WsServer::OutMessage>> byPrefix;

        for (const auto& [connection, stream] : streaming)
        {
            const auto socket = impl->server.connectionMap[juce::String (connection.substr (3))];   // drop "ws:"

            if (socket == nullptr)
                continue;

            /*  LET GO (ANR): this connection has not taken two seconds of
                ticks. It is no longer streamed to, and it is told to close -
                behind what it has not taken, so a tablet that wakes reads its
                backlog and then the close, and connects again with a snapshot.
                The tick has not waited for it and never will. */
            if (stream.unsent->load (std::memory_order_relaxed) >= Impl::streamBacklog)
            {
                {
                    const std::lock_guard<std::mutex> lock (impl->streamsMutex);
                    impl->streams.erase (connection);
                }

                impl->backlogOf (connection.substr (3))->givenUp.store (true, std::memory_order_relaxed);
                socket->send_close (1008, "too far behind the stream - connect again");
                continue;
            }

            auto& message = byPrefix[stream.prefix];

            if (message == nullptr)
            {
                const auto encoded = encodeTick (diff, current, stream.prefix, Impl::tickAddress);

                if (! encoded.has_value())
                    continue;

                message = std::make_shared<WsServer::OutMessage>();
                message->write (reinterpret_cast<const char*> (encoded->data()),
                                static_cast<std::streamsize> (encoded->size()));
            }

            /*  ONE OutMessage SHARED by every connection on the prefix: the
                server writes it from its stream buffer without consuming it, as
                juce_simpleweb's own broadcast does. NOT SHOWN TO THE MONITOR,
                as the redundancy link's frames are not: fifty a second would
                bury the page's traffic it exists to show. */
            stream.unsent->fetch_add (1, std::memory_order_relaxed);
            socket->send (message,
                          [unsent = stream.unsent] (const SimpleWeb::error_code&)
                          {
                              unsent->fetch_sub (1, std::memory_order_relaxed);
                          },
                          130);   // 130: one binary frame
            outbound.fetch_add (1, std::memory_order_relaxed);
        }
    }

    std::size_t OscQueryServer::streamCount() const
    {
        const std::lock_guard<std::mutex> lock (impl->streamsMutex);
        return impl->streams.size();
    }

    //==========================================================================
    std::string OscQueryServer::remotesText() const
    {
        const std::lock_guard<std::mutex> lock (impl->streamsMutex);
        std::string text;

        for (const auto& [connection, hello] : impl->hellos)
        {
            if (! text.empty())
                text += '\n';

            text += connection + '\t' + hello.id + '\t' + hello.name;
        }

        return text;
    }

    int OscQueryServer::find (const std::string& remoteId, int seconds, const std::string& password)
    {
        if (! running.load (std::memory_order_relaxed) || remoteId.empty())
            return 0;

        std::vector<ConnectionId> found;

        {
            const std::lock_guard<std::mutex> lock (impl->streamsMutex);

            for (const auto& [connection, hello] : impl->hellos)
                if (hello.id == remoteId)
                    found.push_back (connection);
        }

        const auto data = password.empty() ? std::to_string (seconds) : std::to_string (seconds) + '\t' + password;
        const auto frame = "{\"COMMAND\": \"FIND\", \"DATA\": " + json::quote (data) + "}";
        int told = 0;

        for (const auto& connection : found)
        {
            const auto socket = impl->server.connectionMap[juce::String (connection.substr (3))];   // drop "ws:"

            if (socket == nullptr)
                continue;

            socket->send (frame);
            outbound.fetch_add (1, std::memory_order_relaxed);
            ++told;
        }

        return told;
    }

    void OscQueryServer::broadcastText (const std::string& message)
    {
        /*  THE CONNECTIONS COPIED UNDER THE MAP'S LOCK, AND WRITTEN TO OUTSIDE IT
            (audit 2026-12-26, B2). juce_simpleweb's own `send` walks the map
            with no lock, while the server's thread adds and removes entries as
            clients come and go: a cue that started as a tablet left read freed
            memory on the tick thread. The copy keeps each one alive while it is
            written to, as `sendBinary`'s does. */
        std::vector<std::pair<std::string, std::shared_ptr<WsServer::Connection>>> open;

        {
            auto& map = impl->server.connectionMap;
            const juce::ScopedLock lock (map.getLock());
            open.reserve (static_cast<std::size_t> (map.size()));

            for (std::decay_t<decltype (map)>::Iterator it (map); it.next();)
                open.emplace_back (it.getKey().toStdString(), it.getValue());
        }

        const auto text = std::make_shared<WsServer::OutMessage>();
        text->write (message.data(), static_cast<std::streamsize> (message.size()));

        for (const auto& [name, connection] : open)
            if (connection != nullptr)
                impl->sendCounted (name, connection, text, 129);    // 129: one text frame

        outbound.fetch_add (1, std::memory_order_relaxed);
    }

    //==========================================================================
    std::size_t OscQueryServer::connectionCount() const
    {
        return impl->subscriptions.connectionCount();
    }
}
