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

#include <wfg/engine/app/OpenShows.h>

#include <wfg/engine/app/Raise.h>

#include <cstdint>
#include <mutex>
#include <set>
#include <string>

namespace wfg::app
{
    namespace
    {
        /*  FNV-1a over the folded path: stable from one run and one build to
            the next, which std::hash does not promise, and short enough for a
            mutex's name. */
        juce::String keyOf (const juce::File& show)
        {
            auto path = show.getFullPathName();

            while (path.length() > 1 && (path.endsWithChar ('/') || path.endsWithChar ('\\')))
                path = path.dropLastCharacters (1);

           #if JUCE_WINDOWS || JUCE_MAC
            path = path.toLowerCase();
           #endif

            std::uint64_t hash = 14695981039346656037ull;

            for (const auto byte : path.toStdString())
            {
                hash ^= static_cast<std::uint8_t> (byte);
                hash *= 1099511628211ull;
            }

            return juce::String::toHexString (static_cast<juce::int64> (hash)).paddedLeft ('0', 16);
        }

        juce::String lockNameOf (const juce::String& key)
        {
            return "GoDot-show-" + key;
        }

        /*  The shows this process holds. Asked before the system is: a second
            claim by this process must fail, which a Windows mutex does and an
            fcntl lock does not, and a probe of one of them must never be made
            (heldElsewhere says why). */
        std::mutex heldHereMutex;
        std::set<std::string> heldHere;

        bool isHeldHere (const juce::String& key)
        {
            const std::lock_guard<std::mutex> guard (heldHereMutex);
            return heldHere.count (key.toStdString()) > 0;
        }

        /*  The process an entry names on its first line - the only line a
            Go.dot before §106 wrote - or nought for one that names nobody. */
        long processNamedIn (const juce::File& entry)
        {
            const auto named = juce::StringArray::fromLines (entry.loadFileAsString())[0].trim();

            if (named.isEmpty() || ! named.containsOnly ("0123456789"))
                return 0;

            return static_cast<long> (named.getLargeIntValue());
        }
    }

    juce::File OpenShow::defaultEntries()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("Go.dot").getChildFile ("open");
    }

    juce::File OpenShow::entryFor (const juce::File& show, const juce::File& entries)
    {
        return entries.getChildFile (keyOf (show) + ".pid");
    }

    OpenShow::OpenShow (const juce::String& keyToHold, const juce::File& entryToWrite)
        : key (keyToHold), lock (lockNameOf (keyToHold)), entry (entryToWrite)
    {
    }

    std::unique_ptr<OpenShow> OpenShow::claim (const juce::File& show, const juce::File& entries)
    {
        const auto key = keyOf (show);

        //  Held across the claim, so two in this process are taken in turn.
        const std::lock_guard<std::mutex> guard (heldHereMutex);

        if (heldHere.count (key.toStdString()) > 0)
            return nullptr;

        std::unique_ptr<OpenShow> open { new OpenShow (key, entryFor (show, entries)) };

        //  Refused, it is let go of unclaimed, which touches nothing (the destructor).
        if (! open->lock.enter (0))
            return nullptr;

        open->claimed = true;
        heldHere.insert (key.toStdString());

        /*  After the lock, never before: a file written by a process that
            then lost the race would name the wrong window. A file that cannot
            be written costs only the raise, so it is not fatal. */
        entries.createDirectory();
        open->entry.replaceWithText (juce::String (currentProcessId()) + "\n" + show.getFullPathName());

        //  A request to close a holder that crashed before taking it is not this window's (§106).
        open->entry.withFileExtension ("close").deleteFile();

        //  Nor is the agent port a crashed holder offered.
        open->entry.withFileExtension ("agent").deleteFile();

        return open;
    }

    OpenShow::~OpenShow()
    {
        /*  Never having held the show, it has nothing to give back - and
            `claim` may be letting it go with heldHereMutex still in hand. */
        if (! claimed)
            return;

        entry.deleteFile();
        entry.withFileExtension ("close").deleteFile();
        entry.withFileExtension ("agent").deleteFile();
        lock.exit();

        const std::lock_guard<std::mutex> guard (heldHereMutex);
        heldHere.erase (key.toStdString());
    }

    bool OpenShow::heldElsewhere (const juce::File& show)
    {
        const auto key = keyOf (show);

        if (isHeldHere (key))
            return false;

        juce::InterProcessLock probe (lockNameOf (key));

        if (probe.enter (0))
        {
            probe.exit();
            return false;
        }

        return true;
    }

    bool OpenShow::raiseHolder (const juce::File& show, const juce::File& entries)
    {
        const auto named = processNamedIn (entryFor (show, entries));
        return named > 0 && raiseProcessWindows (named);
    }

    std::vector<OpenElsewhere> OpenShow::othersOpen (const juce::File& entries)
    {
        std::vector<OpenElsewhere> others;

        for (const auto& file : entries.findChildFiles (juce::File::findFiles, false, "*.pid"))
        {
            const auto key = file.getFileNameWithoutExtension();

            if (isHeldHere (key))
                continue;

            //  Held or nobody's, the probe lets go at once (heldElsewhere's).
            {
                juce::InterProcessLock probe (lockNameOf (key));

                if (probe.enter (0))
                {
                    probe.exit();
                    continue;
                }
            }

            OpenElsewhere other;
            other.key = key;
            other.processId = processNamedIn (file);

            const auto lines = juce::StringArray::fromLines (file.loadFileAsString());

            if (lines.size() > 1 && juce::File::isAbsolutePath (lines[1].trim()))
                other.show = juce::File (lines[1].trim());

            //  Its agent, when it offers one: the port, then when it was in front.
            const auto agent = juce::StringArray::fromLines (file.withFileExtension ("agent").loadFileAsString());

            if (agent.size() > 0 && agent[0].trim().containsOnly ("0123456789") && agent[0].trim().isNotEmpty())
            {
                other.agentPort = agent[0].trim().getIntValue();
                other.inFrontAt = agent.size() > 1 ? agent[1].trim().getLargeIntValue() : 0;
            }

            others.push_back (other);
        }

        return others;
    }

    bool OpenShow::askToClose (const OpenElsewhere& other, const juce::File& entries)
    {
        //  A key is sixteen hex digits (keyOf); anything else would name a file of somebody else's.
        if (other.key.length() != 16 || ! other.key.containsOnly ("0123456789abcdef"))
            return false;

        return entries.getChildFile (other.key + ".close").replaceWithText ("close");
    }

    void OpenShow::offerAgent (int port)
    {
        agentPort = port > 0 ? port : 0;
        writeAgent();
    }

    void OpenShow::agentInFront()
    {
        inFrontAt = juce::Time::currentTimeMillis();

        if (agentPort > 0)
            writeAgent();
    }

    /*  Written whole each time - two short lines - and deleted when there is
        nothing to offer, so the hub never routes to a server that stopped. */
    void OpenShow::writeAgent() const
    {
        if (! claimed)
            return;

        const auto file = entry.withFileExtension ("agent");

        if (agentPort <= 0)
            file.deleteFile();
        else
            file.replaceWithText (juce::String (agentPort) + "\n" + juce::String (inFrontAt));
    }

    bool OpenShow::closeAsked()
    {
        if (! claimed)
            return false;

        const auto request = entry.withFileExtension ("close");

        if (! request.existsAsFile())
            return false;

        request.deleteFile();
        return true;
    }
}
