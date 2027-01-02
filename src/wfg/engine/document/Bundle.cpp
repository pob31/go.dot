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

#include <wfg/engine/audio/WholeFile.h>
#include <wfg/engine/document/Bundle.h>

#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/document/DocumentWriter.h>
#include <wfg/engine/document/EphemeralState.h>
#include <wfg/engine/document/Schema.h>

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#if defined (_WIN32)
 #include <cstring>          // std::memcpy
 #include <cwchar>           // std::wcslen
 #include <process.h>        // _getpid
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>        // SetFileInformationByHandle, MoveFileExW, GetLastError
#else
 #include <cerrno>
 #include <cstdio>           // std::rename
 #include <fcntl.h>          // open, F_FULLFSYNC on a Mac
 #include <system_error>
 #include <unistd.h>         // getpid
#endif

namespace wfg::doc
{
    namespace
    {
        constexpr const char* showFileName  = "show.xml";
        constexpr const char* stateFileName = "state.xml";
        constexpr const char* namespacesDir = "namespaces";
        constexpr const char* recoveryDir   = "recovery";
        constexpr const char* previousPrefix = "recovery.previous.";
        constexpr const char* supersededName = "superseded";
        constexpr const char* manifestSuffix = ".wfg";
        constexpr const char* manifestRoot  = "Bundle";

        /*  The format a file says it is a manifest of, or -1 for one that is not
            Go.dot's manifest - a `._` file macOS leaves beside one among them. */
        int manifestVersion (const juce::File& file)
        {
            const auto xml = juce::parseXML (file);

            return xml != nullptr && xml->getTagName() == juce::String (manifestRoot)
                     ? xml->getIntAttribute ("formatVersion", 0) : -1;
        }

        /*  The keyword of the `# ` header line a `--recover` session writes,
            and the one command whose applied record ends a replay. */
        constexpr const char* recoveredKeyword = "recovered";
        constexpr const char* recoverCommand   = "document.recover";

        /*  And a backup taking its main's show (namespace draft §58, RD.10):
            the other command whose applied record ends a replay. */
        constexpr const char* adoptShowCommand = "pair.adoptShow";

        /*  The N of a `recovery.previous.N` name, or -1 for a name that is not
            one. Decimal digits and nothing else, and few enough of them to fit:
            a folder somebody named `recovery.previous.old` is theirs, not an
            afternoon this engine moved aside. */
        juce::int64 previousNumberOf (const juce::String& name)
        {
            if (! name.startsWith (previousPrefix))
                return -1;

            const auto digits = name.substring (juce::String (previousPrefix).length());

            if (digits.isEmpty() || digits.length() > 18 || ! digits.containsOnly ("0123456789"))
                return -1;

            return digits.getLargeIntValue();
        }

        /*  Every `recovery.previous.N/` in the bundle, lowest N first, whatever
            is in it - `previousRecoveries` narrows it to the ones that are
            offers, and the settling of markers at a session's first write
            (`resolveAllSuperseded`) needs the rest too. */
        std::vector<juce::File> numberedPrevious (const juce::File& folder)
        {
            std::vector<std::pair<juce::int64, juce::File>> numbered;

            for (const auto& child : folder.findChildFiles (juce::File::findDirectories, false,
                                                            juce::String (previousPrefix) + "*"))
                if (const auto number = previousNumberOf (child.getFileName()); number >= 0)
                    numbered.emplace_back (number, child);

            /*  By the number and not by the name, or `recovery.previous.10` would
                sort before `recovery.previous.9` and the newest afternoon would be
                offered second. */
            std::sort (numbered.begin(), numbered.end(),
                       [] (const auto& a, const auto& b) { return a.first < b.first; });

            std::vector<juce::File> folders;
            folders.reserve (numbered.size());

            for (const auto& entry : numbered)
                folders.push_back (entry.second);

            return folders;
        }

        /*  WHAT MAKES A RECOVERY FOLDER AN OFFER (H6b, namespace draft §23.5):
            a show.xml, and no marker saying a save that landed has outgrown
            it. The show is the question and the state beside it is not asked
            about - a folder holding only a state.xml describes a standby for a
            show nobody wrote down, which is nothing to adopt; the reverse is a
            perfectly good recovery whose standby comes back at its default,
            exactly as a bundle with no state.xml opens. */
        bool holdsOffer (const juce::File& folder, const juce::File& recovery)
        {
            return recovery.getChildFile (showFileName).existsAsFile()
                && ! Bundle::isSuperseded (folder, recovery);
        }

        /*  A file's bytes as they are, or nothing when there is no file to read. */
        std::optional<std::string> bytesOf (const juce::File& file)
        {
            juce::MemoryBlock block;

            if (! file.existsAsFile() || ! file.loadFileAsData (block))
                return std::nullopt;

            if (block.getSize() == 0)
                return std::string();

            return std::string (static_cast<const char*> (block.getData()), block.getSize());
        }

        /*  Whether a `superseded` mark holds `line` - a fingerprint, newline
            and all - as one of its WHOLE lines. A mark holds one line per save
            that named its folder, oldest first (`Bundle::markSuperseded` says
            why there can be more than one); a line cut short, with no newline
            at its end, is no line and matches nothing. */
        bool holdsLine (const std::string& mark, const std::string& line)
        {
            for (std::size_t at = 0; at < mark.size();)
            {
                const auto end = mark.find ('\n', at);

                if (end == std::string::npos)
                    return false;

                if (mark.compare (at, end + 1 - at, line) == 0)
                    return true;

                at = end + 1;
            }

            return false;
        }

        std::string manifestText()
        {
            return "<" + std::string (manifestRoot) + " formatVersion=\""
                 + std::to_string (Schema::formatVersion()) + "\"/>\n";
        }

        /*  THE PAUSES BETWEEN REPLACE ATTEMPTS - one tick, three, ten: about a
            third of a second in all before a write is refused. See the retries
            in `writeBytesAtomically` for what they cost and why they are on the
            writer thread. */
        constexpr int replaceRetryPausesMs[] = { 20, 60, 200 };

        std::string processIdText()
        {
           #if defined (_WIN32)
            return std::to_string (_getpid());
           #else
            return std::to_string (getpid());
           #endif
        }

        /*  The last component of a path written on ANY platform, as a name this
            one can create.

            Both separators, whichever machine this is: a log recorded on the
            Windows box and replayed on the Mac mini carries `D:\shows\archive`,
            and `juce::File` on macOS would read that as one long relative name
            with a colon in it. Trailing separators are dropped first, so
            `archive/` is `archive` and not nothing; a path that is nothing but
            separators, or a bare drive, becomes `copy` rather than an empty
            name that would make the copy's parent the copy. */
        juce::String lastComponentOf (const std::string& path)
        {
            const auto trimmed = juce::String (path).trimCharactersAtEnd ("/\\");
            const auto cut = juce::jmax (trimmed.lastIndexOfChar ('/'),
                                         trimmed.lastIndexOfChar ('\\'));
            const auto name = juce::File::createLegalFileName (trimmed.substring (cut + 1));

            return name.isEmpty() ? juce::String ("copy") : name;
        }

        /*  THE SHOW IS REPLACED WHOLE OR NOT AT ALL, which `CanonicalXml::read`
            on its own does not promise.

            It refuses a document it cannot parse or build before touching
            anything - but its last pass, `validate()`, runs AFTER `adopt`, so a
            show that builds and then fails a check only the whole document can
            make comes back `ok == false` having already replaced the one that
            was open. For a load into an empty document nobody can tell. For
            `document.revert` and `document.recover`, which replace the show an
            operator is looking at, it would be a refused command that changed
            the show anyway - its history cleared, and a log line saying nothing
            happened.

            So those two read into a scratch document, and the finished tree is
            handed over only when every step of the read succeeded. It still
            comes through `adopt`, the one hatch, so the history, the lock and
            the revision counters behave exactly as they do for any load: the
            counters bump forward, once, on the live document. A move would have
            handed it the scratch document's small numbers instead, and every
            revision-keyed cache in the engine would have read a show that went
            backwards as a show that had not changed since it was built. */
        template <typename Reader>
        ReadResult readThenAdopt (ShowDocument& document, Reader&& readInto)
        {
            ShowDocument scratch;
            auto result = readInto (scratch);

            if (result.ok)
                document.adopt (scratch.root(), std::move (scratch.ids()));

            return result;
        }

       #if defined (_WIN32)
        /*  THE WINDOWS RENAME, BY HANDLE AND WITH POSIX SEMANTICS (fixer of
            H6b, namespace draft §23.5). The temp is opened for DELETE, sharing
            everything, and renamed over the target with
            FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS:
            one rename, like `MoveFileExW`, and never `ReplaceFile`'s two moves.

            POSIX SEMANTICS ARE THE POINT. Without them NTFS will not replace a
            target anybody has open, however the holder shares it, because the
            name of a file that is open stays taken until the last handle
            closes. `MoveFileExW` - what H6b first put here - is that plain
            rename, and review found it refused with error 5 by a reader that
            shares deletion: JUCE's own FileInputStream, so a `wfg validate` or
            `wfg tree` of the bundle a serve is saving, and readers of other
            kinds. `ReplaceFile` never was, because it moves the target aside
            first, which such a holder allows. With POSIX semantics the name is
            taken from under the reader at once, the reader goes on reading the
            file it opened, and only a holder that does not share deletion
            refuses the rename - as it refused `ReplaceFile`.

            FILE_FLAG_WRITE_THROUGH on the handle is what MOVEFILE_WRITE_THROUGH
            asks of `MoveFileExW`: the rename on the disk before the call
            returns, which a writer thread can wait for.

            The Windows error, ERROR_SUCCESS when the name moved. */
        DWORD renameByHandle (const juce::File& from, const juce::File& to)
        {
            const auto source = from.getFullPathName();
            const auto target = to.getFullPathName();
            const auto* const name = target.toWideCharPointer();
            const auto nameBytes = std::wcslen (name) * sizeof (wchar_t);

            const auto handle = CreateFileW (source.toWideCharPointer(), DELETE | SYNCHRONIZE,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                             nullptr, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, nullptr);

            if (handle == INVALID_HANDLE_VALUE)
                return GetLastError();

            /*  FILE_RENAME_INFO ends in the name, so it is allocated with room
                for all of it: `sizeof` counts one character of the name, which
                is the room for its terminator, and `calloc` has made that nought. */
            const auto size = sizeof (FILE_RENAME_INFO) + nameBytes;
            juce::HeapBlock<FILE_RENAME_INFO> info;
            info.calloc (size, 1);

            info->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
            info->RootDirectory = nullptr;
            info->FileNameLength = static_cast<DWORD> (nameBytes);
            std::memcpy (info->FileName, name, nameBytes);

            const auto code = SetFileInformationByHandle (handle, FileRenameInfoEx, info.get(),
                                                          static_cast<DWORD> (size)) != 0
                                ? static_cast<DWORD> (ERROR_SUCCESS)
                                : GetLastError();

            CloseHandle (handle);
            return code;
        }
       #endif

        /*  THE RENAME THAT REPLACES, one step on every platform (H6b;
            `writeBytesAtomically` below argues why it must be one). False, with
            `why` saying what the platform said, when the names are as they
            were before the call.

            ON WINDOWS, BY HANDLE (`renameByHandle`), and by `MoveFileExW` with
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH only where the
            volume cannot rename that way: a FAT or exFAT stick, some network
            shares, a Windows older than the flag. Those answer that they do not
            know the request - invalid parameter, not supported, invalid
            function - which is not how a held file answers; a refusal for any
            other reason is not retried the old way, and keeps its own number,
            the more telling of the two.

            THE NUMBER, and words for the two a holder gives: a sharing
            violation, and access denied - which is also what a volume without
            POSIX semantics says for a file somebody has open, so it names that
            first. The system's own sentence is in the language and code page of
            the machine, and this one ends up in a published string that a
            client reads as UTF-8. */
        bool renameOver (const juce::File& from, const juce::File& to, std::string& why)
        {
           #if defined (_WIN32)
            auto code = renameByHandle (from, to);

            if (code == static_cast<DWORD> (ERROR_INVALID_PARAMETER)
                || code == static_cast<DWORD> (ERROR_NOT_SUPPORTED)
                || code == static_cast<DWORD> (ERROR_INVALID_FUNCTION))
                code = MoveFileExW (from.getFullPathName().toWideCharPointer(),
                                    to.getFullPathName().toWideCharPointer(),
                                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0
                         ? static_cast<DWORD> (ERROR_SUCCESS)
                         : GetLastError();

            if (code == static_cast<DWORD> (ERROR_SUCCESS))
                return true;

            why = "Windows error " + std::to_string (code);

            if (code == static_cast<DWORD> (ERROR_SHARING_VIOLATION))
                why += ", the file is open in another program";
            else if (code == static_cast<DWORD> (ERROR_ACCESS_DENIED))
                why += ", open in another program, or access denied";
           #else
            if (std::rename (from.getFullPathName().toRawUTF8(), to.getFullPathName().toRawUTF8()) == 0)
                return true;

            why = std::generic_category().message (errno);
           #endif

            return false;
        }

        /*  A SAVE THAT CANNOT BE HALF-WRITTEN (PRD §4.3, namespace draft §14.10).

            What this replaced opened the real file, sought to zero, truncated
            it and only then wrote - and `truncate` FLUSHES before it shortens,
            so the empty file was committed to disk while the payload behind it
            was never explicitly flushed at all. A battery, a full disk or a
            closed lid in that window left a zero-length show.xml where the good
            one had been. Now the bytes go to a sibling, the sibling is made
            durable, and only then does it take the target's place.

            RAW BYTES STILL, never juce::File::replaceWithText. That writes
            through a TextOutputStream, which on Windows turns every "\n" into
            "\r\n", and every file in a bundle is specified LF on all three
            platforms, so that a show written on Windows and one written on
            macOS are the same bytes - which is the only reason "open then save
            is byte-identical" is checkable at all. The temp is written exactly
            as the target used to be.

            ONE RENAME, AND THE SAME DIRECTORY IS WHAT MAKES IT ONE. The temp
            takes the target's name in a single rename that replaces whatever
            was there (`renameOver`): on Windows a rename by handle with POSIX
            semantics, `MoveFileExW` where the volume cannot do that, and
            `rename(2)` on POSIX. Within one volume each is one directory entry
            changing what it points at, so at every instant the name reads the
            old file, whole, or the new one, whole - and a sibling is on its
            target's volume by construction. A target that does not exist yet,
            the first save into a folder, is the same call and the same promise.

            *Corrected 2026-09-30, H6b (namespace draft §23.5), and the
            correction is the reason for the paragraph above.* Until then this
            was JUCE's `replaceFileIn`, and on Windows that is `ReplaceFile`
            with no backup name, which is four steps and not one: it makes an
            empty `<file>~RF<hex>.TMP`, moves the old file onto that name, moves
            the new one into place, and deletes the first. Between its two moves
            the file is under no name at all. H6's driver
            (`blackbox/crash_during_write.py`) killed the engine there in about
            one kill in twenty-five - on show.xml, the manifest, state.xml and
            the recovery files - leaving the old bytes whole under the `~RF`
            name, the new ones whole under the temp's, and `serve` refusing a
            folder with no show.xml or no manifest. The bytes were always whole;
            the names were not. On POSIX `replaceFileIn` was `rename(2)` too,
            but a rename it could not make fell through to JUCE's copy and
            delete, whose Linux copy deletes the destination first - the hazard
            this function exists to remove, brought back by the call meant to
            remove it. `std::rename` has no fallback: it renames, or it refuses
            and changes nothing.

            The rename asks to be on the disk before it returns (`renameByHandle`
            says how), which a writer thread can wait for. READONLY on a show
            folder - the folder icon sets it (app/FolderIcon.h) - is a note to
            Explorer, and stops no rename inside the folder.

            WHAT A FAILURE LEAVES is the old target, whole, and the temp beside
            it. The target is never opened for writing here, and a refused
            rename changes neither name. That is the right failure: the show
            that was on disk at 18:00 is still the show on disk, and nothing an
            operator trusted has become shorter. The temp is left rather than
            deleted because nothing reads it - `open` reads show.xml by name,
            `contentHash` lists its files by name, and the manifest search is
            for `*.wfg` - and because the next save from this process truncates
            it and uses it again.

            WHAT THIS DOES NOT DO is make the RENAME durable on POSIX, which
            takes an fsync of the directory and JUCE offers none. After a power
            cut at the wrong instant the directory may still name the old file:
            the old show, whole, which is the failure this is built to accept.
            What it can no longer be is a file with the new name and none of
            the new bytes, because the bytes were flushed before the name moved. */
        bool writeBytesAtomically (const juce::File& target, const std::string& text,
                                   std::string& error)
        {
            const auto temp = Bundle::temporaryFor (target);

            /*  THE STREAM IS SCOPED, and the closing brace is load-bearing: it
                is what closes the temp before the rename below. JUCE opens
                files for writing with FILE_SHARE_READ and no FILE_SHARE_DELETE
                (juce_Files_windows.cpp:429-433), and the rename has to move the
                temp, so a handle still open on it here would make our own save
                fail on Windows - and pass on POSIX, where nobody would notice
                until a Windows user did. */
            {
                juce::FileOutputStream stream { temp };

                if (! stream.openedOk())
                {
                    error = "cannot write " + temp.getFullPathName().toStdString();
                    return false;
                }

                /*  FileOutputStream opens an existing file at its END, and a
                    temp can exist: a replace that failed earlier in this
                    session left one with this very name. Truncating the TEMP
                    is harmless - it is the file nobody trusts - and it is done
                    only when there is something to cut, because `truncate`
                    flushes first and a flush is a trip to the disk that a
                    fresh, empty temp does not need. */
                if (stream.getPosition() > 0)
                {
                    stream.setPosition (0);

                    if (stream.truncate().failed())
                    {
                        error = "cannot start again on " + temp.getFullPathName().toStdString();
                        return false;
                    }
                }

                if (! stream.write (text.data(), text.size()))
                {
                    error = "could not finish writing " + temp.getFullPathName().toStdString();
                    return false;
                }

                /*  Flushed AND made durable: `flush` ends in FlushFileBuffers on
                    Windows and fsync on POSIX, so the bytes are on the disk
                    before the name can point at them. */
                stream.flush();

                if (stream.getStatus().failed())
                {
                    error = "could not finish writing " + temp.getFullPathName().toStdString();
                    return false;
                }
            }

            /*  AND OUT OF THE DRIVE'S OWN CACHE, ON A MAC (audit 2026-12-24, A15;
                namespace draft §185). `fsync` there hands the bytes to the
                drive and returns; the drive may hold them in its cache for
                seconds, and a power cut inside those loses a save the system
                said was made - while the recovery copy that would have covered
                it is deleted the moment the save lands. The system's own word
                for "on the platter" is F_FULLFSYNC, asked of the temp before
                its name can become the show's. A file system that does not
                know the word answers with an error, and the fsync above
                stands. Read in the documentation and not seen on a Mac. */
           #if JUCE_MAC
            if (const auto descriptor = ::open (temp.getFullPathName().toRawUTF8(), O_RDONLY); descriptor >= 0)
            {
                ::fcntl (descriptor, F_FULLFSYNC);
                ::close (descriptor);
            }
           #endif

            /*  AND THE LENGTH, read back off the disk. `flush` discards the
                result of writing out its last buffer (juce_FileOutputStream.cpp,
                `flushBuffer` inside `flush`), and a short write - the tail of a
                show meeting the end of a disk - need set no status at all. What is
                on the disk is the one answer that cannot have been dropped on
                the way, and the temp, not the target, is the file it is asked
                of. */
            if (temp.getSize() != static_cast<juce::int64> (text.size()))
            {
                error = "could not finish writing " + temp.getFullPathName().toStdString();
                return false;
            }

            std::string why;

            if (renameOver (temp, target, why))
                return true;

            /*  BLIND RETRIES, STILL. Until H6b the API would not say what went
                wrong - `replaceFileIn` returned a bool and swallowed
                GetLastError - and now it does, and the sentence at the bottom
                carries it. The retries still do not ask, because every reason
                a rename into its own directory is refused here is somebody
                else holding the target, and that is worth a third of a second
                whatever its number.

                THE FILE AT RISK IS THE TARGET, NOT THE TEMP, and the obvious
                guess is the wrong way round. The temp is ours and was closed
                above; the rename fails while ANOTHER process holds show.xml
                open without FILE_SHARE_DELETE - an editor somebody left it open
                in, a search indexer, a sync client uploading the previous save.
                A holder that does share deletion stops nothing, as it never
                stopped `ReplaceFile`: POSIX semantics take the name from under
                it (`renameByHandle`), where the plain `MoveFileExW` H6b first
                put here was refused by every holder there was (fixer of H6b).
                Those hold on for milliseconds and let go - and a virus scanner
                holds a freshly written file for longer than one tick, which a
                shared Windows runner showed on 2026-09-17 (be46383's run: the
                Phase 1 driver's save never landed, and the dot never went out).
                So three pauses, a third of a second in all, rather than the one
                tick this had until then. Not a loop: a failure that survives
                that long is not a transient one, and the honest thing to do
                with it is refuse. The author's rule, the same day: "Save can
                have some lag so it doesn't interfere with the live show" - the
                lag is allowed because it is paid where the next paragraph says.

                THE PAUSES ARE ON THE WRITER THREAD, and not - any longer - on
                the thread GO shares. They add up to a third of a second per
                write, and `Bundle::save` makes three, so a save whose every
                replace needs every retry costs about a second of pause on top
                of its writes - the worst case, and a rare one, since each
                retry answers a different file being held. Until PR 5.5's second half that was paid on the
                tick thread and argued as lateness rather than a block; M23 then
                measured the writes themselves at a full tick without a single
                retry (§14.14), and every write a session makes now happens on
                `DocumentWriter`'s thread, where a pause delays the next write
                and nothing else. What still writes on the thread that asked is
                what has no clock to protect: `wfg replay`, seeding its `--out`
                and performing its synchronous writer's jobs, and the tests. */
            for (const auto pauseMs : replaceRetryPausesMs)
            {
                juce::Thread::sleep (pauseMs);

                if (renameOver (temp, target, why))
                    return true;
            }

            error = "could not replace " + target.getFullPathName().toStdString()
                  + " with " + temp.getFullPathName().toStdString() + " (" + why + ")"
                  + "; whatever was there is untouched, and the new bytes are beside it";
            return false;
        }
    }

    //==============================================================================
    juce::File Bundle::manifestFile (const juce::File& folder)
    {
        return folder.getChildFile (folder.getFileName() + manifestSuffix);
    }

    juce::File Bundle::folderFor (const juce::File& given)
    {
        if (given.isDirectory())
            return given;

        //  Any case, as a file system that ignores it would hand it over.
        if (given.existsAsFile() && given.getFileExtension().equalsIgnoreCase (manifestSuffix))
            return given.getParentDirectory();

        return {};
    }

    juce::File Bundle::showFile (const juce::File& folder)
    {
        return folder.getChildFile (showFileName);
    }

    juce::File Bundle::stateFile (const juce::File& folder)
    {
        return folder.getChildFile (stateFileName);
    }

    juce::File Bundle::namespacesFolder (const juce::File& folder)
    {
        return folder.getChildFile (namespacesDir);
    }

    juce::File Bundle::recoveryFolder (const juce::File& folder)
    {
        return folder.getChildFile (recoveryDir);
    }

    juce::File Bundle::recoveryShowFile (const juce::File& folder)
    {
        return recoveryFolder (folder).getChildFile (showFileName);
    }

    juce::File Bundle::recoveryStateFile (const juce::File& folder)
    {
        return recoveryFolder (folder).getChildFile (stateFileName);
    }

    bool Bundle::hasRecovery (const juce::File& folder)
    {
        /*  The SHOW is the question, and the state beside it is not asked
            about (`holdsOffer` says why) - and since H6b a show a landed save
            has superseded is not asked about either. */
        return holdsOffer (folder, recoveryFolder (folder));
    }

    std::vector<juce::File> Bundle::previousRecoveries (const juce::File& folder)
    {
        /*  THE OFFERS ONLY (H6b). A folder with no show in it - a deletion
            killed half way - or one a landed save has superseded is no offer,
            and listing it would have `offeredRecovery` offer it and `wfg
            validate` call it unsaved work. */
        auto folders = numberedPrevious (folder);

        folders.erase (std::remove_if (folders.begin(), folders.end(),
                                       [&folder] (const juce::File& previous)
                                       {
                                           return ! holdsOffer (folder, previous);
                                       }),
                       folders.end());

        return folders;
    }

    juce::File Bundle::nextPreviousRecovery (const juce::File& folder)
    {
        juce::int64 highest = 0;

        for (const auto& child : folder.findChildFiles (juce::File::findFilesAndDirectories, false,
                                                        juce::String (previousPrefix) + "*"))
            highest = std::max (highest, previousNumberOf (child.getFileName()));

        return folder.getChildFile (juce::String (previousPrefix) + juce::String (highest + 1));
    }

    juce::File Bundle::offeredRecovery (const juce::File& folder)
    {
        /*  `recovery/` FIRST, because a show.xml there means the LAST session
            died with work in it - the most recent afternoon there is, and the
            one an operator restarting after a crash is looking for. Only when
            there is none does an older, moved-aside one come up, newest first.
            Neither is an offer once a landed save has superseded it (H6b). */
        if (hasRecovery (folder))
            return recoveryFolder (folder);

        const auto previous = previousRecoveries (folder);

        return previous.empty() ? juce::File() : previous.back();
    }

    int Bundle::discardRecoveriesHolding (const juce::File& folder, const std::string& savedShow)
    {
        if (savedShow.empty())
            return 0;

        const auto holdsTheShow = [&savedShow] (const juce::File& recovery)
        {
            juce::MemoryBlock bytes;

            return recovery.getChildFile ("show.xml").loadFileAsData (bytes)
                     && bytes.getSize() == savedShow.size()
                     && std::memcmp (bytes.getData(), savedShow.data(), savedShow.size()) == 0;
        };

        int gone = 0;

        /*  One folder at a time through `offeredRecovery`, so the walk follows
            the offer's own rule; a folder that will not delete stops it, or it
            would be found again for ever. */
        for (auto offered = offeredRecovery (folder);
             offered != juce::File() && holdsTheShow (offered);
             offered = offeredRecovery (folder))
        {
            if (! discardRecoveryAt (offered))
                break;

            ++gone;
        }

        return gone;
    }

    //==============================================================================
    juce::File Bundle::supersededFile (const juce::File& recovery)
    {
        return recovery.getChildFile (supersededName);
    }

    std::string Bundle::fingerprintOf (const std::string& show)
    {
        /*  Compared whole, as one line. The hash is what decides; the byte
            count beside it is there so that somebody who finds the file can
            see at a glance which show.xml it means. Both are plain ASCII from
            an integer and hex, so no locale can spell them another way. */
        return std::string (showFileName) + " " + std::to_string (show.size()) + " sha256:"
             + juce::SHA256 (show.data(), show.size()).toHexString().toStdString() + "\n";
    }

    bool Bundle::isSuperseded (const juce::File& folder, const juce::File& recovery)
    {
        const auto mark = bytesOf (supersededFile (recovery));

        if (! mark.has_value())
            return false;

        const auto show = bytesOf (showFile (folder));

        return show.has_value() && holdsLine (*mark, fingerprintOf (*show));
    }

    bool Bundle::markSuperseded (const juce::File& folder, const juce::File& recovery,
                                 const std::string& fingerprint)
    {
        /*  ALREADY SUPERSEDED means a save that landed outgrew this folder and
            what came after could not delete it - something held its show: the
            tidy-up after that save, or a session's first write answering the
            mark. It is deleted now, as it should have been.

            WHAT WILL NOT GO KEEPS ITS LINES AND GAINS THIS SAVE'S (fixer of
            H6b, namespace draft §23.5), so that it is outgrown whichever
            show.xml is on the disk when this save ends: the one the older line
            names if the save is killed before its show.xml, its own if it
            lands. The first build replaced the line instead, and a save killed
            before its show.xml then left a mark naming a show that is nowhere
            over an afternoon older than the show that is there - on offer at
            the next start. A line already there is not written twice. */
        std::string lines = fingerprint;

        if (isSuperseded (folder, recovery))
        {
            discardRecoveryAt (recovery);

            if (! recovery.isDirectory())
                return true;

            auto kept = bytesOf (supersededFile (recovery)).value_or (std::string());

            if (holdsLine (kept, fingerprint))
                return true;

            if (! kept.empty() && kept.back() != '\n')
                kept += '\n';

            lines = kept + fingerprint;
        }

        if (! recovery.isDirectory())
            return true;

        std::string error;
        return writeBytesAtomically (supersededFile (recovery), lines, error);
    }

    std::vector<juce::File> Bundle::supersededFolders (const juce::File& folder)
    {
        std::vector<juce::File> outgrown;

        if (const auto own = recoveryFolder (folder); isSuperseded (folder, own))
            outgrown.push_back (own);

        for (const auto& previous : numberedPrevious (folder))
            if (isSuperseded (folder, previous))
                outgrown.push_back (previous);

        return outgrown;
    }

    bool Bundle::resolveSuperseded (const juce::File& folder, const juce::File& recovery)
    {
        const auto marker = supersededFile (recovery);

        if (! marker.existsAsFile())
            return true;

        if (isSuperseded (folder, recovery))
            return discardRecoveryAt (recovery);

        return marker.deleteFile();
    }

    void Bundle::resolveAllSuperseded (const juce::File& folder)
    {
        resolveSuperseded (folder, recoveryFolder (folder));

        for (const auto& previous : numberedPrevious (folder))
            resolveSuperseded (folder, previous);
    }

    juce::File Bundle::temporaryFor (const juce::File& target)
    {
        /*  The process identifier is in the name so that two engines saving
            into one folder - two `wfg serve` on the same bundle, which nothing
            forbids - write two temps rather than into each other's. Which of
            them wins the replace is then the ordinary last-writer question,
            and neither can hand the other a file made of both. */
        return target.getSiblingFile (target.getFileName() + ".tmp-" + processIdText());
    }

    //==============================================================================
    ReadResult Bundle::open (const juce::File& folder, ShowDocument& document)
    {
        ReadResult result;

        if (! folder.isDirectory())
            return ReadResult::failed (folder.getFullPathName().toStdString()
                                       + " is not a folder; a show is a folder, not a file");

        //----------------------------------------------------------------------
        auto manifest = manifestFile (folder);

        if (! manifest.existsAsFile())
        {
            /*  The folder has been renamed and the manifest has not. Accepting
                it is the kind thing - the manifest carries one integer and
                nothing depends on its name - but saying so is the honest one,
                because the next `save` writes the folder-shaped name and the
                bundle would quietly acquire a second manifest. */
            juce::Array<juce::File> candidates;
            folder.findChildFiles (candidates, juce::File::findFiles, false,
                                   juce::String ("*") + manifestSuffix);
            candidates.removeIf ([] (const juce::File& file) { return leftByASystem (file.getFileName()); });

            if (candidates.isEmpty())
                return ReadResult::failed (folder.getFullPathName().toStdString()
                                           + " has no " + manifest.getFileName().toStdString()
                                           + "; it is not a Go.dot bundle");

            /*  SEVERAL, AND NONE OF THE FOLDER'S NAME (audit 2026-12-26, B17): a
                show copied or renamed by hand twice, with a save in between.
                Refused until then, though each says one number and the show is
                in show.xml: the one of the newest format answers for all. */
            manifest = juce::File();
            auto newest = -1;

            for (const auto& candidate : candidates)
                if (const auto version = manifestVersion (candidate); version > newest || manifest == juce::File())
                {
                    manifest = candidate;
                    newest = version;
                }

            result.problems.push_back ("the manifest is " + manifest.getFileName().toStdString()
                                       + " but the folder is " + folder.getFileName().toStdString()
                                       + "; rename it to "
                                       + manifestFile (folder).getFileName().toStdString());
        }

        {
            juce::XmlDocument parser { manifest.loadFileAsString() };
            const auto xml = parser.getDocumentElement();

            if (xml == nullptr)
                return ReadResult::failed (manifest.getFileName().toStdString()
                                           + " is not valid XML: "
                                           + parser.getLastParseError().toStdString());

            if (xml->getTagName() != juce::String (manifestRoot))
                return ReadResult::failed (manifest.getFileName().toStdString()
                                           + "'s root element is <" + xml->getTagName().toStdString()
                                           + ">, expected <" + manifestRoot + ">");

            const auto version = xml->getIntAttribute ("formatVersion", 0);

            if (version > Schema::formatVersion())
                return ReadResult::failed (manifest.getFileName().toStdString()
                                           + " is format version " + std::to_string (version)
                                           + "; this build understands "
                                           + std::to_string (Schema::formatVersion()));
        }

        //----------------------------------------------------------------------
        const auto show = showFile (folder);

        if (! show.existsAsFile())
            return ReadResult::failed (folder.getFullPathName().toStdString() + " has no "
                                       + showFileName);

        const auto showResult = CanonicalXml::read (show.loadFileAsString().toStdString(), document);

        if (! showResult.ok)
        {
            /*  NOT ALWAYS UNTOUCHED. A show that fails to parse or build leaves
                the document as it was - CanonicalXml::read refuses rather than
                repairs - but one that builds and then fails its final
                validate() has already been adopted. So open into a fresh
                document, as every caller does, or go through `readThenAdopt`
                as revert and recover do. */
            for (const auto& problem : showResult.problems)
                result.problems.push_back (std::string (showFileName) + ": " + problem);

            return result;
        }

        //----------------------------------------------------------------------
        /*  A bundle with no state.xml is normal and silent: a show that was
            never run, one whose state was deliberately not committed, one
            hand-written by somebody. Every ephemeral value stays at its
            default, which for a standby means "not set". */
        if (const auto state = stateFile (folder); state.existsAsFile())
        {
            const auto stateResult = EphemeralState::read (state.loadFileAsString().toStdString(),
                                                           document);

            for (const auto& problem : stateResult.problems)
                result.problems.push_back (problem);
        }

        result.ok = true;
        return result;
    }

    //==============================================================================
    bool Bundle::leftByASystem (const juce::String& fileName)
    {
        return fileName.startsWithChar ('.') || fileName.equalsIgnoreCase ("Thumbs.db") || fileName.equalsIgnoreCase ("desktop.ini");
    }

    std::string Bundle::contentHash (const juce::File& folder)
    {
        if (! folder.isDirectory())
            return {};

        /*  Sorted, so two machines listing the same folder hash it the same
            way. A directory listing is in whatever order the filesystem feels
            like, and a hash that depended on that would differ between the
            machine that recorded a log and the machine replaying it. */
        std::vector<juce::File> files;

        for (const auto& name : { showFileName, stateFileName })
            if (const auto file = folder.getChildFile (name); file.existsAsFile())
                files.push_back (file);

        if (const auto namespaces = namespacesFolder (folder); namespaces.isDirectory())
        {
            juce::Array<juce::File> found;
            namespaces.findChildFiles (found, juce::File::findFiles, false);

            for (const auto& file : found)
                if (! leftByASystem (file.getFileName()))
                    files.push_back (file);
        }

        std::sort (files.begin(), files.end(),
                   [&folder] (const juce::File& a, const juce::File& b)
                   {
                       return a.getRelativePathFrom (folder).toStdString()
                                < b.getRelativePathFrom (folder).toStdString();
                   });

        juce::MemoryOutputStream combined;

        for (const auto& file : files)
        {
            juce::MemoryBlock bytes;

            if (! file.loadFileAsData (bytes))
                return {};

            /*  Path, length, bytes. The path is in so a rename changes the
                hash; the length is in so no two files can be concatenated into
                something that hashes like a different pair. Forward slashes on
                every platform, or the same bundle would hash differently on
                Windows. */
            auto relative = file.getRelativePathFrom (folder);
            relative = relative.replaceCharacter ('\\', '/');

            combined.writeString (relative);
            combined.writeInt64 (static_cast<juce::int64> (bytes.getSize()));
            combined.write (bytes.getData(), bytes.getSize());
        }

        return juce::SHA256 (combined.getData(), combined.getDataSize()).toHexString().toStdString();
    }

    std::vector<std::string> Bundle::logHeaderLines (const juce::File& folder)
    {
        const auto hash = contentHash (folder);

        return { "bundle " + folder.getFileName().toStdString()
                   + " sha256:" + (hash.empty() ? std::string ("unreadable") : hash) };
    }

    std::string Bundle::recoveredLogHeaderLine (const juce::File& folder, const juce::File& adopted)
    {
        /*  Relative, with forward slashes, for the reason `contentHash` spells
            its paths that way: the same session logged on Windows and read on
            the Mac mini must say the same thing. The trailing slash says it is
            a folder, as `validate` spells one. */
        return std::string (recoveredKeyword) + " "
             + adopted.getRelativePathFrom (folder).replaceCharacter ('\\', '/').toStdString() + "/";
    }

    Bundle::ReplayBoundary Bundle::replayBoundary (const LogFile& log)
    {
        ReplayBoundary boundary;
        boundary.replayable = log.records.size();

        /*  UP FRONT, FOR A SESSION THAT RECOVERED BEFORE IT RECORDED ANYTHING.
            Its first record already ran against the recovered show, so there
            is no prefix worth replaying: every record would be checked against
            a show the replay does not have. */
        const std::string keyword = recoveredKeyword;

        for (const auto& line : log.headerLines)
        {
            if (line != keyword && line.rfind (keyword + " ", 0) != 0)
                continue;

            const auto where = line.size() > keyword.size() + 1
                                 ? line.substr (keyword.size() + 1)
                                 : std::string ("a recovery");

            boundary.replayable = 0;
            boundary.refusal = "this session started with --recover and adopted " + where
                             + " before its first record; those bytes are in neither this log"
                               " nor the bundle its header hashes, so there is no show here to"
                               " replay it against";
            return boundary;
        }

        /*  AT THE RECORD, FOR ONE THAT RECOVERED WHILE IT RAN. Everything
            before it ran against the bundle the header names, and is replayed;
            nothing from it on did. Applied records only: a refused recover -
            locked, or nothing to adopt - changed nothing, and replays as the
            refusal it was. */
        for (std::size_t n = 0; n < log.records.size(); ++n)
        {
            const auto& record = log.records[n];

            if (record.kind != LogRecord::Kind::applied)
                continue;

            if (record.command == recoverCommand)
            {
                boundary.replayable = n;
                boundary.refusal = "this session adopted a recovery at tick " + std::to_string (record.tick)
                                 + " (sequence " + std::to_string (record.seq) + ", " + recoverCommand
                                 + ") whose content is not in the log - the header hashes the bundle"
                                   " the session opened, and the recovered bytes were never part of"
                                   " it - so it cannot be replayed past that record";
                return boundary;
            }

            /*  AND ONE THAT TOOK THE OTHER MACHINE'S SHOW (namespace draft §58,
                RD.10): the show it ran from then on came down the link, and is
                in neither this log nor the bundle its header hashes - the
                same boundary as a recovery, for the same reason. */
            if (record.command == adoptShowCommand)
            {
                boundary.replayable = n;
                boundary.refusal = "this session took the other machine's show at tick " + std::to_string (record.tick)
                                 + " (sequence " + std::to_string (record.seq) + ", " + adoptShowCommand
                                 + ") whose content is not in the log - it came down the link, and the"
                                   " header hashes the bundle the session opened - so it cannot be"
                                   " replayed past that record";
                return boundary;
            }
        }

        return boundary;
    }

    //==============================================================================
    Bundle::Snapshot Bundle::snapshotOf (const ShowDocument& document)
    {
        /*  THE TWO SERIALISATIONS AND THE REVISION, TAKEN TOGETHER, on the
            thread that owns the document and with nothing in between that
            could move it - so the revision is the revision of exactly these
            bytes, which is the whole of what a stamp taken from it later can
            honestly claim. */
        Snapshot snapshot;
        snapshot.show = CanonicalXml::write (document);
        snapshot.state = EphemeralState::write (document);
        snapshot.revision = document.showRevision();
        return snapshot;
    }

    ReadResult Bundle::save (const juce::File& folder, const ShowDocument& document)
    {
        return save (folder, snapshotOf (document));
    }

    ReadResult Bundle::save (const juce::File& folder, const Snapshot& snapshot)
    {
        ReadResult result;

        if (const auto created = folder.createDirectory(); created.failed())
            return ReadResult::failed ("cannot create " + folder.getFullPathName().toStdString()
                                       + ": " + created.getErrorMessage().toStdString());

        std::string error;

        /*  show.xml first. If the disk fills or the volume disappears, the file
            that matters is the one already written rather than the one still
            queued behind a manifest and a standby position.

            EACH WRITE IS ATOMIC ON ITS OWN, AND THE THREE ARE NOT ONE. What a
            crash between them costs is small by construction. Inside or after
            the first, nothing: either the new show is committed or the old
            one is. Between the first and the second, a standby and a focus as
            the previous save left them, which §3.20 keeps in a separate file
            precisely because losing them is not losing work. Between the
            second and the third, nothing at all for a bundle that had a
            manifest, since `manifestText` is a pure function of the format
            version and the third write is byte for byte what was there - the
            one casualty is a save into a folder that never had one, which the
            next `open` refuses as not a bundle. The dangerous windows were
            always INSIDE writes one and two, never between them, and those are
            what the temp-and-replace closes.

            *Corrected 2026-09-30, H6 and H6b (namespace draft §23.4-23.5).*
            Killing the engine inside saves found two costs this paragraph did
            not count. On Windows the replace itself left a file under no name
            for an instant - any of the three - which `writeBytesAtomically`
            now closes with one rename. And after the first write, the autosave
            from before this save was still on offer: the folders a save
            retires go after its three writes, so a kill between offered work
            older than the show.xml just written. `DocumentWriter` now marks
            those folders `superseded` before it calls this, and an offer is
            judged against the mark.

            THE MANIFEST IS THE ONE FILE NOT IN THE SNAPSHOT, and it need not
            be: `manifestText` is a pure function of the format version, read
            from a table built once behind a function-local static and never
            written again, so it is the same bytes on whichever thread asks -
            which since PR 5.5's second half is the writer's. */
        if (! writeBytesAtomically (showFile (folder), snapshot.show, error)
            || ! writeBytesAtomically (stateFile (folder), snapshot.state, error)
            || ! writeBytesAtomically (manifestFile (folder), manifestText(), error))
            return ReadResult::failed (error);

        /*  AND A MANIFEST FROM BEFORE THE FOLDER WAS RENAMED GOES (B17), now
            that the folder has one of its own name: left, it made two, and the
            next rename a folder that did not say which it was. Only a file that
            reads as Go.dot's manifest - and never one that differs from the new by
            its capitals alone, which on a stick is the new one under the name it
            had (audit 2026-12-27, document-9). */
        juce::Array<juce::File> manifests;
        folder.findChildFiles (manifests, juce::File::findFiles, false, juce::String ("*") + manifestSuffix);

        for (const auto& old : manifests)
            if (! old.getFileName().equalsIgnoreCase (manifestFile (folder).getFileName()) && manifestVersion (old) >= 0)
                old.deleteFile();

        result.ok = true;
        return result;
    }

    //==============================================================================
    ReadResult Bundle::saveRecovery (const juce::File& folder, const ShowDocument& document)
    {
        return saveRecovery (folder, snapshotOf (document));
    }

    ReadResult Bundle::saveRecovery (const juce::File& folder, const Snapshot& snapshot)
    {
        /*  THE BUNDLE IS NOT CREATED, AND THAT IS THE WHOLE DIFFERENCE FROM
            `save` (§14.10). Nobody asked for this write, so nothing about it may
            invent a place to put it: a bundle somebody moved, renamed or
            unplugged mid-session is a `write-failed` here and a new folder full
            of orphaned files in `save`. The header argues why that asymmetry is
            the right way round. */
        if (! folder.isDirectory())
            return ReadResult::failed (folder.getFullPathName().toStdString()
                                       + " is no longer a folder; nothing was written");

        const auto destination = recoveryFolder (folder);

        /*  The subfolder, on the other hand, IS created - it is a child of a
            bundle that demonstrably exists, and creating it is what makes the
            first autosave of a session work at all. */
        if (const auto created = destination.createDirectory(); created.failed())
            return ReadResult::failed ("cannot create " + destination.getFullPathName().toStdString()
                                       + ": " + created.getErrorMessage().toStdString());

        std::string error;

        /*  The same writer, the same order and the same reasons as `save`: the
            show first, because it is the file that matters, and each write
            atomic on its own so that a crash inside one leaves the previous
            autosave whole rather than a truncated file that reads as a torn
            show. There is no manifest, so there are two writes rather than
            three. */
        if (! writeBytesAtomically (recoveryShowFile (folder), snapshot.show, error)
            || ! writeBytesAtomically (recoveryStateFile (folder), snapshot.state, error))
            return ReadResult::failed (error);

        ReadResult result;
        result.ok = true;
        return result;
    }

    ReadResult Bundle::openRecovery (const juce::File& folder, ShowDocument& document)
    {
        return openRecoveryAt (recoveryFolder (folder), document);
    }

    ReadResult Bundle::openRecoveryAt (const juce::File& recovery, ShowDocument& document)
    {
        /*  A TORN AUTOSAVE COSTS NOTHING, which is the last promise in a chain
            of them. The atomic write is what makes a half-written
            recovery/show.xml very nearly impossible; reading through a scratch
            document is what makes it harmless when a platform or a power cut
            manages it anyway - and makes a show that parses but fails
            validation just as harmless (`readThenAdopt` says why that needs
            saying). Whatever was open before this call is still open,
            unchanged, and the operator has lost nothing by asking.

            The problems name the folder by its own name - `recovery/` or
            `recovery.previous.3/` - because since the offer can live in either,
            "recovery/show.xml is torn" would send somebody to the wrong one. */
        const auto named = recovery.getFileName().toStdString() + "/" + showFileName;

        return readThenAdopt (document, [&recovery, &named] (ShowDocument& scratch)
        {
            ReadResult result;

            const auto show = recovery.getChildFile (showFileName);

            if (! show.existsAsFile())
                return ReadResult::failed (recovery.getParentDirectory().getFullPathName().toStdString()
                                           + " has no " + named);

            const auto showResult = CanonicalXml::read (show.loadFileAsString().toStdString(),
                                                        scratch);

            if (! showResult.ok)
            {
                for (const auto& problem : showResult.problems)
                    result.problems.push_back (named + ": " + problem);

                return result;
            }

            /*  The state beside it is forgiving, as state.xml always is: a
                standby that points at nothing costs a standby, and is reported
                rather than allowed to cost somebody their afternoon. */
            if (const auto state = recovery.getChildFile (stateFileName); state.existsAsFile())
            {
                const auto stateResult = EphemeralState::read (state.loadFileAsString().toStdString(),
                                                               scratch);

                for (const auto& problem : stateResult.problems)
                    result.problems.push_back (problem);
            }

            result.ok = true;
            return result;
        });
    }

    bool Bundle::discardRecovery (const juce::File& folder)
    {
        return discardRecoveryAt (recoveryFolder (folder));
    }

    bool Bundle::discardRecoveryAt (const juce::File& recovery)
    {
        /*  A FOLDER THAT WAS NEVER THERE IS A FOLDER THAT IS GONE. The caller
            that cares about the difference - `document.discardRecovery`, which
            refuses an empty gesture rather than pretending it worked - asks
            first; every other caller only wants it gone, and a clean exit that
            reported a failure for a bundle nobody ever autosaved would be
            reporting the ordinary case. */
        if (! recovery.exists())
            return true;

        /*  THE SHOW FIRST, AND ALONE IF IT WILL NOT GO (H6b; Bundle.h says
            why). A kill after this line leaves a folder that is no offer. */
        if (! recovery.getChildFile (showFileName).deleteFile())
            return false;

        return recovery.deleteRecursively();
    }

    ReadResult Bundle::adoptOfferedRecovery (ShowDocument& document, DocumentSession& session,
                                             DocumentWriter& writer)
    {
        if (! hasRecoveryOffer (session))
            return ReadResult::failed ("no earlier session's recovery is offered");

        const auto offered = session.offeredRecovery;
        const auto inPlace = offered == recoveryFolder (session.folder);

        /*  A FOLDER THAT HAS GONE TAKES THE OFFER WITH IT. Somebody deleted it
            by hand; there is nothing to adopt and nothing left to answer, and an
            offer kept standing over an empty place is a banner nobody can
            dismiss. Still a refusal, because nothing was adopted. */
        if (! offered.isDirectory())
        {
            writer.setOffer (juce::File());
            session.offeredRecovery = juce::File();

            return ReadResult::failed (offered.getFullPathName().toStdString()
                                       + " is no longer there; nothing was adopted");
        }

        /*  A torn or missing show refuses here and the offer stands - a refusal
            answers nothing, and a torn afternoon is still one somebody may want
            to discard. The document is untouched (`readThenAdopt`). */
        auto recovered = openRecoveryAt (offered, document);

        if (! recovered.ok)
            return recovered;

        writer.setOffer (juce::File());
        session.offeredRecovery = juce::File();

        if (inPlace)
        {
            session.autosavedRevision = document.showRevision();
        }
        else
        {
            session.autosavedRevision = 0;
            writer.setConsumed (offered);
        }

        return recovered;
    }

    ReadResult Bundle::saveCopy (const juce::File& destination, const ShowDocument& document,
                                 const juce::File& source)
    {
        return saveCopy (destination, snapshotOf (document), source);
    }

    ReadResult Bundle::saveCopy (const juce::File& destination, const Snapshot& snapshot,
                                 const juce::File& source)
    {
        /*  THE FILES `save` REFUSES, copied rather than written - and copied
            FIRST. They describe somebody else's programs; Go.dot only reads
            them, and a save that rewrote them would claim an authorship it does
            not have. A copy claims nothing, which is why this is
            save-plus-a-copy and has a name that says so.

            FIRST, BECAUSE THE MANIFEST IS WHAT MAKES A FOLDER A BUNDLE, and
            `save` writes it last. Copied after the save, the descriptions
            arrived in a folder that was already an openable bundle, so there was
            a window in which a reader saw a show whose mounts pointed at files
            still being written - and a crash in that window left exactly that on
            disk: a bundle that opens, with mounts that describe nothing. Copied
            before, the manifest's arrival means everything else has, and a crash
            part-way leaves a folder with no manifest, which `open` refuses
            outright rather than half-loads. *This ordering is a correction (PR
            5.5, 2026-09-11):* the first build copied afterwards, and the
            black-box driver read a namespace description at nought bytes
            because of it.

            A SOURCE WITH NO `namespaces/` IS AN ORDINARY CASE and not a
            failure: a show with no mounts has no descriptions to carry, and a
            replay's `--out` never has one, because nothing Go.dot writes puts
            them there.

            A copy that fails is REPORTED AND DOES NOT STOP THE SAVE. The show is
            what somebody asked to have written, and a refusal that withheld a
            good show.xml because its companions could not follow would be a
            worse answer than a copy whose mounts have to be pointed at their
            descriptions again - so the save still runs, `ok` is the save's, and
            the problem is in the list, which is the same asymmetry `open` draws
            between what costs somebody their work and what does not. */
        std::vector<std::string> copyProblems;

        if (const auto namespaces = namespacesFolder (source); namespaces.isDirectory())
            if (! namespaces.copyDirectoryTo (namespacesFolder (destination)))
                copyProblems.push_back ("could not copy " + namespaces.getFullPathName().toStdString()
                                        + " into " + destination.getFullPathName().toStdString());

        /*  AND THE FONTS IT CARRIES, WHOLE (namespace draft §62, AKX): a show
            saved somewhere new draws its words as the old one did. Small
            files, and the show's own, so never a question. */
        if (const auto fonts = source.getChildFile ("fonts"); fonts.isDirectory() && source != destination)
            if (! fonts.copyDirectoryTo (destination.getChildFile ("fonts")))
                copyProblems.push_back ("could not copy " + fonts.getFullPathName().toStdString()
                                        + " into " + destination.getFullPathName().toStdString());

        /*  AND WHAT ITS PLUGINS KEEP (audit 2026-12-26, B18): the presets the
            show names and each insert's state - an impulse response, a sample,
            a mode - which no value in show.xml says. Left behind, the copy
            played every plugin at its defaults and said nothing. */
        if (const auto plugins = source.getChildFile ("plugins"); plugins.isDirectory() && source != destination)
            if (! plugins.copyDirectoryTo (destination.getChildFile ("plugins")))
                copyProblems.push_back ("could not copy " + plugins.getFullPathName().toStdString()
                                        + " into " + destination.getFullPathName().toStdString());

        /*  A SHOW ALREADY IN THAT FOLDER IS KEPT BESIDE THE COPY THAT REPLACES
            IT (audit 2026-12-24, A16; namespace draft §185). The window asks
            for an empty folder and nothing holds anybody to it: a copy saved
            into a folder that held another show wrote over it, and that show
            was gone with no word. Its show.xml and state.xml go into
            `replaced/` first - one folder, holding whatever the LAST copy
            replaced, so an archive saved into every night does not grow by a
            folder a night. `open` reads none of it: it holds no manifest. A
            copy that cannot be kept is said and does not stop the save, as a
            description that cannot follow does not. */
        if (destination != source)
            if (const auto there = showFile (destination); there.existsAsFile())
            {
                const auto aside = destination.getChildFile ("replaced");
                auto kept = aside.createDirectory().wasOk()
                              && audio::copyWhole (there, aside.getChildFile (there.getFileName()));

                if (const auto state = stateFile (destination); kept && state.existsAsFile())
                    kept = audio::copyWhole (state, aside.getChildFile (state.getFileName()));

                if (! kept)
                    copyProblems.push_back ("could not keep the show already in "
                                            + destination.getFullPathName().toStdString() + " before replacing it");
            }

        auto result = save (destination, snapshot);

        for (auto& problem : copyProblems)
            result.problems.push_back (std::move (problem));

        return result;
    }

    std::vector<std::string> Bundle::carryMedia (const juce::File& destination, const juce::File& source,
                                                 const std::vector<std::string>& named)
    {
        std::vector<std::string> problems;
        const auto into = destination.getChildFile ("media");

        /*  LISTED BEFORE ANYTHING IS COPIED, so that a copy somebody saved
            inside the very media/ it reads cannot walk into what it writes. */
        for (const auto& sound : audio::mediaACopyWouldNotFind (destination.getFullPathName().toStdString(),
                                                                source.getFullPathName().toStdString(), named))
        {
            const juce::File from { juce::String (sound.from) };
            const auto to = into.getChildFile (juce::String (sound.relative));
            const auto temp = temporaryFor (to);

            if (to.getParentDirectory().createDirectory().wasOk() && audio::copyWhole (from, temp) && temp.moveFileTo (to))
                continue;

            temp.deleteFile();
            problems.push_back ("could not copy " + sound.from + " into " + into.getFullPathName().toStdString());
        }

        return problems;
    }

    //==============================================================================
    namespace
    {
        /*  THE ONE PLACE THE TICK THREAD WAITS FOR THE WRITER, shared by the
            two commands that must see the disk as it will be once everything
            already asked for has landed: `document.revert` and
            `document.recover`.

            WHY THEY MUST: both read files, and a save still in the queue would
            have a revert read the show.xml from BEFORE it - a revert to the
            file somebody saved over a moment ago, which is a wrong answer
            delivered on time - and an autosave still in the queue may be about
            to rename the very folder a recovery would read.

            WHY THE WAIT IS ACCEPTABLE HERE AND WOULD NOT BE ON THE GO PATH. It
            is bounded by what is queued - a save, an autosave, a copy or two,
            each one write-flush-replace: tens of milliseconds on the box M23
            measured, a tick or two late. These two are a person's gestures,
            taken deliberately and rarely, and both replace the whole show and
            clear its history - a tick or two is the least of what they cost -
            and during a performance both are refused by the lock before this is
            reached, which is also why `document.discardRecovery`, which the
            lock lets through, does not come here and is a job instead. GO reads
            no file, waits for no writer and never calls this; a GO submitted
            while one of these is draining costs the late tick it lands in,
            exactly as it would behind any slow command.

            AND SETTLES STRAIGHT AFTER, so that the session these handlers read
            - where the offer lives, which revision the folder holds - is the
            one the disk now agrees with, rather than the one the after-tick
            would have told them about a tick from now. */
        void waitForTheDisk (DocumentSession& session, DocumentWriter& writer)
        {
            writer.drain();
            settle (session, writer);
        }

        /*  A NAME THAT IS ONE FILE IN ONE FOLDER, and nothing that could leave
            it: what a description the other machine sends may be called before
            it is written into `namespaces/`. */
        bool isPlainFileName (const std::string& name)
        {
            if (name.empty() || name == "." || name == ".."
                  || name.find_first_of ("/\\:") != std::string::npos)
                return false;

            return juce::File::createLegalFileName (juce::String (name)).toStdString() == name;
        }

        /*  `<folder>/<name>`, or the first `<name>.N` from 2 that nothing in the
            folder is called - a file or a folder - so a second taking in the
            same second never writes into the first's. */
        juce::File freeChild (const juce::File& folder, const std::string& name)
        {
            auto candidate = folder.getChildFile (juce::String (name));

            for (int n = 2; candidate.exists(); ++n)
                candidate = folder.getChildFile (juce::String (name) + "." + juce::String (n));

            return candidate;
        }
    }

    //==============================================================================
    ReadResult Bundle::adoptShow (ShowDocument& document, DocumentSession& session, DocumentWriter& writer,
                                  const std::string& decided, const std::vector<Description>& descriptions,
                                  const std::string& asideName, std::string& asideUsed)
    {
        asideUsed.clear();

        /*  THE TEXT READS HERE, OR NOTHING IS TOUCHED: into a document of its
            own, which refuses rather than repairs (CanonicalXml::read), so a
            show this build cannot read - a newer format, a text cut short -
            costs this machine nothing. Then this machine's rows go back in. */
        ShowDocument taken;
        const auto read = CanonicalXml::read (decided, taken);

        if (! read.ok)
        {
            ReadResult refused;

            for (const auto& problem : read.problems)
                refused.problems.push_back ("the other machine's show: " + problem);

            return refused;
        }

        for (const auto& description : descriptions)
            if (! isPlainFileName (description.name))
                return ReadResult::failed ("the other machine's device description \"" + description.name
                                           + "\" is not a file name this machine can write");

        putMachineRowsBack (taken.root(), document.root());

        const auto showText = CanonicalXml::write (taken);
        const auto stateText = EphemeralState::write (document);

        //  Everything already asked of the writer, landed, before a file is read or set aside.
        waitForTheDisk (session, writer);

        const auto folder = session.folder;

        if (! folder.isDirectory())
            return ReadResult::failed (folder.getFullPathName().toStdString()
                                       + " is no longer a folder; nothing was taken");

        /*  SET ASIDE, AND NEVER DELETED: copies of what this machine had, made
            before a byte of it is written over, in a folder of the bundle the
            log header's hash never reads (`contentHash` reads show.xml,
            state.xml and the files of namespaces/ alone) and `open` never
            mistakes for a show (it holds no manifest). Copies rather than moves,
            so at every moment show.xml is either this machine's whole or the
            other's whole. */
        const auto aside = freeChild (folder, asideName);

        if (const auto made = aside.createDirectory(); made.failed())
            return ReadResult::failed ("cannot create " + aside.getFullPathName().toStdString() + ": "
                                       + made.getErrorMessage().toStdString());

        for (const auto& file : { showFile (folder), stateFile (folder) })
            if (file.existsAsFile() && ! audio::copyWhole (file, aside.getChildFile (file.getFileName())))
                return ReadResult::failed ("could not set " + file.getFullPathName().toStdString() + " aside in "
                                           + aside.getFullPathName().toStdString() + "; nothing was taken");

        if (const auto namespaces = namespacesFolder (folder); namespaces.isDirectory())
            if (! namespaces.copyDirectoryTo (aside.getChildFile (namespacesDir)))
                return ReadResult::failed ("could not set " + namespaces.getFullPathName().toStdString()
                                           + " aside in " + aside.getFullPathName().toStdString()
                                           + "; nothing was taken");

        asideUsed = aside.getFileName().toStdString();

        /*  FROM HERE ON A FAILURE LEAVES THE FOLDER PART THIS MACHINE'S AND PART
            THE OTHER'S (audit 2026-12-24, A14; namespace draft §185), and two
            things were not said. The error named the file that failed and not
            where this machine's whole show had just been put, which is the one
            thing somebody needs to know then. And the session went on reading
            as saved, though what the folder holds is no longer the show on
            screen: a quit lost nothing by the dot's account and left a show
            nobody had made. So each failure below names the folder set aside,
            and the dot is lit - a save puts this machine's show back whole. */
        const auto halfTaken = [&session, &aside] (const std::string& why)
        {
            session.savedRevision = ~std::uint64_t { 0 };    // no revision the document will ever have
            session.savedShow.clear();

            return ReadResult::failed (why + "; the show this machine had is whole in "
                                       + aside.getFullPathName().toStdString()
                                       + ", and saving puts it back");
        };

        //  Then written over, each file whole or not at all.
        std::string error;

        if (! writeBytesAtomically (showFile (folder), showText, error)
              || ! writeBytesAtomically (stateFile (folder), stateText, error))
            return halfTaken (error);

        const auto namespaces = namespacesFolder (folder);

        if (! descriptions.empty() || namespaces.isDirectory())
        {
            if (const auto made = namespaces.createDirectory(); made.failed())
                return halfTaken ("cannot create " + namespaces.getFullPathName().toStdString() + ": "
                                  + made.getErrorMessage().toStdString());

            std::set<std::string> kept;

            for (const auto& description : descriptions)
            {
                kept.insert (description.name);

                if (! writeBytesAtomically (namespaces.getChildFile (juce::String (description.name)),
                                            description.bytes, error))
                    return halfTaken (error);
            }

            //  A description of this machine's own the other's show has not: set aside above, gone from here.
            for (const auto& file : namespaces.findChildFiles (juce::File::findFiles, false))
                if (kept.count (file.getFileName().toStdString()) == 0 && ! file.deleteFile())
                    return halfTaken ("could not take " + file.getFullPathName().toStdString() + " away");
        }

        /*  RELOADED AS A REVERT RELOADS: through a scratch document, so a
            folder that will not read back refuses with the show on screen
            untouched, and through `adopt`, which clears the history (AFY). */
        const auto reloaded = readThenAdopt (document,
                                             [&folder] (ShowDocument& scratch) { return open (folder, scratch); });

        if (! reloaded.ok)
            return halfTaken (reloaded.problems.empty() ? std::string ("the show taken did not read back")
                                                        : reloaded.problems.front());

        /*  AND THE SESSION AS A REVERT LEAVES IT: the folder holds this show,
            so the dot goes out and this session's `recovery/` - a copy of the
            show just set aside - goes too, unless an earlier session's offer
            still lives there. */
        session.savedRevision = document.showRevision();
        session.savedShow = snapshotOf (document).show;

        if (session.offeredRecovery != recoveryFolder (folder))
        {
            discardRecovery (folder);
            session.autosavedRevision = 0;
        }

        return reloaded;
    }

    void registerBundleCommands (CommandRegistry& registry,
                                 ShowDocument& document,
                                 DocumentSession& session,
                                 DocumentWriter& writer,
                                 const juce::File& copiesFolder)
    {
        /*  WHERE THE OFFER IS, TOLD TO THE WRITER ONCE, before any command can
            run. From here on the writer's copy is the one acted on, because
            only the writer knows whether its own rename worked
            (DocumentWriter.h); the session learns each move from a completion. */
        writer.setOffer (session.offeredRecovery);

        registry.add ({ "document.save",
                        "Writes the show back to the bundle it was loaded from.",
                        {},
                        true,
                        [&document, &session, &writer] (CommandContext& context,
                                                        const std::vector<osc::Value>& args)
                        {
                            /*  THE SNAPSHOT HERE, THE BYTES ON THE WRITER (PR 5.5,
                                second half, at the author's direction). The
                                serialisation stays on the tick thread because
                                the document has one writer and that is what
                                makes reading it safe; the write - M23's twenty
                                milliseconds of flushing and replacing - goes to
                                the thread that can afford to wait for a disk.

                                SO THE `A` THIS RETURNS MEANS "TAKEN, AND HANDED
                                TO THE WRITER", which it was. Until this change a
                                failed write was refused here, because the `A`
                                meant the bytes had landed; now the record is
                                written before they have, and a write that fails
                                cannot un-write it. What a failure does instead
                                is what the operator actually needs from it: the
                                dot stays lit, because `savedRevision` is stamped
                                only by a completion that says the bytes landed,
                                and `/godot/document/writeError` says which file
                                and why - the diagnosis the reason code never
                                had room for (`settle`, in DocumentWriter.cpp).

                                THE DOT GOES OUT WHEN THE WRITER SAYS SO, and
                                with the revision this snapshot was taken at: an
                                edit that lands while the bytes are on their way
                                is not in them, and stays lit. A save that got as
                                far as show.xml and failed on state.xml stamps
                                nothing, as before - a lit dot over a show.xml
                                that is in fact current, which the next save that
                                lands puts out.

                                AND THIS SESSION'S `recovery/` GOES, on the
                                writer, after these bytes and before anything
                                queued behind them, because the work has become
                                the show (§14.10) - except while it still holds
                                an earlier session's unanswered offer, which this
                                save says nothing about. The writer decides that
                                when the job runs, not here: DocumentWriter.cpp
                                says why the moment matters. */
                            WriteJob job;
                            job.kind = WriteJob::Kind::save;
                            job.folder = session.folder;
                            job.snapshot = Bundle::snapshotOf (document);
                            job.tick = context.tick;

                            writer.submit (std::move (job));
                            return Outcome::ok (args);
                        } });

        //----------------------------------------------------------------------
        /*  `document.autosave` - THE ONE COMMAND IN THIS ENGINE NOBODY ASKS FOR
            (§14.8, §14.10).

            ORIGIN `engine`, DECIDED BY A HOOK, APPLIED BY THIS HANDLER, and the
            split is Phase 3's rule rather than a new one: the hook decides, the
            handler applies. The arithmetic over the session - now, rather than
            in a second's time - is a decision taken by something watching the
            clock, and a replay runs no hooks; a replay that re-derived it would
            be a second implementation of one judgement, drifting from the first
            the moment either changed. So the record carries the tick and the
            replay re-injects it, which is what makes a replayed session write
            the same files at the same ticks as the session it replays.

            REPLAY-IDEMPOTENT, which is what lets it be registered at all: it
            reads the document and writes two files, so applying it twice from
            the same document produces the same bytes twice.

            NO ARGUMENTS. What it wrote is not in the record because a record of
            the bytes would be a record of something nobody decided - the same
            argument `audio.editBuilt` makes, whose comment is the sentence to
            keep: the graph exists, and that is an event, not a variable being
            set. A save that happened is an event. The bytes it wrote are not.

            AND THIS MACHINE'S (namespace draft §58, RD.3, AGC): a crash copy is
            of this machine's session, in this machine's folder, on its own
            clock. Never sent to a backup, and no step of undo. */
        registry.add (machineLocal ({ "document.autosave",
                        "Writes the show to the bundle's recovery folder. The engine decides this.",
                        {},
                        true,
                        [&document, &session, &writer] (CommandContext& context,
                                                        const std::vector<osc::Value>& args)
                        {
                            /*  STAMPED FIRST, AND ON EVERY PATH, because what
                                this clock measures is the ATTEMPT. A refused or
                                failed autosave leaves `autosavedRevision` where
                                it was, so the "is there anything to write" half
                                of `autosaveDue` stays true; without this stamp
                                the quiet term would stay true with it and a
                                bundle on a stick somebody pulled out would write
                                a refused record fifty times a second, for as
                                long as the show stayed open. With it, the same
                                bundle is one refusal every thirty seconds - and
                                an autosave the writer has not yet confirmed is
                                never submitted twice. */
                            session.lastAutosaveTick = context.tick;

                            /*  THE FOLDER IS NOT ASKED ABOUT HERE (audit
                                2026-12-26, B3). It was, by one `stat`, which is
                                nothing on a disk that answers; on a share that
                                has dropped or a disk waking up it holds this
                                thread as long as the disk takes, and GO, Esc and
                                every other command wait with it. The writer asks
                                when the job runs, never invents a folder that
                                has gone, and says so at `writeError`, every
                                thirty seconds while it stays so. */

                            /*  THE SNAPSHOT, AND THE BYTES TO THE WRITER.
                                The `A` means "taken, and handed over"; whether
                                the bytes landed comes back through a
                                completion, and so does the rename that moves an
                                earlier session's unanswered recovery aside
                                first, when it is still in the way.

                                WHAT `recovery/` HOLDS IS STAMPED THEN, not now,
                                with this snapshot's revision. It is not the dot
                                either way: the document is still dirty, and
                                truthfully so, because what is on disk as the
                                SHOW is still what it was. It says only that the
                                same bytes need not be written again until
                                something moves.

                                AND THE OFFER IS NOT ANSWERED BY IT. This
                                session's own autosave is this session's own
                                work, already in the document in front of the
                                operator; `/godot/document/recovery` reports
                                somebody ELSE's unfinished afternoon, which the
                                writer moves out of the way and does not touch
                                otherwise. */
                            WriteJob job;
                            job.kind = WriteJob::Kind::autosave;
                            job.folder = session.folder;
                            job.snapshot = Bundle::snapshotOf (document);
                            job.tick = context.tick;

                            /*  A SHOW BACK TO WHAT THE FOLDER HOLDS IS SAVED
                                INSTEAD (§39, the author's niggle of
                                2026-10-07): a cue pasted, moved and deleted
                                after a save leaves the bytes the save wrote and
                                a history that moved, and an autosave of those
                                bytes was a `recovery/` the next open offered as
                                lost work - the very show he had saved. The same
                                bytes as a save put the dot out and take this
                                session's `recovery/` with them, on the save's
                                own terms (an earlier session's offer is left as
                                it is). Not under the lock, where a client
                                offers no Save: there the autosave stays what it
                                was. Replayed, the same document makes the same
                                choice, so the record needs nothing new. */
                            if (! document.isLocked() && showIsAsSaved (session, job.snapshot.show))
                                job.kind = WriteJob::Kind::save;

                            job.unattended = true;

                            writer.submit (std::move (job));
                            return Outcome::ok (args);
                        } }));

        //----------------------------------------------------------------------
        /*  `document.recover` - THAT THE ABANDONED AFTERNOON WAS WORTH KEEPING,
            which is a decision the engine will not take on anybody's behalf.

            The engine is headless and has nobody to ask, so on open it says the
            folder is there and does nothing else (§14.10). Adopting it silently
            would be wrong three times over: the show on screen would differ
            from the file the operator opened with no gesture in between; it
            would decide for them that the afternoon was worth keeping, which is
            the one decision autosave exists to leave open; and `adopt` replaces
            the root wholesale, lock included, so a silent adopt could unlock a
            locked show because a file on disk said so - during a performance.

            THIS MACHINE'S (RD.3), as `document.discardRecovery` is: what it
            adopts is the trace of a session that crashed HERE, in this
            machine's folder. A backup has its own folder and its own afternoon,
            and a main recovering one says nothing about it. */
        registry.add (machineLocal ({ "document.recover",
                        "Adopts the recovery an earlier session left, replacing the open show.",
                        {},
                        true,
                        [&document, &session, &writer] (CommandContext&,
                                                        const std::vector<osc::Value>& args)
                        {
                            /*  ASKED IN THE HANDLER, like undo's, because this
                                knocks at no door: `adopt` is a hatch that
                                replaces the show and the lock with it, so the
                                four predicates never see it (§14.11). Asked
                                FIRST, before a byte is read and before the
                                writer is waited for, so that a locked show
                                answers `locked` at once - and so that a locked
                                show, which is a show being performed, never
                                reaches the wait below at all. */
                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            waitForTheDisk (session, writer);

                            /*  THE OFFER, WHEREVER IT NOW LIVES (§14.10, as the
                                author decided it on 2026-09-11) - `recovery/`
                                if nothing has moved it, a `recovery.previous.N/`
                                if this session's autosave has - adopted by the
                                same function `wfg serve --recover` uses, which
                                says what each case leaves behind.

                                *This replaces a rule of the first half, which
                                asked the disk and not the latch:* with an offer
                                that can move, "the disk" is two places, and a
                                session with no offer has nothing this command
                                could be about - its own `recovery/` is its own
                                work, already on screen, and adopting it would be
                                an undo nobody asked for. The disk is still asked
                                the one question it can answer: whether the
                                offer's folder, and the show inside it, are
                                still there.

                                ONE WORD FOR EVERY REFUSAL, and it is the word
                                §14.7's table gives this command: no offer, an
                                offer whose folder has gone, a show inside it
                                that is torn - each is nothing anybody can adopt,
                                which is what `no-recovery` says. Inventing a
                                code for a file the atomic write makes very
                                nearly impossible would be adding a clause to a
                                contract nothing would ever write. The document
                                is untouched every time.

                                THE DOT STAYS LIT, DELIBERATELY, on success: the
                                recovered work is not on disk as the show, and
                                the dot is telling the truth - `document.revert`'s
                                rule read the other way round. The history went
                                with the show it was about: `adopt` clears it
                                before the swap, because every action on the
                                stack holds a handle into a tree that is about to
                                be replaced. */
                            if (! Bundle::adoptOfferedRecovery (document, session, writer).ok)
                                return Outcome::rejected (reason::noRecovery);

                            return Outcome::ok (args);
                        } }));

        //----------------------------------------------------------------------
        registry.add (machineLocal ({ "document.discardRecovery",
                        "Deletes the recovery an earlier session left, wherever it now lives.",
                        {},
                        true,
                        [&session, &writer] (CommandContext& context,
                                             const std::vector<osc::Value>& args)
                        {
                            /*  NOT REFUSED BY THE LOCK. It deletes bytes and
                                touches the document not at all, so it belongs
                                with the save and the copy in §14.7's "keeps
                                working" row.

                                WHICH IS WHY IT IS A JOB AND WAITS FOR NOTHING
                                (PR 5.5, second half). A command the lock lets
                                through can be asked for during a performance,
                                and one that drained the writer then could hold a
                                GO behind a disk. As a job it costs this thread a
                                push, and it runs behind anything queued before
                                it - including the rename that may be moving the
                                very folder it deletes, so it deletes the offer
                                where it is and not where it was.

                                AN EMPTY GESTURE IS STILL REFUSED, HERE: a
                                session with no offer has nothing this command
                                could be about - its own `recovery/` is its own
                                work, and deleting it would take a crash copy
                                away from somebody still writing. A client that
                                cannot tell "I deleted it" from "there was
                                nothing there" shows the operator a folder it has
                                just failed to remove.

                                THE ANSWER ARRIVES WITH THE WRITER'S. The offer
                                is withdrawn by the completion that says the
                                folder has gone, so `/godot/document/recovery`
                                goes false a tick or two after this record and
                                never while the folder is still on the disk; a
                                deletion that fails leaves it standing and says
                                why at `/godot/document/writeError`. The folder,
                                not the show file in it, is what goes, which is
                                where this differs from `recover`: a folder
                                holding only a torn file has nothing to adopt
                                and is still something to delete. */
                            if (! hasRecoveryOffer (session))
                                return Outcome::rejected (reason::noRecovery);

                            WriteJob job;
                            job.kind = WriteJob::Kind::discardRecovery;
                            job.folder = session.folder;
                            job.tick = context.tick;

                            writer.submit (std::move (job));
                            return Outcome::ok (args);
                        } }));

        //----------------------------------------------------------------------
        /*  `document.revert` - THAT THE BUNDLE ON DISK WINS.

            The undo of everything, for the session that decides an afternoon
            was wrong. It clears the history, so nothing before it is undoable
            either, which is the one property that makes it different in kind
            from an undo rather than a large one. */
        registry.add ({ "document.revert",
                        "Loads the bundle from disk again, discarding every change since the last save.",
                        {},
                        true,
                        [&document, &session, &writer] (CommandContext&,
                                                        const std::vector<osc::Value>& args)
                        {
                            /*  The lock first, for `recover`'s reason: a show
                                being performed is refused before anything is
                                read or waited for. */
                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            /*  AND THEN EVERYTHING ALREADY ASKED FOR, LANDED. A
                                save queued a tick ago has not replaced show.xml
                                yet, and a revert that read it now would bring
                                back the file from before the save - the one
                                wrong answer a revert must never give. */
                            waitForTheDisk (session, writer);

                            /*  Through a scratch document, so that a refused
                                revert is a revert that changed nothing - not
                                one that replaced the show and then reported a
                                validation failure (`readThenAdopt`). */
                            const auto reloaded = readThenAdopt (
                                document,
                                [&session] (ShowDocument& scratch)
                                {
                                    return Bundle::open (session.folder, scratch);
                                });

                            /*  `bad-address` and not `write-failed`: nothing was
                                being written, and what failed is that the
                                folder this session names is no longer a
                                readable bundle - which IS a fact about a path,
                                and is the one refusal in this file that
                                genuinely sends somebody to look at one. */
                            if (! reloaded.ok)
                                return Outcome::rejected (reason::badAddress);

                            /*  AND IT DOES NOT LEAVE THE DOT LIT, which takes a
                                re-stamp rather than nothing at all. `adopt`
                                ends in "a load is the largest change there is"
                                and bumps the show counter, so a revert that did
                                not re-stamp would report unsaved changes at the
                                instant the document matched the disk.
                                `document.recover` re-stamps nothing, for the
                                same reason read the other way: the show on disk
                                is NOT what the document now holds.

                                AND THIS SESSION'S `recovery/` GOES ON
                                `document.save`'s TERMS, because after this line
                                the document and the folder hold the same show,
                                which is the reason the save gives. What the
                                folder holds is then a copy of the very work the
                                operator has just thrown away, and a crash
                                before the next edit would have the next start
                                offer it back to them. Not while `recovery/`
                                still holds an earlier session's offer, though:
                                a revert says the bundle wins, and says nothing
                                about somebody else's afternoon - and a
                                `recovery.previous.N/` is never touched here at
                                all.

                                DELETED HERE, ON THIS THREAD, and that is safe
                                for exactly one reason: the writer was drained
                                above and only this thread gives it work, so
                                nothing can be queued ahead of this deletion or
                                land behind it until the handler returns. The
                                session was settled in the same breath, so the
                                offer it names is where the disk has it. */
                            session.savedRevision = document.showRevision();
                            session.savedShow = Bundle::snapshotOf (document).show;

                            if (session.offeredRecovery != Bundle::recoveryFolder (session.folder))
                            {
                                Bundle::discardRecovery (session.folder);
                                session.autosavedRevision = 0;
                            }

                            return Outcome::ok (args);
                        } });

        //----------------------------------------------------------------------
        /*  `document.saveAs <path>` - THAT THESE BYTES ARE ALSO SOMEWHERE ELSE.

            IT DOES NOT RE-POINT THE SESSION, and that is the half most likely
            to be argued about (plan decision 7, here to be overruled early
            rather than late). A "save a copy for the archive" gesture that
            silently makes the archive the live document is a trap with a delay
            fuse: the operator's next Ctrl-S goes somewhere they did not name,
            and they find out at the next load. A client that wants to work in
            the copy opens it, and opening is a restart.

            `media`, OPTIONAL AND FALSE UNLESS SAID (namespace draft §32): the
            copy also carries the sounds it would not find where it lands
            (`Bundle::carryMedia`). Never by default, for the reason `saveCopy`
            leaves media/ behind - a copy that silently duplicated gigabytes is
            a gesture nobody uses twice - so the window asks when the copy
            leaves the show's folder, and a script says so.

            A PATH ON THIS MACHINE (namespace draft §58, RD.3, AGC), so this
            machine's alone: a copy for the archive asked of the main is not a
            copy the backup should write into a folder of the same name on its
            own disk. Never sent down the link, and no step of undo. A save
            is the show's: each machine keeps its own copy of the show as the
            show now is. */
        registry.add (machineLocal ({ "document.saveAs",
                        "Writes the show into another folder, as a copy. The session keeps its own. "
                        "With media, the copy carries the sounds it would not find there.",
                        { { "path", 's', false }, { "media", 'T', true } },
                        true,
                        [&document, &session, &writer, copiesFolder] (CommandContext& context,
                                                                      const std::vector<osc::Value>& args)
                        {
                            /*  Indexed without a guard, as every handler with a
                                required parameter is: the registry has already
                                refused a call that arrived without one, with
                                `arity`, before this ran. */
                            const auto path = args[0].getString();

                            /*  The check that needs no disk, and so still
                                refuses at once: a copy with nowhere to go. */
                            if (path.empty())
                                return Outcome::rejected (reason::badAddress);

                            /*  RESOLVED AGAINST THE WORKING DIRECTORY, exactly
                                as every path this binary is handed on a command
                                line is. `getChildFile` returns an absolute path
                                unchanged, so a client that knows where it wants
                                the copy says so in full and a script run beside
                                its show may say `archive/tuesday`. A bare
                                juce::File on a relative string is an assertion
                                in a debug build and an empty path in a release
                                one, which is the failure this line exists to
                                not have.

                                Unless there is a copies folder, which only a
                                replay supplies; the declaration says why. */
                            const auto destination =
                                copiesFolder.getFullPathName().isEmpty()
                                  ? juce::File::getCurrentWorkingDirectory().getChildFile (path)
                                  : copiesFolder.getChildFile ("saveAs")
                                                .getChildFile (lastComponentOf (path));

                            /*  ON THE SAME WRITER AS THE SAVE, at the author's
                                direction (2026-09-11): the same three writes,
                                plus the directory copy, and the same reason for
                                keeping them off the thread GO shares. The
                                destination is resolved here, where the working
                                directory and the copies folder are known, and
                                handed over as a plain path. A copy that fails
                                comes back through the writer's completions to
                                `/godot/document/writeError`, like a save's.

                                NO STAMP OF ANY KIND, then or now. The session
                                still points at the folder it opened, whose
                                show.xml is still behind this document, so the
                                dot stays exactly as it was - which is the truth,
                                and is what makes this a copy rather than a
                                save. */
                            WriteJob job;
                            job.kind = WriteJob::Kind::saveAs;
                            job.folder = destination;
                            job.source = session.folder;
                            job.snapshot = Bundle::snapshotOf (document);
                            job.tick = context.tick;

                            if (args.size() > 1 && args[1].getBool())
                            {
                                job.withMedia = true;
                                job.named = audio::mediaFilesNamedBy (document);

                                /*  AND THE PICTURES, which live beside the
                                    sounds under media/ (Phase 8a). */
                                for (auto& picture : audio::pictureFilesNamedBy (document))
                                    job.named.push_back (std::move (picture));
                            }

                            writer.submit (std::move (job));
                            return Outcome::ok (args);
                        } }));
    }
}
