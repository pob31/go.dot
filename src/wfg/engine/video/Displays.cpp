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

#if defined (_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

#include <wfg/engine/video/Displays.h>

#include <wfg/engine/video/MacScreens.h>   // the Mac's half, answered in Displays_mac.mm

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace wfg::video
{
    namespace
    {
       #if defined (_WIN32)
        std::string narrow (const wchar_t* text)
        {
            return juce::String (text).toStdString();
        }

        /*  THE MONITOR'S OWN NAME AND ITS DEVICE PATH, by the GDI name of the
            output it is on (\\.\DISPLAY1), from the display-configuration
            API - which, unlike EnumDisplayDevices, says what the monitor
            calls itself rather than "Generic PnP Monitor". */
        struct WindowsName
        {
            std::string friendly;
            std::string path;
        };

        std::map<std::string, WindowsName> windowsNamesByGdi()
        {
            std::map<std::string, WindowsName> out;

            UINT32 pathCount = 0, modeCount = 0;

            if (::GetDisplayConfigBufferSizes (QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
                return out;

            std::vector<DISPLAYCONFIG_PATH_INFO> paths (pathCount);
            std::vector<DISPLAYCONFIG_MODE_INFO> modes (modeCount);

            if (::QueryDisplayConfig (QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount,
                                      modes.data(), nullptr) != ERROR_SUCCESS)
                return out;

            for (UINT32 n = 0; n < pathCount; ++n)
            {
                DISPLAYCONFIG_SOURCE_DEVICE_NAME source {};
                source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                source.header.size = sizeof (source);
                source.header.adapterId = paths[n].sourceInfo.adapterId;
                source.header.id = paths[n].sourceInfo.id;

                DISPLAYCONFIG_TARGET_DEVICE_NAME target {};
                target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
                target.header.size = sizeof (target);
                target.header.adapterId = paths[n].targetInfo.adapterId;
                target.header.id = paths[n].targetInfo.id;

                if (::DisplayConfigGetDeviceInfo (&source.header) != ERROR_SUCCESS
                      || ::DisplayConfigGetDeviceInfo (&target.header) != ERROR_SUCCESS)
                    continue;

                out[narrow (source.viewGdiDeviceName)] = { narrow (target.monitorFriendlyDeviceName),
                                                           narrow (target.monitorDevicePath) };
            }

            return out;
        }

        /*  Where each GDI output's top-left corner is, in physical pixels -
            the top-left of JUCE's `physicalBounds`, and how the two lists meet. */
        std::map<std::pair<int, int>, std::string> gdiByCorner()
        {
            std::map<std::pair<int, int>, std::string> out;

            ::EnumDisplayMonitors (nullptr, nullptr,
                                   [] (HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL
                                   {
                                       MONITORINFOEXW info {};
                                       info.cbSize = sizeof (info);

                                       if (::GetMonitorInfoW (monitor, &info))
                                           (*reinterpret_cast<std::map<std::pair<int, int>, std::string>*> (data))
                                               [{ static_cast<int> (info.rcMonitor.left), static_cast<int> (info.rcMonitor.top) }]
                                               = narrow (info.szDevice);

                                       return TRUE;
                                   },
                                   reinterpret_cast<LPARAM> (&out));

            return out;
        }
       #endif
    }

    Overhang overhangAmong (const DisplayInfo& display, const std::vector<DisplayInfo>& all)
    {
        if (display.physicalWidth <= 0 || display.physicalHeight <= 0)
            return {};

        const auto left = display.physicalX;
        const auto top = display.physicalY;
        const auto right = left + display.physicalWidth;
        const auto bottom = top + display.physicalHeight;

        //  Whether the strip [x0, x1) x [y0, y1) lies on another display.
        const auto touched = [&] (int x0, int y0, int x1, int y1)
        {
            for (const auto& other : all)
            {
                if (other.physicalWidth <= 0 || other.physicalHeight <= 0)
                    continue;

                if (other.physicalX == display.physicalX && other.physicalY == display.physicalY
                      && other.physicalWidth == display.physicalWidth && other.physicalHeight == display.physicalHeight)
                    continue;

                if (x0 < other.physicalX + other.physicalWidth && other.physicalX < x1
                      && y0 < other.physicalY + other.physicalHeight && other.physicalY < y1)
                    return true;
            }

            return false;
        };

        Overhang out;

        if (! touched (left, bottom, right, bottom + 1))
            out.bottom = 1;
        else if (! touched (right, top, right + 1, bottom))
            out.right = 1;
        else if (! touched (left, top - 1, right, top))
            out.top = 1;
        else if (! touched (left - 1, top, left, bottom))
            out.left = 1;
        else
            out.bottom = 1;

        return out;
    }

    Overhang windowOverhang (const DisplayInfo& display, const std::vector<DisplayInfo>& all)
    {
       #if defined (_WIN32)
        return overhangAmong (display, all);
       #else
        juce::ignoreUnused (display, all);
        return {};
       #endif
    }

    bool coverDisplay (void* nativeWindow, const DisplayInfo& display, const Overhang& overhang)
    {
       #if defined (_WIN32)
        auto* window = static_cast<HWND> (nativeWindow);

        if (window == nullptr || display.physicalWidth <= 0 || display.physicalHeight <= 0)
            return false;

        const auto x = display.physicalX - overhang.left;
        const auto y = display.physicalY - overhang.top;
        const auto width = display.physicalWidth + overhang.left + overhang.right;
        const auto height = display.physicalHeight + overhang.top + overhang.bottom;

        RECT now {};

        if (GetWindowRect (window, &now) && now.left == x && now.top == y
              && now.right - now.left == width && now.bottom - now.top == height)
            return false;

        //  No SWP_FRAMECHANGED: a borderless window has no frame to work out again.
        SetWindowPos (window, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
        return true;
       #else
        juce::ignoreUnused (nativeWindow, display, overhang);
        return false;
       #endif
    }

    std::vector<DisplayInfo> listDisplays()
    {
        std::vector<DisplayInfo> out;

        /*  ASKED OF THE SYSTEM EACH TIME, never JUCE's last answer (the
            author, 2026-10-17: a screen plugged in while Go.dot ran was offered
            in the show settings, but the output chosen on it stayed dark until
            a restart). JUCE reads its list again only when a window of this
            process hears the system say the displays changed - and the
            renderer has no window on a display it has not found yet, so it
            went on reading the list it started with. Asked once a second by
            the renderer and on a menu opening by the window, where it is cheap. */
        const_cast<juce::Displays&> (juce::Desktop::getInstance().getDisplays()).refresh();

        const auto& displays = juce::Desktop::getInstance().getDisplays().displays;

       #if defined (_WIN32)
        const auto names = windowsNamesByGdi();
        const auto corners = gdiByCorner();
       #elif JUCE_MAC
        const auto screens = macScreens();
       #endif

        int number = 0;

        for (const auto& display : displays)
        {
            ++number;

            DisplayInfo info;
            const auto bounds = display.logicalBounds.toNearestInt();
            info.x = bounds.getX();
            info.y = bounds.getY();
            info.width = bounds.getWidth();
            info.height = bounds.getHeight();
            info.isMain = display.isMain;

            const auto physical = display.physicalBounds.toNearestInt();
            info.physicalX = physical.getX();
            info.physicalY = physical.getY();
            info.physicalWidth = physical.getWidth();
            info.physicalHeight = physical.getHeight();

            if (display.verticalFrequencyHz.has_value() && *display.verticalFrequencyHz > 1.0)
                info.refreshHz = static_cast<float> (*display.verticalFrequencyHz);

           #if defined (_WIN32)
            const auto corner = corners.find ({ display.physicalBounds.getX(), display.physicalBounds.getY() });

            if (corner != corners.end())
            {
                const auto named = names.find (corner->second);

                if (named != names.end())
                {
                    info.name = named->second.friendly;
                    info.id = named->second.path;
                }

                if (info.id.empty())
                    info.id = corner->second;
            }
           #elif JUCE_MAC
            for (const auto& screen : screens)
                if (screen.x == info.x && screen.y == info.y && screen.width == info.width && screen.height == info.height)
                {
                    info.name = screen.name;
                    info.id = screen.id;
                    info.unit = screen.unit;
                }
           #endif

            /*  A NAME MADE UP ONLY WHERE THE SYSTEM GAVE NONE - a laptop's own
                panel often has none on Windows - and an identifier made of
                where it is. */
            if (info.name.empty())
                info.name = (info.isMain ? "Main display " : "Display ") + std::to_string (number);

            if (info.id.empty())
                info.id = std::to_string (info.x) + "," + std::to_string (info.y) + " "
                            + std::to_string (info.width) + "x" + std::to_string (info.height);

            out.push_back (std::move (info));
        }

        tellTwinsApart (out);
        return out;
    }

    void tellTwinsApart (std::vector<DisplayInfo>& displays)
    {
        std::map<std::string, std::vector<DisplayInfo*>> named;

        for (auto& display : displays)
            named[display.name].push_back (&display);

        for (auto& [name, twins] : named)
        {
            std::sort (twins.begin(), twins.end(), [] (const DisplayInfo* a, const DisplayInfo* b)
                       { return a->id != b->id ? a->id < b->id : a->unit < b->unit; });

            for (std::size_t n = 1; n < twins.size(); ++n)
                twins[n]->name = name + " #" + std::to_string (n + 1);
        }
    }

    int findDisplay (const std::vector<DisplayInfo>& displays, const std::string& name,
                     const std::string& id, std::string& why)
    {
        if (name.empty() && id.empty())
        {
            why = "no display chosen for it";
            return -1;
        }

        /*  BY ITS IDENTIFIER WHERE ONE DISPLAY HAS IT, and by its name among several
            (audit 2026-12-27, gpu-3): a Mac makes the identifier of a projector's
            model and serial number, and two of a model whose serial reads nought
            were both the first of them. */
        if (! id.empty())
        {
            auto only = -1;
            auto sharing = 0;

            for (std::size_t n = 0; n < displays.size(); ++n)
            {
                if (displays[n].id != id)
                    continue;

                if (displays[n].name == name)
                    return static_cast<int> (n);

                only = static_cast<int> (n);
                ++sharing;
            }

            if (sharing == 1)
                return only;
        }

        int found = -1;
        int count = 0;

        for (std::size_t n = 0; n < displays.size(); ++n)
            if (displays[n].name == name)
            {
                found = static_cast<int> (n);
                ++count;
            }

        if (count == 1)
            return found;

        why = count == 0 ? "no display called " + name + " on this machine"
                         : "two displays are called " + name + ", and neither is the one it was last on";
        return -1;
    }

    namespace
    {
        //  What two of a model are both called, before "#2" here or "(1)" on a Mac told them apart.
        std::string modelOf (const std::string& name)
        {
            auto end = name.size();

            if (end > 0 && name[end - 1] == ')')
                --end;

            const auto digits = end;

            while (end > 0 && name[end - 1] >= '0' && name[end - 1] <= '9')
                --end;

            if (end == digits || end < 2 || name[end - 2] != ' ' || name[end - 1] != (digits == name.size() ? '#' : '('))
                return name;

            return name.substr (0, end - 2);
        }
    }

    void DisplaySeats::remember (const std::string& output, const std::string& name, const std::string& unit, unsigned how)
    {
        if (output.empty() || unit.empty())
            return;

        Last last;
        last.name = name;
        last.unit = unit;
        last.told = true;
        last.dark = (how & wasDark) != 0;
        last.overDesktop = (how & wasOverDesktop) != 0;
        last.guessed = (how & wasAGuess) != 0;
        last.askedAgain = (how & wasAskedAgain) != 0;
        known[output] = std::move (last);
    }

    std::vector<DisplaySeats::Seat> DisplaySeats::seat (const std::vector<Wish>& wishes, const std::vector<DisplayInfo>& displays)
    {
        std::vector<Seat> seats (wishes.size());

        const auto at = [&displays] (const std::string& unit)
        {
            for (std::size_t n = 0; n < displays.size(); ++n)
                if (! unit.empty() && displays[n].self() == unit)
                    return static_cast<int> (n);

            return -1;
        };

        const auto named = [&displays] (const std::string& name)
        {
            return std::any_of (displays.begin(), displays.end(), [&name] (const DisplayInfo& display) { return display.name == name; });
        };

        //  Whether every name asked for among the displays of a model is there to be found.
        const auto settled = [&] (const std::string& model)
        {
            return std::all_of (wishes.begin(), wishes.end(), [&] (const Wish& wish)
                                { return wish.name.empty() || modelOf (wish.name) != model || named (wish.name); });
        };

        const auto take = [&] (Last& last, const std::string& model, int display)
        {
            last.unit = displays[static_cast<std::size_t> (display)].self();
            last.beside.erase (last.unit);
            last.told = last.dark = last.askedAgain = false;

            //  Once beside it, always another one: it may be away when this one goes.

            for (const auto& other : displays)
                if (other.self() != last.unit && modelOf (other.name) == model)
                    last.beside.insert (other.self());
        };

        /*  WHAT IS TAKEN, and the name it was asked for by: two outputs may share
            a display they both name, and nobody is put on another's. */
        std::map<std::string, std::string> held;

        const auto anothers = [&] (int display, const std::string& name)
        {
            const auto holder = held.find (displays[static_cast<std::size_t> (display)].self());
            return holder != held.end() && holder->second != name;
        };

        const auto anew = [] (const std::string& name)
        {
            Last last;
            last.name = name;
            return last;
        };

        //  And one an output may be given in place of its own: nobody's, and not the one the desktop is on.
        const auto spare = [&] (std::size_t display, const std::string& model, const std::string& name)
        {
            return modelOf (displays[display].name) == model && ! displays[display].isMain
                && ! anothers (static_cast<int> (display), name);
        };

        //  Those whose own is there, first: nobody else is given one of theirs.
        std::vector<bool> done (wishes.size(), false);

        for (std::size_t n = 0; n < wishes.size(); ++n)
        {
            const auto& wish = wishes[n];
            auto& last = known[wish.output];

            if (last.name != wish.name)
                last = anew (wish.name);

            /*  LEFT DARK AND THEN SWITCHED OFF, somebody has said to use what is
                here (proofread 2026-12-28, A9): it could not be given the projector
                that was there, its name being the one it had. Switched off while it
                was lit, it says nothing of the kind, and has its own when it is on
                again: to forget it put it on another output's projector, or over
                the desktop, once its own was unplugged (second reading, the same
                day). */
            if (! wish.on)
                last.askedAgain = last.askedAgain || last.dark;

            if (! wish.on || ! wish.id.empty())
                continue;

            const auto model = modelOf (wish.name);

            /*  But not onto the display the desktop is on, from one it is lit on: that
                name went to the desk's monitor as another unit was plugged in. */
            if (last.guessed && settled (model))
            {
                std::string why;
                const auto own = findDisplay (displays, wish.name, {}, why);

                if (own < 0 || at (last.unit) < 0 || last.overDesktop || ! displays[static_cast<std::size_t> (own)].isMain)
                    last = anew (wish.name);
            }

            const auto display = at (last.unit);

            if (display < 0)
                continue;

            /*  OVER THE DESKTOP only while nothing else has its name: found on the
                main display with its own switched off, it goes to its own. Found
                there: one the system has made the main one since, the desk's
                monitor being off, is its own and it stays. */
            if (last.overDesktop && displays[static_cast<std::size_t> (display)].isMain)
            {
                std::string why;

                if (const auto own = findDisplay (displays, wish.name, {}, why);
                    own >= 0 && own != display && ! displays[static_cast<std::size_t> (own)].isMain)
                {
                    last = anew (wish.name);
                    continue;
                }
            }

            /*  ANOTHER WAS GIVEN IT while this one was switched off, its own being gone
                and somebody having said to use this one: never one picture over
                another. It has it again when the other has its own. */
            if (anothers (display, wish.name))
            {
                seats[n].why = "the " + displays[static_cast<std::size_t> (display)].name + " has another output on it";
                done[n] = true;
                continue;
            }

            /*  STILL ITS OWN, and no more of a guess for its twin being away (A7):
                called one then, it was asked for by name when the twin was back in
                another socket - and both outputs were on that one, the projector
                nobody had touched showing the desktop. */
            seats[n].display = display;
            done[n] = true;
            held.emplace (last.unit, wish.name);
            take (last, model, display);
        }

        for (std::size_t n = 0; n < wishes.size(); ++n)
        {
            const auto& wish = wishes[n];

            if (done[n] || ! wish.on)
                continue;

            auto& last = known[wish.output];
            auto& seat = seats[n];

            //  Told which by the show, or never on one yet.
            if (! wish.id.empty() || last.unit.empty())
            {
                seat.display = findDisplay (displays, wish.name, wish.id, seat.why);

                if (seat.display < 0)
                    continue;

                const auto model = modelOf (wish.name);

                /*  NOT ONE ANOTHER OUTPUT IS ON BY ANOTHER NAME (A8): the names
                    moved when a second of the model was plugged in, and the output
                    stayed (B36), so the new one's name was the other's projector.
                    A spare of the model, or none: never one picture over another. */
                if (wish.id.empty() && anothers (seat.display, wish.name))
                {
                    auto free = -1;

                    for (std::size_t d = 0; d < displays.size() && free < 0; ++d)
                        if (spare (d, model, wish.name) && held.count (displays[d].self()) == 0)
                            free = static_cast<int> (d);

                    if (free < 0)
                    {
                        seat.why = "the " + displays[static_cast<std::size_t> (seat.display)].name + " has another output on it";
                        seat.display = -1;
                        continue;
                    }

                    seat.display = free;
                }

                held.emplace (displays[static_cast<std::size_t> (seat.display)].self(), wish.name);

                if (wish.id.empty())
                {
                    take (last, model, seat.display);
                    last.guessed = ! settled (model);
                    last.overDesktop = displays[static_cast<std::size_t> (seat.display)].isMain;
                }

                continue;
            }

            /*  ITS OWN HAS GONE. The one of its model that was not there beside it,
                by its name among several; or one that was, when asked again. */
            const auto model = modelOf (wish.name);
            std::vector<int> fresh;
            auto namesake = false;
            auto offered = false;

            //  Known by hearsay, it has to take what is here for what was beside it.
            if (std::exchange (last.told, false))
                for (const auto& display : displays)
                    if (modelOf (display.name) == model)
                        last.beside.insert (display.self());

            for (std::size_t d = 0; d < displays.size(); ++d)
            {
                if (modelOf (displays[d].name) != model)
                    continue;

                namesake = true;

                const auto free = spare (d, model, wish.name);
                offered = offered || free;

                /*  One not seen beside it before; the main display only where it was on
                    that, or a monitor of the model switched on later had the picture
                    over the desktop. */
                if ((last.beside.count (displays[d].self()) == 0 && ! anothers (static_cast<int> (d), wish.name)
                       && (! displays[d].isMain || last.overDesktop))
                      || (last.askedAgain && free))
                    fresh.push_back (static_cast<int> (d));
            }

            for (const auto d : fresh)
                if (fresh.size() == 1 || displays[static_cast<std::size_t> (d)].name == wish.name)
                    seat.display = d;

            //  Asked again, with several free and none of its name: one of them, or the sentence offers nothing.
            if (seat.display < 0 && last.askedAgain && ! fresh.empty())
                seat.display = fresh.front();

            if (seat.display >= 0)
            {
                take (last, model, seat.display);
                last.guessed = ! settled (model);
                last.overDesktop = displays[static_cast<std::size_t> (seat.display)].isMain;
                held.emplace (last.unit, wish.name);
            }
            else
            {
                last.dark = true;
                last.askedAgain = false;
                seat.why = namesake ? std::string (ownDisplayGone) + "; the " + model + " that is here is another one"
                                    : "no display called " + wish.name + " on this machine";

                //  Said only where it does something: not of another output's, nor of the one Go.dot's window is on.
                if (offered)
                    seat.why += " - to use it, switch this output off and on";
            }
        }

        for (std::size_t n = 0; n < wishes.size(); ++n)
        {
            const auto& wish = wishes[n];

            if (! wish.id.empty())
                continue;

            auto& seat = seats[n];
            const auto& last = known[wish.output];
            seat.unit = last.unit;
            seat.how = (last.dark ? wasDark : 0u) | (last.overDesktop ? wasOverDesktop : 0u) | (last.guessed ? wasAGuess : 0u)
                         | (last.askedAgain ? wasAskedAgain : 0u);

            if (seat.display < 0)
                continue;

            /*  ON ITS OWN, WHICH HAS THE OTHER'S NAME NOW: one of the model was
                plugged in, or moved to another socket, and the names went with the
                sockets. The show holds the name, so the pictures would change
                places the next time it is opened, and nobody would have been told
                (second reading, 2026-12-28). */
            if (const auto& now = displays[static_cast<std::size_t> (seat.display)].name;
                now != wish.name && named (wish.name))
                seat.why = std::string (ownDisplayRenamed) + now + " now; choose that one for it, or it goes to the " + wish.name
                             + " the next time the show is opened";

            /*  OR NOTHING HAS IT (audit 2027-01-02, C70): a Mac numbers both of a model
                once there are two, and the output went on, lit, and was dark the next
                time the show was opened. One that was alone and has another name
                with no twin in the room says nothing: the name may come back. */
            else if (now != wish.name && ! named (wish.name) && modelOf (now) == modelOf (wish.name)
                       && std::count_if (displays.begin(), displays.end(), [&now] (const DisplayInfo& display)
                                         { return modelOf (display.name) == modelOf (now); }) > 1)
                seat.why = std::string (ownDisplayRenamed) + now + " now; choose that one for it, or it is dark the next time"
                             " the show is opened";
        }

        return seats;
    }
}
