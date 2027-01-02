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
    THE DISPLAYS THIS MACHINE HAS, BY THE NAMES THE SYSTEM GIVES THEM (Phase 8a,
    namespace draft 35.2, decision VL).

    JUCE's display list says where each display is and how large, and nothing
    about which one it is. A show names an output's display the way it names a
    MIDI port's device: by the name somebody reads - EPSON PJ, DELL U2720Q -
    which travels to the next venue, and beside it the identifier this machine
    gave it, tried first. So the system is asked: on Windows the monitor's own
    name and its device path, through the display-configuration API; on macOS
    the screen's localised name and its display identifier; elsewhere, for now,
    a name made of its number and size.

    Message thread, with JUCE's GUI up - the renderer's, which is the program
    that opens them.
*/

#include <map>
#include <set>
#include <string>
#include <vector>

namespace wfg::video
{
    struct DisplayInfo
    {
        std::string name;       ///< what the system calls it, or "Display 2"
        std::string id;         ///< what this machine calls it, stable while it stays plugged in

        /*  THIS VERY ONE, where `id` may be two's: a Mac's is made of the model and
            serial number, and projectors that carry no serial share it. Empty where
            `id` says enough. */
        std::string unit {};

        const std::string& self() const noexcept { return unit.empty() ? id : unit; }

        int x = 0, y = 0, width = 0, height = 0;    ///< JUCE's logical bounds
        float refreshHz = 60.0f;
        bool isMain = false;

        /*  ITS PIXELS, as the system counts them (namespace draft §39): what a
            window covering it must be on Windows, where a display scaled
            differently from the one a window is born on gave the projector a
            window of the wrong size. Nought where the system says nothing. */
        int physicalX = 0, physicalY = 0, physicalWidth = 0, physicalHeight = 0;
    };

    std::vector<DisplayInfo> listDisplays();

    /*  TWO THAT CALL THEMSELVES THE SAME ARE TOLD APART (audit 2026-12-26, B36),
        as two projectors of one model do: the first keeps the name, the others
        are "<name> #2", "#3" - in the order of what this machine calls them,
        which is the same at every start while they stay on their sockets. One
        entry in the menu stood for both, and an output on either was on
        neither. */
    void tellTwinsApart (std::vector<DisplayInfo>& displays);

    /*  HOW FAR A PROJECTOR'S WINDOW REACHES PAST ITS DISPLAY, in pixels on each
        side (§39, the author's report of 2026-10-08: "a lot of window
        flickering", both screens going black). An OpenGL window covering a
        display EXACTLY is taken by the graphics driver for a full-screen
        program, and each time something passes over it or it is moved the
        driver switches the display's mode - on a laptop with two graphics
        chips every screen goes black for a moment. A window one pixel larger
        is an ordinary window. So it reaches one pixel past an edge no other
        display touches - below, then right, above, left - and the renderer
        draws the picture on the display's own pixels inside it. */
    struct Overhang
    {
        int left = 0, top = 0, right = 0, bottom = 0;
    };

    /*  The edge for `display` among `all` (itself included), by their pixels;
        below when every edge touches another display. Nothing when its pixels
        are not known. */
    Overhang overhangAmong (const DisplayInfo& display, const std::vector<DisplayInfo>& all);

    /*  What a projector's window on `display` is given here: the above on
        Windows, where the window is put on the pixels; nothing elsewhere. */
    Overhang windowOverhang (const DisplayInfo& display, const std::vector<DisplayInfo>& all);

    /*  A WINDOW MADE TO COVER ITS DISPLAY, IN THE DISPLAY'S OWN PIXELS
        (namespace draft §39, the author's niggle of 2026-10-07: "on an
        external screen with a scaling the video output window doesn't always
        match the display size"). On Windows a window is born on the main
        display and sized with that display's scale, then moved, and the size
        it ends with depended on how the move's change of scale was handled.
        So the window is put straight on the display's pixel rectangle, grown
        by `overhang`, and asked again each second; true when it had to be
        moved. Elsewhere - and with no pixels known - it does nothing and
        answers false. */
    bool coverDisplay (void* nativeWindow, const DisplayInfo& display, const Overhang& overhang);

    /*  WHICH DISPLAY AN OUTPUT MEANS: its identifier first, then its name - the
        port's rule (§15). -1 with a reason when there is none, or when the name
        fits two and no identifier settles it: ambiguity is said, never
        guessed. */
    int findDisplay (const std::vector<DisplayInfo>& displays, const std::string& name,
                     const std::string& id, std::string& why);

    /*  How the reason begins when an output is kept dark because its own display has
        gone and the one its name points to now is another: published as the output's
        `problem`, and what tells the window that the name is no guide to it. */
    inline constexpr const char* ownDisplayGone = "its display is gone";

    /*  And one that is lit, on its own display, when another has taken that one's
        name: what follows is the name it has now, up to " now;". */
    inline constexpr const char* ownDisplayRenamed = "it is on the ";

    /*  WHICH DISPLAY EACH OUTPUT IS ON, from one look to the next (audit
        2026-12-26, B36, and 2026-12-27, gpu-2; the author, the same day: an
        output whose projector is gone "stays dark and says so").

        An output stays with the display it was on, whatever that one is called
        now. When it has gone, the name is no guide: of two projectors of a model
        the one left takes the plain name, and an output opened on it, over the
        other's picture - or over the window and its GO button. So none that was
        there BESIDE its own is ever taken for it. One that was not is: the same
        projector on another socket, or one plugged in to replace it.

        And one found while another output's twin was missing was a guess: once
        every name the outputs ask for is there, the names say which is which. */
    class DisplaySeats
    {
    public:
        struct Wish
        {
            std::string output;
            std::string name;       ///< the display the show asks for
            std::string id;         ///< and by what this machine calls it, when the show says so
            bool on = true;         ///< off, its name still counts among those asked for
        };

        struct Seat
        {
            int display = -1;
            std::string why;        ///< for a person, when there is none; or that its display has another name now
            std::string unit;       ///< its own, by `DisplayInfo::self`, there or away: what `remember` is told
            unsigned how = 0;       ///< and how it has it, of the words below
        };

        /*  HOW AN OUTPUT HAS ITS DISPLAY, told to the next of these with its name
            (audit 2027-01-02, C36): kept dark, its own being gone; over the desktop;
            a guess; and switched off since it was dark, which is somebody saying to
            use the one that is here. */
        static constexpr unsigned wasDark = 1, wasOverDesktop = 2, wasAGuess = 4, wasAskedAgain = 8;

        //  One for each wish, in their order.
        std::vector<Seat> seat (const std::vector<Wish>& wishes, const std::vector<DisplayInfo>& displays);

        /*  WHAT ANOTHER OF THESE KNEW, before the first `seat`: a renderer started
            again in the middle of a show goes on where the one before it was. */
        void remember (const std::string& output, const std::string& name, const std::string& unit, unsigned how = 0);

    private:
        struct Last
        {
            std::string name;               ///< what was asked for
            std::string unit;               ///< the display it got, by `DisplayInfo::self`
            std::set<std::string> beside;   ///< and the others of its model ever there with it
            bool guessed = false;
            bool told = false;              ///< by `remember`: what was beside it is not known yet
            bool overDesktop = false;       ///< it was the main display when it was found
            bool dark = false;              ///< its own was gone at the last look
            bool askedAgain = false;        ///< and it was switched off since: on again, any that is free will do
        };

        std::map<std::string, Last> known;  ///< by output
    };
}
