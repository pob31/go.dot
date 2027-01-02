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
#include <wfg/engine/import/AlsImport.h>

#include <wfg/engine/cue/FadeShape.h>
#include <wfg/engine/cue/RangeEnd.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/document/Sequence.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/osc/OscValue.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::import::als
{
    namespace
    {
        //======================================================================
        //  Numbers and words as the document spells them.

        using import::number;

        std::string laneText (const std::vector<CurvePoint>& points)
        {
            std::string out;
            double last = -1.0;

            for (const auto& point : points)
            {
                const auto seconds = std::round (std::max (0.0, point.seconds) * 1.0e4) / 1.0e4;

                if (seconds <= last)
                    continue;

                last = seconds;
                out += (out.empty() ? "" : " ") + osc::formatDouble (seconds) + " "
                         + number (std::clamp (point.db, -120.0, 12.0), 2);
            }

            return out;
        }

        /*  THE SET'S IDENTIFIERS (QQ): the shared line of them, salted for Live. */
        struct Identities : import::Identities
        {
            Identities() : import::Identities ("wfg-als:") {}
        };

        //======================================================================
        //  LIVE'S DYNAMICS ONTO THE CUE'S STAGE (namespace draft §141, BIC).

        struct DynFit
        {
            doc::ShowDocument::Attributes rows;
            std::vector<std::pair<Note::Kind, std::string>> said;
        };

        /*  THE NUMBERS AS LIVE SAVES THEM, read from the author's set
            (2026-11-22, Live 12.4.16): a Compressor's and a Gate's threshold as
            a linear amplitude, 1 for 0 dB; their times in milliseconds; the
            Compressor's model 0 peak, 1 RMS, 2 expand; the Glue Compressor's
            attack, ratio and release as the index of a step on its knob; a
            Gate's floor in dB as `Gain`. A sidechain filter at mode 5 is the
            high-pass (the icon on Live's own screen). Each kept inside the
            stage's range, and said where it was not. */
        DynFit fitDyn (const DynOut& dyn)
        {
            DynFit fit;

            const auto value = [] (const Device& device, const char* path, double fallback)
            {
                const auto found = device.values.find (path);
                return found != device.values.end() ? found->second : fallback;
            };

            const auto amplitudeDb = [] (double amplitude)
            {
                return amplitude > 1.0e-6 ? 20.0 * std::log10 (amplitude) : -120.0;
            };

            const auto put = [&fit] (const char* row, const char* words, double wanted, double low, double high,
                                     const char* unit, int decimals)
            {
                const auto kept = std::clamp (wanted, low, high);

                if (std::abs (kept - wanted) > 1.0e-6)
                    fit.said.push_back ({ Note::Kind::approximated,
                                          std::string (words) + " of " + number (wanted, decimals) + unit
                                          + " is past the stage's reach: " + number (kept, decimals) + unit });

                fit.rows.push_back ({ row, number (kept, decimals) });
            };

            /*  THE KEY'S FILTER, Live's on the sidechain: a high-pass is the
                stage's own; another shape is said and left. */
            const auto keyFilter = [&] (const Device& device, const char* on, const char* mode, const char* frequency)
            {
                if (value (device, on, 0.0) < 0.5)
                    return;

                if (static_cast<int> (std::lround (value (device, mode, 5.0))) == 5)
                    put ("dynKeyLowCut", "its sidechain's high-pass", value (device, frequency, 20.0), 20.0, 2000.0, " Hz", 1);
                else
                    fit.said.push_back ({ Note::Kind::approximated, "its sidechain filter is not a high-pass, which the "
                                                                    "stage's key filter is: not carried" });
            };

            auto compressorOn = false;

            if (const auto* comp = dyn.compressor)
            {
                if (comp->kind == "Compressor2")
                {
                    const auto model = static_cast<int> (std::lround (value (*comp, "Model", 0.0)));

                    if (model == 2)
                    {
                        fit.said.push_back ({ Note::Kind::dropped, "its Compressor is in Expand mode, which the stage's "
                                                                   "compressor is not: not carried" });
                    }
                    else
                    {
                        compressorOn = true;
                        fit.rows.push_back ({ "dynDetector", model == 1 ? "rms" : "peak" });
                        put ("dynThreshold", "its Compressor's threshold", amplitudeDb (value (*comp, "Threshold", 1.0)),
                             -60.0, 0.0, " dB", 2);
                        put ("dynRatio", "its ratio", value (*comp, "Ratio", 4.0), 1.0, 100.0, ":1", 2);
                        put ("dynAttack", "its attack", value (*comp, "Attack", 10.0), 0.05, 200.0, " ms", 2);
                        put ("dynRelease", "its release", value (*comp, "Release", 150.0), 5.0, 2000.0, " ms", 1);
                        put ("dynKnee", "its knee", value (*comp, "Knee", 6.0), 0.0, 24.0, " dB", 2);
                        put ("dynMakeup", "its output gain", value (*comp, "Gain", 0.0), -24.0, 24.0, " dB", 2);

                        if (value (*comp, "AutoReleaseControlOnOff", 0.0) > 0.5)
                            fit.said.push_back ({ Note::Kind::approximated, "its Compressor's release is automatic in "
                                                                            "Live: the stage's is the time it showed" });

                        if (value (*comp, "GainCompensation", 0.0) > 0.5)
                            fit.said.push_back ({ Note::Kind::approximated, "its Compressor makes up its own gain in "
                                                                            "Live: the stage's make-up is left at its "
                                                                            "output gain" });

                        if (value (*comp, "LookAhead", 0.0) > 0.5)
                            fit.said.push_back ({ Note::Kind::approximated, "its Compressor looks ahead, which the "
                                                                            "stage does not" });

                        keyFilter (*comp, "SideChainEq_On", "SideChainEq_Mode", "SideChainEq_Freq");
                    }
                }
                else    // GlueCompressor
                {
                    static constexpr double attacks[] = { 0.01, 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 };
                    static constexpr double ratios[] = { 2.0, 4.0, 10.0 };
                    static constexpr double releases[] = { 100.0, 200.0, 400.0, 600.0, 800.0, 1200.0 };

                    const auto step = [&] (const char* path, int count, int fallback)
                    {
                        return std::clamp (static_cast<int> (std::lround (value (*comp, path, fallback))), 0, count - 1);
                    };

                    compressorOn = true;
                    fit.rows.push_back ({ "dynDetector", "peak" });
                    put ("dynThreshold", "its Glue Compressor's threshold", value (*comp, "Threshold", 0.0), -60.0, 0.0,
                         " dB", 2);
                    put ("dynRatio", "its ratio", ratios[step ("Ratio", 3, 1)], 1.0, 100.0, ":1", 2);
                    put ("dynAttack", "its attack", attacks[step ("Attack", 7, 3)], 0.05, 200.0, " ms", 2);

                    if (const auto release = static_cast<int> (std::lround (value (*comp, "Release", 3.0))); release >= 6)
                    {
                        put ("dynRelease", "its release", 400.0, 5.0, 2000.0, " ms", 1);
                        fit.said.push_back ({ Note::Kind::approximated, "its Glue Compressor's release is automatic: "
                                                                        "the stage's is 400 ms" });
                    }
                    else
                    {
                        put ("dynRelease", "its release", releases[std::max (release, 0)], 5.0, 2000.0, " ms", 1);
                    }

                    put ("dynMakeup", "its make-up", value (*comp, "Makeup", 0.0), -24.0, 24.0, " dB", 2);

                    if (value (*comp, "Range", 70.0) < 69.5)
                        fit.said.push_back ({ Note::Kind::approximated, "its Glue Compressor takes off "
                                                                        + number (value (*comp, "Range", 70.0), 1)
                                                                        + " dB at most, where the stage has no such limit" });

                    if (value (*comp, "PeakClipIn", 0.0) > 0.5)
                        fit.said.push_back ({ Note::Kind::dropped, "its Glue Compressor's soft clip is not carried" });

                    keyFilter (*comp, "SideChainEq/On", "SideChainEq/Mode", "SideChainEq/Freq");
                }

                if (value (*comp, "DryWet", 1.0) < 0.995)
                    fit.said.push_back ({ Note::Kind::approximated, "its compressor is mixed at "
                                                                    + number (value (*comp, "DryWet", 1.0) * 100.0, 0)
                                                                    + " % in Live; the stage is the whole of it" });
            }

            auto gateOn = false;

            if (const auto* gate = dyn.gate)
            {
                if (value (*gate, "FlipMode", 0.0) > 0.5)
                {
                    fit.said.push_back ({ Note::Kind::dropped, "its Gate is flipped - open while the key is quiet - "
                                                               "which the stage's gate is not: not carried" });
                }
                else
                {
                    gateOn = true;
                    put ("dynGateThreshold", "its Gate's threshold", amplitudeDb (value (*gate, "Threshold", 0.0)), -90.0,
                         0.0, " dB", 2);
                    put ("dynGateRange", "its floor", value (*gate, "Gain", -40.0), -80.0, 0.0, " dB", 2);
                    put ("dynGateAttack", "its attack", value (*gate, "Attack", 1.0), 0.05, 200.0, " ms", 2);
                    put ("dynGateHold", "its hold", value (*gate, "Hold", 50.0), 0.0, 500.0, " ms", 1);
                    put ("dynGateRelease", "its release", value (*gate, "Release", 150.0), 5.0, 2000.0, " ms", 1);

                    if (value (*gate, "Return", 0.0) > 0.05)
                        fit.said.push_back ({ Note::Kind::approximated, "its Gate shuts "
                                                                        + number (value (*gate, "Return", 0.0), 1)
                                                                        + " dB under where it opens; the stage's opens "
                                                                          "and shuts at one threshold" });

                    if (value (*gate, "LookAhead", 0.0) > 0.5)
                        fit.said.push_back ({ Note::Kind::approximated, "its Gate looks ahead, which the stage does not" });

                    if (dyn.compressor == nullptr)
                        keyFilter (*gate, "SideChainEq/On", "SideChainEq/Mode", "SideChainEq/Freq");
                }
            }

            if (compressorOn || gateOn)
            {
                fit.rows.push_back ({ "dynOn", "true" });
                fit.rows.push_back ({ "dynCompOn", compressorOn ? "true" : "false" });
                fit.rows.push_back ({ "dynGateOn", gateOn ? "true" : "false" });
                fit.said.push_back ({ Note::Kind::info, std::string ("its ")
                                                        + (compressorOn && gateOn ? "compressor and gate are"
                                                           : compressorOn ? "compressor is" : "gate is")
                                                        + " the cue's own Dynamics (namespace draft §141, BIC)" });
            }

            return fit;
        }

        /*  A LIVE DEVICE'S CURVE ONTO THE ROW IT BECAME (namespace draft 154,
            BLL-BLN): the cue's EQ or dynamics row an EQ Eight band's frequency,
            gain or Q, a Compressor's, Glue Compressor's or Gate's number turned
            into, and that number in the row's own units - an amplitude made
            decibels, a Glue Compressor's knob step its value. Empty where the
            row has no such number (a cut's gain, a sidechain's filter): the
            caller says so. */
        struct CurveRow
        {
            std::string row;
            double (*convert) (double) = nullptr;
        };

        double asIs (double value) { return value; }
        double amplitudeToDb (double value) { return value > 1.0e-6 ? 20.0 * std::log10 (value) : -120.0; }

        double glueRatio (double step)
        {
            static constexpr double ratios[] = { 2.0, 4.0, 10.0 };
            return ratios[std::clamp (static_cast<int> (std::lround (step)), 0, 2)];
        }

        double glueAttack (double step)
        {
            static constexpr double attacks[] = { 0.01, 0.1, 0.3, 1.0, 3.0, 10.0, 30.0 };
            return attacks[std::clamp (static_cast<int> (std::lround (step)), 0, 6)];
        }

        double glueRelease (double step)
        {
            static constexpr double releases[] = { 100.0, 200.0, 400.0, 600.0, 800.0, 1200.0, 400.0 };
            return releases[std::clamp (static_cast<int> (std::lround (step)), 0, 6)];
        }

        CurveRow curveRowOf (const Sound& sound, const std::map<int, std::string>* bandRow, const Sound::DeviceCurve& curve)
        {
            const auto& path = curve.path;
            const auto leaf = path.substr (path.find_last_of ('/') + 1);

            if (! sound.eqs.empty() && curve.device == sound.eqs.front() && curve.device->kind == "Eq8")
            {
                if (bandRow == nullptr || path.rfind ("Bands.", 0) != 0)
                    return {};

                const auto band = static_cast<int> (osc::parseDouble (path.substr (6, 1)).value_or (-1.0));
                const auto stem = bandRow->find (band);

                if (stem == bandRow->end())
                    return {};

                //  A cut has a frequency and nothing else.
                if (stem->second == "eqHpf" || stem->second == "eqLpf")
                    return leaf == "Freq" ? CurveRow { stem->second + "Freq", asIs } : CurveRow {};

                if (leaf == "Freq" || leaf == "Gain" || leaf == "Q")
                    return { stem->second + leaf, asIs };

                return {};
            }

            if (curve.device == sound.dyn.compressor && curve.device->kind == "Compressor2")
            {
                if (path == "Threshold") return { "dynThreshold", amplitudeToDb };
                if (path == "Ratio")     return { "dynRatio", asIs };
                if (path == "Attack")    return { "dynAttack", asIs };
                if (path == "Release")   return { "dynRelease", asIs };
                if (path == "Knee")      return { "dynKnee", asIs };
                if (path == "Gain")      return { "dynMakeup", asIs };
                return {};
            }

            if (curve.device == sound.dyn.compressor)     // a Glue Compressor
            {
                if (path == "Threshold") return { "dynThreshold", asIs };
                if (path == "Makeup")    return { "dynMakeup", asIs };
                if (path == "Ratio")     return { "dynRatio", glueRatio };
                if (path == "Attack")    return { "dynAttack", glueAttack };
                if (path == "Release")   return { "dynRelease", glueRelease };
                return {};
            }

            if (curve.device == sound.dyn.gate)
            {
                if (path == "Threshold") return { "dynGateThreshold", amplitudeToDb };
                if (path == "Gain")      return { "dynGateRange", asIs };
                if (path == "Attack")    return { "dynGateAttack", asIs };
                if (path == "Hold")      return { "dynGateHold", asIs };
                if (path == "Release")   return { "dynGateRelease", asIs };
                return {};
            }

            return {};
        }

        /*  A ROW'S LANE AS TEXT (154): its values in its own range - not the
            level lanes' -120..12 `laneText` keeps to - a hundredth apart. */
        std::string paramLaneText (const std::string& row, const std::vector<CurvePoint>& points, double (*convert) (double))
        {
            const auto* attribute = doc::Schema::instance().attribute ("Media", row);
            const auto low = attribute != nullptr && attribute->row->hasMin ? attribute->row->minimum : -1.0e9;
            const auto high = attribute != nullptr && attribute->row->hasMax ? attribute->row->maximum : 1.0e9;
            std::string out;
            double last = -1.0;

            for (const auto& point : points)
            {
                const auto seconds = std::round (std::max (0.0, point.seconds) * 1.0e4) / 1.0e4;

                if (seconds <= last)
                    continue;

                last = seconds;
                out += (out.empty() ? "" : " ") + osc::formatDouble (seconds) + " "
                         + number (std::clamp (convert (point.db), low, high), 3);
            }

            return out;
        }

        //  EQ EIGHT ONTO THE CUE'S EQ (QL).

        struct EqFit
        {
            doc::ShowDocument::Attributes rows;
            std::map<int, std::string> bandRow;   ///< Live's band to the cue's row stem: "eqB2", "eqHpf"
            const Device* device = nullptr;
            std::vector<std::string> unfit;
        };

        EqFit fitEq (const Device& eq)
        {
            EqFit fit;
            fit.device = &eq;

            if (! eq.on)
                return fit;

            std::set<int> used;

            const auto clampTo = [] (double value, double low, double high) { return std::clamp (value, low, high); };

            const auto band = [&] (int liveBand, int ours, const char* shape, const EqBand& from)
            {
                const auto stem = "eqB" + std::to_string (ours);
                used.insert (ours);
                fit.bandRow[liveBand] = stem;
                fit.rows.push_back ({ stem + "On", "true" });

                if (shape != nullptr)
                    fit.rows.push_back ({ stem + "Shape", shape });

                fit.rows.push_back ({ stem + "Freq", number (clampTo (from.frequency, 20.0, 20000.0), 2) });
                fit.rows.push_back ({ stem + "Gain", number (clampTo (from.gain, -24.0, 24.0), 2) });
                fit.rows.push_back ({ stem + "Q", number (clampTo (from.q, 0.1, 10.0), 3) });
            };

            for (std::size_t at = 0; at < eq.bands.size(); ++at)
            {
                const auto& one = eq.bands[at];
                const auto liveBand = static_cast<int> (at);

                if (! one.on)
                    continue;

                switch (one.mode)
                {
                    case 0:
                    case 1:
                        fit.rows.push_back ({ "eqHpf", "true" });
                        fit.rows.push_back ({ "eqHpfFreq", number (clampTo (one.frequency, 20.0, 2000.0), 2) });
                        fit.bandRow[liveBand] = "eqHpf";

                        if (one.mode == 0)
                            fit.unfit.push_back ("a 48 dB low cut, made Go.dot's 12 dB high-pass");
                        break;

                    case 6:
                    case 7:
                        fit.rows.push_back ({ "eqLpf", "true" });
                        fit.rows.push_back ({ "eqLpfFreq", number (clampTo (one.frequency, 1000.0, 20000.0), 2) });
                        fit.bandRow[liveBand] = "eqLpf";

                        if (one.mode == 7)
                            fit.unfit.push_back ("a 48 dB high cut, made Go.dot's 12 dB low-pass");
                        break;

                    case 2:
                        if (used.count (1) == 0)
                            band (liveBand, 1, "lowShelf", one);
                        else
                            fit.unfit.push_back ("a second low shelf");
                        break;

                    case 5:
                        if (used.count (4) == 0)
                            band (liveBand, 4, "highShelf", one);
                        else
                            fit.unfit.push_back ("a second high shelf");
                        break;

                    case 3:
                    {
                        bool placed = false;

                        for (const auto ours : { 2, 3, 1, 4 })
                            if (used.count (ours) == 0)
                            {
                                band (liveBand, ours, (ours == 1 || ours == 4) ? "peak" : nullptr, one);
                                placed = true;
                                break;
                            }

                        if (! placed)
                            fit.unfit.push_back ("a fifth bell");
                        break;
                    }

                    default:
                        fit.unfit.push_back ("a notch");
                        break;
                }
            }

            return fit;
        }

        //======================================================================
        //  The media plan: each sound's file on this disk and in the bundle.

        using import::channelsOf;

        //======================================================================
        //  The report (QV).

        std::string sceneWord (const LiveSet& set, int scene)
        {
            if (scene < 0 || static_cast<std::size_t> (scene) >= set.scenes.size())
                return "the set";

            const auto& named = set.scenes[static_cast<std::size_t> (scene)].name;
            return "scene " + std::to_string (scene + 1) + (named.empty() ? std::string {} : " \"" + named + "\"");
        }

        std::string reportText (const juce::File& setFile, const LiveSet& set, const Walk& walked,
                                const std::vector<Note>& notes, const ImportOutcome& outcome)
        {
            std::ostringstream out;

            out << "# Import report: " << setFile.getFileNameWithoutExtension().toStdString() << "\n\n";
            out << "Imported by Go.dot from `" << setFile.getFileName().toStdString() << "` (" << set.creator
                << "), " << juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M").toStdString() << ".\n\n";
            out << "The import never hides an approximation: everything below came over changed, did not come "
                   "over, or is a fact to know before the show is run (namespace draft §29, QV). The laws used to "
                   "turn Live's curves into Go.dot's are the provisional ones until a probe set has measured "
                   "them (QU).\n\n";

            out << "## What came over\n\n";
            out << "- " << outcome.gos << " GO(s), " << outcome.sounds << " sound(s)"
                << (outcome.lives > 0 ? ", " + std::to_string (outcome.lives) + " live input(s) as mic cues (namespace draft §121, BDU)"
                                      : std::string())
                << ".\n";

            int fades = 0, speedFades = 0, stops = 0, lanes = 0, sendLanes = 0, midi = 0, noteCues = 0;

            for (const auto& step : walked.steps)
            {
                for (const auto& fade : step.fades)
                    (fade.rate.has_value() ? speedFades : fades) += 1;

                stops += static_cast<int> (step.stops.size());

                for (const auto& sent : step.midi)
                    (sent.type == "controlChange" ? midi : noteCues) += 1;

                for (const auto& sound : step.sounds)
                {
                    lanes += sound.levelLane.empty() ? 0 : 1;

                    for (const auto& send : sound.sends)
                        sendLanes += send.lane.empty() ? 0 : 1;
                }
            }

            out << "- " << fades << " fade(s) from carrier and MIDI clips, " << speedFades
                << " speed fade(s) at tempo changes, " << stops << " stop(s), " << midi
                << " MIDI cue(s) for controllers the set maps nowhere"
                << (noteCues > 0 ? ", " + std::to_string (noteCues) + " for notes, on and off" : std::string()) << ".\n";
            out << "- " << lanes << " level lane(s), " << sendLanes << " send lane(s).\n\n";

            out << "| GO | Scene | Sounds | Fades | Stops |\n|---|---|---|---|---|\n";

            for (const auto& step : walked.steps)
            {
                std::string sounds;

                for (const auto& sound : step.sounds)
                    sounds += (sounds.empty() ? "" : ", ") + sound.name;

                out << "| " << step.number << " | " << (step.name.empty() ? "(unnamed)" : step.name) << " | "
                    << sounds << " | " << step.fades.size() << " | " << step.stops.size() << " |\n";
            }

            out << "\n## The mixes\n\n";

            std::set<std::string> sentTo;

            for (const auto& step : walked.steps)
                for (const auto& sound : step.sounds)
                {
                    for (const auto& send : sound.sends)
                        sentTo.insert (send.mix);

                    if (! sound.directOut.empty())
                        sentTo.insert (sound.directOut);
                }

            for (const auto& mix : walked.mixes)
            {
                if ((mix.pair < 0 && ! mix.aux) || sentTo.count (mix.key) == 0)
                    continue;

                std::string into;

                for (const auto& send : mix.sends)
                    if (const auto owner = std::find_if (walked.mixes.begin(), walked.mixes.end(),
                                                         [&send] (const Mix& one) { return one.key == send.mix; });
                          owner != walked.mixes.end())
                        into += (into.empty() ? ", sent into \"" : "\", \"") + owner->name;

                out << "- **" << mix.name << "**: " << (mix.pair < 0 ? std::string ("no output of its own")
                                                     : mix.mono ? "output " + std::to_string (mix.pair + 1)
                                                                 : "outputs " + std::to_string (2 * mix.pair + 1) + "/"
                                                                     + std::to_string (2 * mix.pair + 2))
                    << (mix.direct ? " - **a direct out**: a track's own output, named on its cues (namespace draft §121)"
                        : mix.aux ? " - **an aux**: a rack channel of its own, its sends heard (namespace draft §93)" + into
                                      + (into.empty() ? "" : "\"")
                                  : "")
                    << "\n";
            }

            out << "\n## The hands\n\nWhat a controller moved in Live, and what in Go.dot does the same. Nothing about "
                   "the controller is written into the show (PRD §4.9).\n\n";
            out << "| Control | In Live | In Go.dot |\n|---|---|---|\n";

            for (const auto& hand : walked.hands)
                out << "| " << hand.control << " | " << hand.moved << " | " << hand.goDot << " |\n";

            if (! walked.clipFed.empty())
            {
                out << "\n## Moved by the set's own MIDI clips\n\nControls the set's MIDI clips send over a port Live reads "
                       "back, mapped to its own faders and switches: driven by the set, not by a hand, so no DCA is made for "
                       "them (namespace draft §121, BDX, BDY).\n\n";
                out << "| Control | In Live | In Go.dot |\n|---|---|---|\n";

                for (const auto& hand : walked.clipFed)
                    out << "| " << hand.control << " | " << hand.moved << " | " << hand.goDot << " |\n";
            }

            for (const auto kind : { Note::Kind::approximated, Note::Kind::dropped, Note::Kind::info })
            {
                std::vector<const Note*> these;

                for (const auto& note : notes)
                    if (note.kind == kind && ! note.quiet && ! (kind == Note::Kind::info && note.scene < 0 && note.track.empty()))
                        these.push_back (&note);

                if (these.empty())
                    continue;

                out << "\n## " << (kind == Note::Kind::approximated ? "Approximated"
                                   : kind == Note::Kind::dropped     ? "Not imported"
                                                                     : "To know") << "\n\n";

                for (const auto* note : these)
                    out << "- " << sceneWord (set, note->scene) << (note->track.empty() ? "" : ", track \"" + note->track + "\"")
                        << ": " << note->text << "\n";
            }

            if (! outcome.missingMedia.empty())
            {
                out << "\n## Sounds not found\n\nEach keeps its cue, naming the file; put the file in the show's "
                       "`media/` and it plays.\n\n";

                for (const auto& missing : outcome.missingMedia)
                    out << "- `" << missing << "`\n";
            }

            return out.str();
        }
    }

    //==========================================================================
    std::string idFor (const std::string& key)
    {
        return import::idFor ("wfg-als:", key);
    }

    std::set<int> defaultScenes (const LiveSet& set)
    {
        std::set<int> out;

        for (std::size_t at = 0; at < set.scenes.size(); ++at)
            if (! set.scenes[at].name.empty() && sceneDoesSomething (set, static_cast<int> (at)))
                out.insert (static_cast<int> (at));

        return out;
    }

    std::optional<std::set<int>> parseScenes (const std::string& text)
    {
        return import::numberRanges (text);
    }

    juce::File findMedia (const FileReference& reference, const juce::File& setFolder, const std::vector<FolderIndex>& also)
    {
        const auto found = import::findFile ({ reference.relativePath, reference.absolutePath, reference.name, reference.size },
                                             { setFolder });

        if (found != juce::File() || also.empty() || reference.name.empty())
            return found;

        return findInFolders (also, reference.name, reference.relativePath, reference.size);
    }

    MediaScan scanMedia (const LiveSet& set, const juce::File& setFolder, const std::vector<FolderIndex>& also)
    {
        MediaScan scan;
        std::set<std::string> seen;

        for (const auto& track : set.tracks)
        {
            for (const auto& slot : track.slots)
            {
                if (! slot.clip.has_value() || slot.clip->midi || slot.clip->file.name.empty())
                    continue;

                const auto& file = slot.clip->file;

                if (! seen.insert (file.relativePath.empty() ? file.name : file.relativePath).second)
                    continue;

                ++scan.total;

                if (findMedia (file, setFolder, also) == juce::File())
                    scan.missing.push_back (file.name);
            }
        }

        return scan;
    }

    //==========================================================================
    std::vector<std::uint8_t> presetBytesOf (const PluginInfo& info)
    {
        if (info.state.empty())
            return {};

        /*  AN AU's class info is a property list, which JUCE's AU loader takes
            as it is. */
        if (info.format == "AudioUnit")
            return info.state;

        if (info.format != "VST3")
            return {};

        /*  A VST3's two states in the form JUCE's own saves them in - XML with
            each state in JUCE's base64, behind JUCE's binary header - which the
            loader's setStateInformation reads back. A .vstpreset would need the
            class id spelt the way the SDK spells it, which Live's four numbers
            do not settle. */
        juce::XmlElement xml ("VST3PluginState");

        juce::MemoryBlock component (info.state.data(), info.state.size());
        xml.createNewChildElement ("IComponent")->addTextElement (component.toBase64Encoding());

        if (! info.controllerState.empty())
        {
            juce::MemoryBlock controller (info.controllerState.data(), info.controllerState.size());
            xml.createNewChildElement ("IEditController")->addTextElement (controller.toBase64Encoding());
        }

        //  copyXmlToBinary's shape: its magic, the text's length with its nought, the text, a nought.
        const auto text = xml.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()).toStdString();
        std::vector<std::uint8_t> out;

        const auto little = [&out] (std::uint32_t value)
        {
            for (int shift = 0; shift < 32; shift += 8)
                out.push_back (static_cast<std::uint8_t> ((value >> shift) & 0xffu));
        };

        little (0x21324356u);
        little (static_cast<std::uint32_t> (text.size() + 1));
        out.insert (out.end(), text.begin(), text.end());
        out.push_back (0);
        return out;
    }

    void markNotedCues (doc::ShowDocument& document, const BuiltShow& built, const std::vector<Note>& notes)
    {
        std::vector<std::pair<std::string, const Note*>> lines;

        for (const auto& note : notes)
        {
            if (note.scene < 0)
                continue;

            if (const auto cue = built.cueOfTrack.find ({ note.scene, note.track });
                  ! note.track.empty() && cue != built.cueOfTrack.end())
                lines.push_back ({ cue->second, &note });
            else if (const auto go = built.cueOfScene.find (note.scene); go != built.cueOfScene.end())
                lines.push_back ({ go->second, &note });
        }

        import::markCues (document, lines);
    }

    BuiltShow build (const LiveSet& set, const Walk& walked, const std::string& listName,
                     const std::map<std::string, std::pair<std::string, int>>& media,
                     doc::ShowDocument& document,
                     const std::vector<plugin::KnownPlugin>& knownPlugins)
    {
        BuiltShow built;
        Identities ids;

        const auto said = [&built] (Note::Kind kind, int scene, const std::string& track, const std::string& text)
        {
            built.notes.push_back ({ kind, scene, track, text });
        };

        const auto write = [&] (const std::string& address, const std::string& text, int scene)
        {
            const auto written = document.setAttribute (address, text);

            if (! written.ok)
                said (Note::Kind::dropped, scene, {}, address + " could not be written (" + written.reason + "): "
                                                      + text.substr (0, 80));

            return written.ok;
        };

        //  --- The list --------------------------------------------------------
        const auto listId = ids.of ("list");
        document.createList (listName, listId);

        //  --- The voices: as many as ever sound at once, with room -------------
        {
            std::set<std::string> sounding;
            std::size_t peak = 0;

            for (const auto& step : walked.steps)
            {
                for (const auto& stop : step.stops)
                    sounding.erase (stop.target);

                for (const auto& sound : step.sounds)
                    sounding.insert (sound.key);

                peak = std::max (peak, sounding.size());
            }

            /*  TWO CHANNELS A VOICE, whatever the files: a file wider than two
                is mixed down at the head of its voice (namespace draft 156,
                below), and a voice made wider would ask every plugin of the show
                for as many channels. */
            write ("/godot/audio/tracks", std::to_string (std::max<std::size_t> (32, peak + 8)), -1);
        }

        //  --- The mixes, in the order of their pairs (QK) -----------------------
        std::set<std::string> sentTo;

        for (const auto& step : walked.steps)
        {
            for (const auto& sound : step.sounds)
            {
                for (const auto& send : sound.sends)
                    sentTo.insert (send.mix);

                if (! sound.directOut.empty())
                    sentTo.insert (sound.directOut);
            }

            //  And what only a fade brings a sound into (proofread 2026-12-28): the cue that did it moved nothing.
            for (const auto& fade : step.fades)
                for (const auto& [mix, db] : fade.sends)
                    if (db > -119.0)
                        sentTo.insert (mix);
        }

        /*  AND WHAT AN AUX SENDS INTO, for every aux something reaches - round
            again until nothing new is reached (§93). */
        for (auto grew = true; grew;)
        {
            grew = false;

            for (const auto& mix : walked.mixes)
                if (mix.aux && sentTo.count (mix.key) != 0)
                    for (const auto& send : mix.sends)
                        grew = sentTo.insert (send.mix).second || grew;
        }

        std::vector<const Mix*> mixes;

        for (const auto& mix : walked.mixes)
            if ((mix.pair >= 0 || mix.aux) && sentTo.count (mix.key) != 0)
                mixes.push_back (&mix);

        //  By their first channel of the interface: a mono one's is its channel, a pair's twice its number.
        const auto firstChannel = [] (const Mix* mix) { return mix->pair < 0 ? -1 : mix->mono ? mix->pair : 2 * mix->pair; };

        std::stable_sort (mixes.begin(), mixes.end(), [&firstChannel] (const Mix* a, const Mix* b)
        {
            return firstChannel (a) < firstChannel (b);
        });

        std::map<std::string, std::string> busOf;
        std::vector<std::string> patch;

        /*  WHERE A MIX OR AN AUX'S OUTPUT LANDS: the channels Live patched it
            to - one bus a channel, the walk having shared them out (§121, BDT). */
        const auto patchPair = [&] (const Mix& mix)
        {
            if (mix.mono)
            {
                patch.push_back (std::to_string (mix.pair));
                return;
            }

            patch.push_back (std::to_string (2 * mix.pair));
            patch.push_back (std::to_string (2 * mix.pair + 1));
        };

        std::vector<std::pair<const Mix*, std::string>> auxes;

        for (const auto* mix : mixes)
        {
            /*  A DIRECT OUT (namespace draft §121, BDS): a bus of that kind on
                the track's channels, named after the track, which its cues name. */
            if (mix->direct)
            {
                const auto busId = ids.of ("direct:" + mix->key);
                const auto made = document.createBus ("direct", mix->mono ? 1 : 2, -1, busId);

                if (! made.ok)
                {
                    said (Note::Kind::dropped, -1, mix->name, "its direct out could not be made (" + made.reason + ")");
                    continue;
                }

                write ("/godot/bus/" + busId + "/name", mix->name, -1);
                busOf[mix->key] = busId;
                patchPair (*mix);
                continue;
            }

            /*  AN AUX (namespace draft §93): its output a direct out of its own
                on its pair, and the channel the sends reach. */
            if (mix->aux)
            {
                std::string outId;

                if (mix->pair >= 0)
                {
                    outId = ids.of ("out:" + mix->key);

                    if (document.createBus ("direct", mix->mono ? 1 : 2, -1, outId).ok)
                    {
                        write ("/godot/bus/" + outId + "/name", mix->name, -1);
                        patchPair (*mix);
                    }
                    else
                    {
                        outId.clear();
                    }
                }

                /*  AS WIDE AS ITS OUTPUT: a mono return a mono aux, so that
                    sent into a stereo mix it can be panned (BDT). */
                const auto auxId = ids.of ("aux:" + mix->key);
                const auto made = document.createRackChannel (mix->mono ? "mono" : "stereo", auxId, "shared");

                if (! made.ok)
                {
                    said (Note::Kind::dropped, -1, mix->name, "its aux could not be made (" + made.reason + ")");
                    continue;
                }

                write ("/godot/slot/" + auxId + "/name", mix->name, -1);
                write ("/godot/slot/" + auxId + "/level", number (std::clamp (mix->levelDb, -120.0, 12.0), 2), -1);

                if (! outId.empty())
                    write ("/godot/slot/" + auxId + "/directOut", outId, -1);

                busOf[mix->key] = auxId;
                auxes.push_back ({ mix, auxId });
                continue;
            }

            const auto busId = ids.of ("mix:" + mix->key);
            const auto made = document.createBus ("mix", mix->mono ? 1 : 2, -1, busId);

            if (! made.ok)
            {
                said (Note::Kind::dropped, -1, mix->name, "its mix could not be made (" + made.reason + ")");
                continue;
            }

            write ("/godot/bus/" + busId + "/name", mix->name, -1);
            busOf[mix->key] = busId;

            //  ON THE CHANNELS LIVE PATCHED IT TO.
            patchPair (*mix);
        }

        /*  EACH AUX'S OWN SOUND (§93): its EQ Eight as its EQ when it fits, its
            plugins found in this machine's scan with the state Live saved, and
            its sends into the other returns. */
        for (const auto& [mix, auxId] : auxes)
        {
            if (! mix->eqs.empty())
            {
                const auto fit = fitEq (*mix->eqs.front());

                for (const auto& [row, value] : fit.rows)
                    write ("/godot/slot/" + auxId + "/" + row, value, -1);

                for (const auto& unfit : fit.unfit)
                    said (Note::Kind::approximated, -1, mix->name, "its EQ Eight has " + unfit);
            }

            for (std::size_t at = 0; at < mix->plugins.size(); ++at)
            {
                const auto& info = *mix->plugins[at]->plugin;
                const auto format = info.format == "AudioUnit" ? std::string ("AU") : info.format;

                if (format != "VST3" && format != "AU")
                {
                    said (Note::Kind::dropped, -1, mix->name, "its " + info.name + " is a VST2 plugin, which Go.dot "
                                                              "does not host: put its VST3 on the aux");
                    continue;
                }

                const auto found = std::find_if (knownPlugins.begin(), knownPlugins.end(), [&] (const plugin::KnownPlugin& known)
                {
                    return known.format == format
                             && juce::String::fromUTF8 (known.name.c_str()).trim()
                                  .equalsIgnoreCase (juce::String::fromUTF8 (info.name.c_str()).trim());
                });

                if (found == knownPlugins.end())
                {
                    said (Note::Kind::dropped, -1, mix->name, "its " + info.name + " (" + format + ") is not in this "
                                                              "machine's scan: scan in Show settings, Plugins, then put it "
                                                              "on the aux");
                    continue;
                }

                const auto pluginId = ids.of ("plugin:" + mix->key + ":" + std::to_string (at));
                const auto made = document.createChannelPlugin (auxId, found->name, found->identifier, found->format,
                                                                found->path, pluginId);

                if (! made.ok)
                    continue;

                if (const auto bytes = presetBytesOf (info); ! bytes.empty())
                {
                    const auto file = "aux-" + pluginId + ".state";
                    built.files.push_back ({ "plugins/" + file, bytes });
                    write ("/godot/plugin/" + pluginId + "/preset", file, -1);
                }
            }

            for (const auto& send : mix->sends)
            {
                const auto target = busOf.find (send.mix);

                if (target == busOf.end())
                    continue;

                /*  A RETURN FEEDING A RETURN THAT COMES BACK TO IT is a loop
                    the set was playing, and it comes over as it sounded
                    (namespace draft §176, BUG): kept, said here, marked in the
                    show - lowered, switched off or deleted there, never raised. */
                const auto sendId = ids.of ("auxsend:" + mix->key + ":" + send.mix);
                const auto loops = document.closesALoop (auxId, target->second);
                const auto made = document.createSend (auxId, target->second, sendId,
                                                       number (std::clamp (send.levelDb, -120.0, 12.0), 2), true);

                if (made.ok && loops)
                    said (Note::Kind::info, -1, mix->name, "its send into another return comes back to it - a feedback "
                                                           "loop, kept as the set played it; Go.dot will let it be "
                                                           "lowered, switched off or deleted, never raised");

                if (made.ok && send.pan.has_value())
                    write ("/godot/send/" + sendId + "/pan", number (*send.pan, 2), -1);
            }
        }

        {
            std::string text;

            for (const auto& channel : patch)
                text += (text.empty() ? "" : " ") + channel;

            if (! text.empty())
                write ("/godot/audio/outputPatch", text, -1);
        }

        //  --- The DCAs (QN) ---------------------------------------------------
        std::map<std::string, std::string> dcaOf;

        for (const auto& [trackId, name] : walked.dcas)
        {
            const auto dcaId = ids.of ("dca:" + trackId);

            if (document.createDca (name, dcaId).ok)
                dcaOf[trackId] = dcaId;
        }

        //  --- The GOs ---------------------------------------------------------
        std::map<std::string, std::string> cueOf;       // walk key to cue id
        std::map<std::string, EqFit> eqOf;              // sound key to its EQ's fit
        std::vector<std::string> inputPatch;            // the live inputs' channels of the interface, in their order (BDU)

        /*  WHAT A KEYED STAGE LISTENS TO, as the show's word (§141, BIC): a
            mix's aux or bus by `busOf` - a bus is an output, heard a block late
            (BIB) - or an input of the interface, named and patched once for
            every stage that listens to it. */

        /*  ONE INPUT FOR EACH OF LIVE'S (audit 2026-12-26, B64), shared by every
            mic cue and every key that listens to it: Go.dot's patch names a
            channel once, and one made for each of them had the whole patch
            refused. A channel that is also half of a pair somebody listens to
            is heard through that pair, said. */
        std::map<std::string, std::string> inputOf;     // Live's input, "M3" or "S1", to the Input made for it
        std::map<std::string, std::string> inputNames;  // and the first live track on it
        std::set<int> pairsWanted;

        for (const auto& mix : walked.mixes)
            if (mix.dyn.key.input >= 0 && mix.dyn.key.inputStereo)
                pairsWanted.insert (mix.dyn.key.input);

        for (const auto& step : walked.steps)
            for (const auto& sound : step.sounds)
            {
                if (sound.dyn.key.input >= 0 && sound.dyn.key.inputStereo)
                    pairsWanted.insert (sound.dyn.key.input);

                if (sound.live)
                {
                    if (sound.inputStereo)
                        pairsWanted.insert (sound.inputChannel);

                    inputNames.emplace ((sound.inputStereo ? "S" : "M") + std::to_string (sound.inputChannel), sound.name);
                }
            }

        /*  `stereo` is how wide it is wanted, and comes back as how wide it is: a
            mono input that is half of a pair is heard through the pair, and what
            listens to it is made as wide (audit 2026-12-27, import-2). */
        const auto inputFor = [&] (bool& stereo, int channel, int scene, const std::string& track) -> std::string
        {
            if (! stereo && pairsWanted.count (channel / 2) != 0)
            {
                const auto pair = channel / 2;
                said (Note::Kind::approximated, scene, track, "listens to input " + std::to_string (channel + 1)
                      + " alone, which is also half of the pair " + std::to_string (2 * pair + 1) + "/"
                      + std::to_string (2 * pair + 2) + " something else in the set listens to: Go.dot patches a "
                      "channel once, so it listens to the pair");
                stereo = true;
                channel = pair;
            }

            const auto live = (stereo ? "S" : "M") + std::to_string (channel);

            if (const auto made = inputOf.find (live); made != inputOf.end())
                return made->second;

            const auto inputId = ids.of ("livein:" + live);

            if (! document.createInput (stereo ? 2 : 1, -1, inputId).ok)
                return {};

            const auto first = stereo ? 2 * channel : channel;
            const auto named = inputNames.find (live);
            write ("/godot/input/" + inputId + "/name",
                   named != inputNames.end() ? named->second
                     : stereo ? "Key in " + std::to_string (first + 1) + "/" + std::to_string (first + 2)
                              : "Key in " + std::to_string (first + 1), scene);

            inputPatch.push_back (std::to_string (first));

            if (stereo)
                inputPatch.push_back (std::to_string (first + 1));

            inputOf[live] = inputId;
            return inputId;
        };

        const auto keyWord = [&] (const KeyOut& key, int scene, const std::string& track) -> std::string
        {
            if (! key.mix.empty())
            {
                const auto bus = busOf.find (key.mix);
                return bus != busOf.end() ? bus->second : std::string {};
            }

            if (key.input < 0)
                return {};

            auto wide = key.inputStereo;
            const auto inputId = inputFor (wide, key.input, scene, track);

            if (inputId.empty())
                said (Note::Kind::dropped, scene, track, "the input its sidechain listens to could not be made");

            return inputId;
        };

        /*  EACH AUX'S OWN DYNAMICS (§141, BIC), and what its plugins' sidechains
            listened to - said, since an aux's plugin carries no key in the show. */
        for (const auto& [mix, auxId] : auxes)
        {
            if (mix->dyn.present())
            {
                const auto fit = fitDyn (mix->dyn);

                for (const auto& [row, text] : fit.rows)
                    write ("/godot/slot/" + auxId + "/" + row, text, -1);

                for (const auto& [kind, text] : fit.said)
                    said (kind, -1, mix->name, text);

                if (const auto key = keyWord (mix->dyn.key, -1, mix->name); ! key.empty())
                    write ("/godot/slot/" + auxId + "/dynKey", key, -1);
            }

            for (std::size_t at = 0; at < mix->plugins.size() && at < mix->pluginKeys.size(); ++at)
                if (! mix->pluginKeys[at].isNone())
                    said (Note::Kind::approximated, -1, mix->name,
                          "its " + mix->plugins[at]->name + "'s sidechain is not carried onto the aux's plugin: "
                          "pick its key in the Key menu on the aux's FX");
        }
        std::map<std::string, std::string> portOf;      // Live's MIDI port by name to the Port declared for it (BDV)

        //  THE GRID'S TEMPO: the set's, the scenes' own as tempo cues (§121, BDZ; §122).
        write ("/godot/sync/bpm", number (set.tempo > 0.0 ? set.tempo : 120.0, 3), -1);
        write ("/godot/sync/beatsPerBar", std::to_string (wholeBeatsPerBar (set.timeSignature)), -1);

        /*  THE EQ ROWS A CARRIER MOVES, where the sound's EQ Eight became the cue's EQ
            and that band became one of its rows. */
        const auto eqRowsOf = [&eqOf] (const FadeOut& fade)
        {
            std::map<std::string, std::string> rows;
            const auto fit = eqOf.find (fade.target);

            if (fit == eqOf.end())
                return rows;

            for (const auto& move : fade.eq)
            {
                /*  THE BAND OF THAT EQ, and not of the same number of another
                    (proofread 2026-12-28): a bus with an EQ Eight of its own
                    moved the track's, which is the cue's. */
                const auto row = fit->second.bandRow.find (move.band);

                if (move.device != fit->second.device || row == fit->second.bandRow.end())
                    continue;

                if (row->second == "eqHpf" || row->second == "eqLpf")
                {
                    if (move.what == "Freq")
                        rows[row->second + "Freq"] = number (row->second == "eqHpf" ? std::clamp (move.value, 20.0, 2000.0)
                                                                                    : std::clamp (move.value, 1000.0, 20000.0), 2);
                    continue;
                }

                rows[row->second + move.what] = move.what == "Freq" ? number (std::clamp (move.value, 20.0, 20000.0), 2)
                                                                    : number (std::clamp (move.value, -24.0, 24.0), 2);
            }

            return rows;
        };

        const auto sayElsewhere = [&] (const Step& step, const FadeOut& fade)
        {
            const auto fit = eqOf.find (fade.target);

            if (fit != eqOf.end() && std::any_of (fade.eq.begin(), fade.eq.end(), [&fit] (const FadeOut::EqMove& move)
                                                  { return move.device != fit->second.device; }))
                said (Note::Kind::dropped, step.scene, {}, "\"" + fade.name + "\" moves an EQ Eight that is not the "
                                                           "one the cue has: a cue has one, and it is left out");
        };

        /*  A FADE WITH NOTHING LEFT TO MOVE IS NO CUE (proofread 2026-12-28): its band has
            no row here, or its send no output. It was one that ended the moment it began,
            and `wfg validate` said so of the show. */
        const auto movesNothing = [&] (const FadeOut& fade)
        {
            return ! fade.levelMoves && ! fade.rate.has_value() && ! fade.stopWhenDone && eqRowsOf (fade).empty()
                     && std::none_of (fade.sends.begin(), fade.sends.end(), [&busOf] (const auto& send) { return busOf.count (send.first) != 0; });
        };

        for (const auto& step : walked.steps)
        {
            const auto idle = static_cast<std::size_t> (std::count_if (step.fades.begin(), step.fades.end(), movesNothing));
            const auto items = step.sounds.size() + step.fades.size() - idle + step.stops.size() + step.midi.size()
                                 + (step.tempo > 0.0 || step.beatsPerBar > 0 ? 1u : 0u);
            const auto alone = items == 1 && step.sounds.size() == 1;
            const auto numberText = std::to_string (step.number);

            /*  WHERE THE GO STARTS ON THE GRID (BDZ): the quantisation its sounds
                share goes on the group, which places its members together as
                Live's scene does; a sound whose own differs is said. */
            std::string groupQuantise;

            for (const auto& sound : step.sounds)
                if (! sound.quantise.empty())
                {
                    if (groupQuantise.empty())
                        groupQuantise = sound.quantise;
                    else if (groupQuantise != sound.quantise)
                        said (Note::Kind::approximated, step.scene, sound.trackName, "\"" + sound.name + "\" starts on the "
                              "next " + sound.quantise + " in Live where the scene's other sounds start on the next "
                              + groupQuantise + ": the GO starts them together, on the " + groupQuantise);
                }

            std::string parent = listId;

            /*  A GO THAT CHANGES NOTHING HEARD (`Step::still`): a memo, which takes the press
                the night has for it, does nothing, and says what it was in Live. */
            if (items == 0)
            {
                doc::ShowDocument::Attributes attributes { { "number", numberText } };
                attributes.push_back ({ "notes", (step.notes.empty() ? std::string() : step.notes + "\n\n")
                                                   + "Live: its clips leave what plays as it is." });

                for (const auto& fade : step.fades)
                    sayElsewhere (step, fade);

                const auto memoId = ids.of ("go:" + step.sceneId);
                const auto made = document.createCue (listId, doc::endOfSequence, "memo",
                                                      step.name.empty() ? "Scene " + std::to_string (step.scene + 1) : step.name,
                                                      memoId, attributes);

                if (! made.ok)
                {
                    said (Note::Kind::dropped, step.scene, {}, "the GO could not be made (" + made.reason + ")");
                    continue;
                }

                built.cueOfScene[step.scene] = memoId;
                ++built.gos;
                continue;
            }

            if (! alone)
            {
                const auto groupId = ids.of ("go:" + step.sceneId);
                doc::ShowDocument::Attributes attributes { { "mode", "timeline" }, { "number", numberText } };

                if (! step.notes.empty())
                    attributes.push_back ({ "notes", step.notes });

                if (! groupQuantise.empty())
                    attributes.push_back ({ "quantise", groupQuantise });

                const auto made = document.createCue (listId, doc::endOfSequence, "group",
                                                      step.name.empty() ? "Scene " + std::to_string (step.scene + 1)
                                                                        : step.name,
                                                      groupId, attributes);

                if (! made.ok)
                {
                    said (Note::Kind::dropped, step.scene, {}, "the GO could not be made (" + made.reason + ")");
                    continue;
                }

                parent = groupId;
                built.cueOfScene[step.scene] = groupId;
            }

            ++built.gos;

            //  --- Its tempo and its bar, first (§121 BDR, BEG; §122 BED) ---------
            if (step.tempo > 0.0 || step.beatsPerBar > 0)
            {
                doc::ShowDocument::Attributes attributes { { "verb", "tempo" } };
                std::string name;

                if (step.tempo > 0.0)
                {
                    attributes.push_back ({ "bpm", number (step.tempo, 3) });
                    name = "Tempo " + osc::formatDouble (std::round (step.tempo * 100.0) / 100.0);
                }

                if (step.beatsPerBar > 0)
                {
                    attributes.push_back ({ "beatsPerBar", std::to_string (step.beatsPerBar) });
                    name += (name.empty() ? "Bar of " : ", bar of ") + std::to_string (step.beatsPerBar);
                }

                const auto made = document.createCue (parent, doc::endOfSequence, "transport", name,
                                                      ids.of ("tempo:" + step.sceneId), attributes);

                if (! made.ok)
                    said (Note::Kind::dropped, step.scene, {}, "the tempo cue could not be made (" + made.reason + ")");
            }

            //  --- Its sounds ----------------------------------------------------
            for (const auto& sound : step.sounds)
            {
                const auto cueId = ids.of (sound.key);
                doc::ShowDocument::Attributes attributes;

                const auto named = media.find (sound.key);
                const auto file = named != media.end() ? named->second.first : sound.file.name;
                auto inputIsStereo = sound.inputStereo;
                const auto inputId = sound.live ? inputFor (inputIsStereo, sound.inputChannel, step.scene, sound.trackName) : std::string {};
                const auto channels = sound.live ? (inputIsStereo ? 2 : 1)
                                    : named != media.end() ? named->second.second : 0;

                /*  A LIVE INPUT IS A MIC CUE (namespace draft §121, BDU): on a
                    named input of the interface, patched to the channel Live
                    listened to, through an exclusive rack channel of its own. */
                if (sound.live)
                {
                    const auto channelId = ids.of ("chan:" + sound.key);
                    const auto madeChannel = document.createRackChannel (inputIsStereo ? "stereo" : "mono", channelId);

                    if (inputId.empty() || ! madeChannel.ok)
                    {
                        said (Note::Kind::dropped, step.scene, sound.trackName, "the live input \"" + sound.name
                              + "\" could not be made (" + (inputId.empty() ? std::string ("no input could be made") : madeChannel.reason) + ")");
                        continue;
                    }

                    write ("/godot/slot/" + channelId + "/name", sound.name, step.scene);

                    attributes.push_back ({ "input", inputId });
                    attributes.push_back ({ "channel", channelId });
                }
                else
                {
                    attributes.push_back ({ "file", file });

                    if (channels > 0)
                        attributes.push_back ({ "channels", std::to_string (channels) });

                    /*  A FILE WIDER THAN TWO (namespace draft 156). Live plays
                        mono and stereo files only, so one met here is a file
                        changed on disk since the set was saved - or one Live
                        never played. It keeps the track's direct out and
                        sends, mixed down first; what its channels are is not
                        guessed from how many there are (PRD 4.10), so it has no
                        layout yet, and plays nothing until somebody picks one. */
                    if (channels > 2)
                    {
                        attributes.push_back ({ "multichannel", "mixdown" });
                        said (Note::Kind::approximated, step.scene, sound.trackName,
                              "\"" + file + "\" has " + std::to_string (channels) + " channels, which Live does not "
                              "play: it is mixed down onto the track's outputs once its layout is picked in its Channels "
                              "panel, and plays nothing until then");
                    }
                }

                if (std::abs (sound.levelDb) > 0.005)
                    attributes.push_back ({ "level", number (std::clamp (sound.levelDb, -120.0, 12.0), 2) });

                if (sound.preWait > 0.0005)
                    attributes.push_back ({ "preWait", number (sound.preWait, 4) });

                if (std::abs (sound.rate - 1.0) > 0.0005)
                {
                    attributes.push_back ({ "rate", number (std::clamp (sound.rate, 0.0, 20.0), 4) });

                    if (sound.timestretch)
                        attributes.push_back ({ "rateMode", "timestretch" });
                }

                if (! sound.levelLane.empty())
                    attributes.push_back ({ "levelLane", laneText (sound.levelLane) });

                if (const auto dca = dcaOf.find (sound.dcaTrack); ! sound.dcaTrack.empty() && dca != dcaOf.end())
                    attributes.push_back ({ "dca", dca->second });

                /*  ITS DIRECT OUT (§121, BDS) - shared on purpose: in Live every
                    clip of the track, and every track on the pair, sums there. */
                if (const auto direct = busOf.find (sound.directOut); ! sound.directOut.empty() && direct != busOf.end())
                {
                    attributes.push_back ({ "directOut", direct->second });
                    attributes.push_back ({ "sharedOut", "true" });
                }

                if (alone)
                {
                    attributes.push_back ({ "number", numberText });

                    if (! step.notes.empty())
                        attributes.push_back ({ "notes", step.notes });

                    if (! sound.quantise.empty())
                        attributes.push_back ({ "quantise", sound.quantise });
                }

                /*  WHAT LIVE DID TO IT THAT GO.DOT DOES NOT, under any notes it
                    has, so the row says it where the operator reads (QM). */
                if (! sound.effects.empty())
                {
                    std::string line = "Live: ";

                    for (std::size_t at = 0; at < sound.effects.size(); ++at)
                        line += (at == 0 ? "" : "; ") + sound.effects[at];

                    line += " - not imported.";

                    auto row = std::find_if (attributes.begin(), attributes.end(),
                                             [] (const auto& one) { return one.first == "notes"; });

                    if (row == attributes.end())
                        attributes.push_back ({ "notes", line });
                    else
                        row->second += "\n\n" + line;
                }

                //  A mic cue keeps its track's name: the scene is not what it is.
                const auto cueName = alone && ! step.name.empty() && ! sound.live ? step.name : sound.name;
                const auto made = document.createCue (parent, doc::endOfSequence, sound.live ? "mic" : "media", cueName,
                                                      cueId, attributes);

                if (! made.ok)
                {
                    said (Note::Kind::dropped, step.scene, sound.trackName, "the sound \"" + sound.name
                                                                              + "\" could not be made (" + made.reason + ")");
                    continue;
                }

                cueOf[sound.key] = cueId;
                built.cueOfTrack.emplace (std::make_pair (step.scene, sound.trackName), cueId);

                if (alone)
                    built.cueOfScene[step.scene] = cueId;
                (sound.live ? built.lives : built.sounds) += 1;

                //  --- Its ranges --------------------------------------------------
                const auto fileLength = sound.file.sampleRate > 0.0
                                          ? static_cast<double> (sound.file.frames) / sound.file.sampleRate : 0.0;
                const auto whole = sound.live || (sound.in < 0.0005 && fileLength > 0.0 && std::abs (sound.out - fileLength) < 0.0005);

                /*  A RANGE LIVE PLAYS TO THE FILE'S END RUNS TO THE END (§99): so a
                    file bounced again or replaced still plays to its own. */
                const auto loopToEnd = cue::reachesTheEnd (sound.loopOut, fileLength);

                if (sound.loops && ! sound.live)
                {
                    if (std::abs (sound.in - sound.loopIn) < 0.0005)
                    {
                        const auto range = document.createRange (cueId, sound.loopIn, sound.loopOut, ids.of (sound.key + ":loop"),
                                                                 loopToEnd);

                        if (range.ok)
                            write ("/godot/range/" + range.id + "/loops", "0", step.scene);
                    }
                    else
                    {
                        document.createRange (cueId, sound.in, sound.loopOut, ids.of (sound.key + ":range"), loopToEnd);
                        const auto range = document.createRange (cueId, sound.loopIn, sound.loopOut, ids.of (sound.key + ":loop"),
                                                                 loopToEnd);

                        if (range.ok)
                            write ("/godot/range/" + range.id + "/loops", "0", step.scene);
                    }
                }
                else if (! whole && sound.out > sound.in)
                {
                    document.createRange (cueId, sound.in, sound.out, ids.of (sound.key + ":range"),
                                          cue::reachesTheEnd (sound.out, fileLength));
                }

                //  --- Its EQ (QL) -------------------------------------------------
                if (! sound.eqs.empty())
                {
                    auto fit = fitEq (*sound.eqs.front());

                    for (const auto& [row, value] : fit.rows)
                        write ("/godot/cue/" + cueId + "/" + row, value, step.scene);

                    for (const auto& unfit : fit.unfit)
                        said (Note::Kind::approximated, step.scene, sound.trackName, "its EQ Eight has " + unfit);

                    eqOf[sound.key] = std::move (fit);
                }

                //  --- Its dynamics (§141, BIC) -------------------------------------
                if (sound.dyn.present())
                {
                    const auto fit = fitDyn (sound.dyn);

                    for (const auto& [row, text] : fit.rows)
                        write ("/godot/cue/" + cueId + "/" + row, text, step.scene);

                    for (const auto& [kind, text] : fit.said)
                        said (kind, step.scene, sound.trackName, text);

                    if (const auto key = keyWord (sound.dyn.key, step.scene, sound.trackName); ! key.empty())
                        write ("/godot/cue/" + cueId + "/dynKey", key, step.scene);
                }

                /*  --- Its EQ's and dynamics' curves (namespace draft 154, BLL) ---
                    each envelope on its own EQ Eight, Compressor, Glue Compressor
                    or Gate, as the lane of the row it became - the value itself,
                    as Go.dot's lanes are (153). A number Go.dot's stage has no row
                    for is said, and left. */
                if (! sound.deviceCurves.empty())
                {
                    const auto fit = eqOf.find (sound.key);
                    const auto* bandRow = fit != eqOf.end() ? &fit->second.bandRow : nullptr;
                    int carried = 0;

                    for (const auto& curve : sound.deviceCurves)
                    {
                        const auto target = curveRowOf (sound, bandRow, curve);
                        const auto device = curve.device->name.empty() ? curve.device->kind : curve.device->name;

                        if (target.row.empty())
                        {
                            said (Note::Kind::dropped, step.scene, sound.trackName,
                                  "its " + device + " " + curve.path + " moves in Live; the cue's "
                                  + (curve.device->kind == "Eq8" ? "EQ" : "Dynamics") + " has no such number to follow it");
                            continue;
                        }

                        write ("/godot/cue/" + cueId + "/" + target.row + "Lane",
                               paramLaneText (target.row, curve.points, target.convert), step.scene);
                        ++carried;
                    }

                    if (carried > 0)
                        said (Note::Kind::approximated, step.scene, sound.trackName,
                              std::to_string (carried) + " of its EQ or dynamics numbers move in Live: carried as lanes, "
                              "straight between Live's points");
                }

                //  --- Its sends ---------------------------------------------------
                for (const auto& send : sound.sends)
                {
                    const auto bus = busOf.find (send.mix);

                    if (bus == busOf.end())
                        continue;

                    const auto sendId = ids.of (sound.key + ":send:" + send.mix);
                    const auto made2 = document.createSend (cueId, bus->second, sendId,
                                                            number (std::clamp (send.levelDb, -120.0, 12.0), 2));

                    if (! made2.ok)
                        continue;

                    if (! send.on)
                        write ("/godot/send/" + sendId + "/on", "false", step.scene);

                    if (! send.lane.empty())
                        write ("/godot/send/" + sendId + "/levelLane", laneText (send.lane), step.scene);

                    /*  ITS PLACE (namespace draft §113, BCG): the track's pan, a
                        pan on a mono file and a balance on a stereo one - into
                        a mono mix the balance leans the fold. A file not found
                        has no channel count, and the pan waits for the day it
                        is; nothing is written at the centre. */
                    if (send.pan.has_value())
                        write ("/godot/send/" + sendId + "/pan", number (*send.pan, 2), step.scene);
                    else if (std::abs (sound.pan) > 0.005 && (channels == 1 || channels == 2))
                        write ("/godot/send/" + sendId + "/" + (channels == 1 ? "pan" : "balance"),
                               number (std::round (sound.pan * 100.0) / 100.0, 2), step.scene);

                    /*  AND THE TRACK'S PAN ENVELOPE (namespace draft 152, BLA), as
                        this send's pan lane - an offset on the lean just written,
                        heard as the pan or the balance the send's shape leans by. A
                        send whose own path set its pan keeps that alone. */
                    if (! send.pan.has_value() && ! sound.panLane.empty())
                        write ("/godot/send/" + sendId + "/panLane", laneText (sound.panLane), step.scene);
                }
            }

            //  --- Its fades ------------------------------------------------------
            for (const auto& fade : step.fades)
            {
                const auto target = cueOf.find (fade.target);

                if (target == cueOf.end())
                {
                    said (Note::Kind::dropped, step.scene, {}, "a fade on a sound that was not imported");
                    continue;
                }

                sayElsewhere (step, fade);

                if (movesNothing (fade))
                    continue;

                doc::ShowDocument::Attributes attributes { { "target", target->second },
                                                           { "duration", number (fade.duration, 4) },
                                                           { "level", number (std::clamp (fade.levelDb, -120.0, 12.0), 2) } };

                if (fade.wait > 0.0005)
                    attributes.push_back ({ "preWait", number (std::clamp (fade.wait, 0.0, 86400.0), 4) });

                if (fade.points.size() >= 2)
                {
                    std::string points;
                    double last = -1.0;

                    for (const auto& point : fade.points)
                    {
                        const auto t = std::round (std::clamp (point.seconds, 0.0, 1.0) * 1.0e4) / 1.0e4;

                        if (t <= last)
                            continue;

                        last = t;
                        points += (points.empty() ? "" : " ") + osc::formatDouble (t) + " "
                                    + number (std::clamp (point.db, -120.0, 12.0), 2);
                    }

                    /*  A drawing starts at nought and ends at one, whatever the
                        rounding left of its last point. */
                    if (last < 1.0 && ! points.empty())
                        points += " 1 " + number (std::clamp (fade.levelDb, -120.0, 12.0), 2);

                    attributes.push_back ({ "points", points });
                }

                if (fade.stopWhenDone)
                    attributes.push_back ({ "stopWhenDone", "true" });

                /*  A SPEED FADE AT A TEMPO CHANGE (§121, BDR): the rate moved,
                    the level left where it is. */
                if (! fade.levelMoves && ! fade.rate.has_value())
                    attributes.push_back ({ "levelOn", "false" });

                if (fade.rate.has_value())
                {
                    attributes.push_back ({ "levelOn", "false" });
                    attributes.push_back ({ "rateOn", "true" });
                    attributes.push_back ({ "rate", number (std::clamp (*fade.rate, 0.0, 20.0), 4) });
                }

                {
                    std::string sends;

                    for (const auto& [mix, db] : fade.sends)
                        if (const auto bus = busOf.find (mix); bus != busOf.end())
                            sends += (sends.empty() ? "" : " ") + bus->second + ":" + number (std::clamp (db, -120.0, 12.0), 2);

                    if (! sends.empty())
                        attributes.push_back ({ "sends", sends });
                }

                //  The way its sends go there, where that is no straight line.
                if (! fade.along.empty())
                {
                    attributes.push_back ({ "curve", "custom" });
                    attributes.push_back ({ "curveShape", cue::shapePointsText (fade.along) });
                }

                {
                    std::string eq;

                    for (const auto& [row, value] : eqRowsOf (fade))
                        eq += (eq.empty() ? "" : " ") + row + ":" + value;

                    if (! eq.empty())
                        attributes.push_back ({ "eq", eq });
                }

                const auto made = document.createCue (parent, doc::endOfSequence, "fade", fade.name, ids.of (fade.key),
                                                      attributes);

                if (made.ok)
                    cueOf[fade.key] = made.id;      // a later scene may call it off
                else
                    said (Note::Kind::dropped, step.scene, {}, "the fade \"" + fade.name + "\" could not be made ("
                                                               + made.reason + ")");
            }

            //  --- Its controllers sent out (§121, BDV) ---------------------------
            for (const auto& sent : step.midi)
            {
                auto port = portOf.find (sent.port);

                if (port == portOf.end())
                {
                    const auto made = document.createPort (sent.port, ids.of ("port:" + sent.port));

                    if (! made.ok)
                    {
                        said (Note::Kind::dropped, step.scene, {}, "the MIDI port \"" + sent.port + "\" could not be declared ("
                                                                   + made.reason + ")");
                        continue;
                    }

                    port = portOf.emplace (sent.port, made.id).first;
                }

                doc::ShowDocument::Attributes attributes { { "port", port->second },
                                                           { "type", sent.type },
                                                           { "channel", std::to_string (sent.channel) },
                                                           { "data1", std::to_string (sent.controller) },
                                                           { "data2", std::to_string (sent.from) } };

                //  Where in the GO it leaves: a note's second, a switch's (2026-12-04).
                if (sent.wait > 0.0005)
                    attributes.push_back ({ "preWait", number (std::clamp (sent.wait, 0.0, 86400.0), 4) });

                if (sent.to != sent.from)
                {
                    attributes.push_back ({ "fadeTo", std::to_string (sent.to) });
                    attributes.push_back ({ "fadeTime", number (std::clamp (sent.seconds, 0.0, 3600.0), 3) });
                }

                const auto made = document.createCue (parent, doc::endOfSequence, "midi", sent.name, ids.of (sent.key), attributes);

                if (! made.ok)
                    said (Note::Kind::dropped, step.scene, {}, "the MIDI cue \"" + sent.name + "\" could not be made ("
                                                               + made.reason + ")");
            }

            //  --- Its stops ------------------------------------------------------
            for (const auto& stop : step.stops)
            {
                const auto target = cueOf.find (stop.target);

                if (target == cueOf.end())
                    continue;

                const auto made = document.createCue (parent, doc::endOfSequence, "transport", stop.name, ids.of (stop.key),
                                                      { { "target", target->second }, { "verb", "hard" } });

                if (! made.ok)
                    said (Note::Kind::dropped, step.scene, {}, "the stop \"" + stop.name + "\" could not be made ("
                                                               + made.reason + ")");
            }
        }

        //  THE LIVE INPUTS ON THE CHANNELS LIVE LISTENED TO (BDU).
        if (! inputPatch.empty())
        {
            std::string text;

            for (const auto& channel : inputPatch)
                text += (text.empty() ? "" : " ") + channel;

            if (const auto written = document.setAttribute ("/godot/audio/inputPatch", text); ! written.ok)
                said (Note::Kind::dropped, -1, {}, "the live inputs could not be patched to the interface's channels "
                      + text + " (counted from nought): patch them in Show settings, Audio");
        }

        /*  STANDBY ON THE FIRST GO, where a show made by hand has it once its
            first cue is made: with no standby, GO has nothing to fire. */
        if (const auto first = std::find_if (walked.steps.begin(), walked.steps.end(),
                                             [&cueOf, &ids] (const Step& step)
                                             {
                                                 return ids.given.count ("go:" + step.sceneId) != 0
                                                          || (step.sounds.size() == 1 && cueOf.count (step.sounds.front().key) != 0);
                                             });
              first != walked.steps.end())
        {
            const auto groupKey = "go:" + first->sceneId;
            const auto standby = ids.given.count (groupKey) != 0 ? ids.given.at (groupKey)
                                                                 : cueOf.at (first->sounds.front().key);
            write ("/godot/list/" + listId + "/standby", standby, -1);
        }

        return built;
    }

    //==========================================================================
    namespace
    {
        /*  THE SOUNDS OF ONE OR SEVERAL SETS, copied into one `media/` once each:
            a source file to the name it has there, and the names taken. */
        using import::MediaBook;

        struct Placed
        {
            std::map<std::string, std::pair<std::string, int>> media;   ///< sound key to name and channels
            std::vector<std::string> missing;
            std::vector<Note> notes;
            bool ok = true;
            std::string error;
        };

        /*  EACH SOUND'S FILE FOUND ON THIS DISK, copied into `mediaFolder`
            unless it is there already, and read for its channels (QR). */
        Placed placeMedia (const Walk& walked, const juce::File& setFolder, const juce::File& mediaFolder,
                           bool copy, MediaBook& book, const std::function<void (const std::string&)>& say,
                           const std::vector<FolderIndex>& also)
        {
            Placed placed;

            //  A file not found is listed once, however many cues play it.
            const auto missing = [&placed] (const std::string& name)
            {
                if (std::find (placed.missing.begin(), placed.missing.end(), name) == placed.missing.end())
                    placed.missing.push_back (name);
            };

            if (copy && ! mediaFolder.createDirectory())
            {
                placed.ok = false;
                placed.error = "the folder " + mediaFolder.getFullPathName().toStdString() + " could not be made";
                return placed;
            }

            for (const auto& step : walked.steps)
            {
                for (const auto& sound : step.sounds)
                {
                    if (sound.live)     // a mic cue has no file to find (§121, BDU)
                        continue;

                    const auto source = findMedia (sound.file, setFolder, also);

                    if (source == juce::File())
                    {
                        missing (sound.file.relativePath.empty() ? sound.file.name : sound.file.relativePath);
                        placed.notes.push_back ({ Note::Kind::dropped, sound.scene, sound.trackName,
                                                  "the file \"" + sound.file.name + "\" was not found: the cue names "
                                                  "it and plays nothing until it is in the show's media/" });
                        placed.media[sound.key] = { sound.file.name, 0 };
                        continue;
                    }

                    const auto file = import::placeFile (source, mediaFolder, copy, book, say);

                    if (file.copyFailed)
                    {
                        placed.notes.push_back ({ Note::Kind::dropped, sound.scene, sound.trackName,
                                                  "the file \"" + file.name + "\" could not be copied into media/"
                                                  + (file.copyWhy.empty() ? std::string() : ": " + file.copyWhy) });
                        missing (file.name);
                    }

                    placed.media[sound.key] = { file.name, file.channels };
                }
            }

            return placed;
        }

        /*  ONE SHOW WRITTEN INTO A FOLDER: built, validated, saved, and its
            report beside it. */
        ImportOutcome writeShow (const juce::File& setFile, const LiveSet& set, const Walk& walked,
                                 std::vector<Note> notes, const Placed& placed, const juce::File& folder,
                                 const std::string& listName, const std::vector<plugin::KnownPlugin>& knownPlugins)
        {
            ImportOutcome outcome;
            outcome.missingMedia = placed.missing;
            notes.insert (notes.end(), placed.notes.begin(), placed.notes.end());

            doc::ShowDocument document;
            const auto built = build (set, walked, listName, placed.media, document, knownPlugins);
            notes.insert (notes.end(), built.notes.begin(), built.notes.end());

            markNotedCues (document, built, notes);

            const auto saved = import::saveShow (document, folder, "set");
            outcome.problems = saved.problems;

            /*  THE FILES THE SHOW NAMES BESIDE IT: an aux's plugin's state (§93). */
            for (const auto& [path, bytes] : built.files)
            {
                const auto file = folder.getChildFile (juce::String::fromUTF8 (path.c_str()));
                file.getParentDirectory().createDirectory();

                if (! audio::writeWhole (file, bytes.data(), bytes.size()))
                    outcome.problems.push_back ("could not write " + path + " into the show");
            }

            if (! saved.ok)
            {
                outcome.error = saved.error;
                return outcome;
            }

            outcome.ok = true;
            outcome.show = folder;
            outcome.gos = built.gos;
            outcome.sounds = built.sounds;
            outcome.lives = built.lives;

            for (const auto& note : notes)
            {
                outcome.approximated += note.kind == Note::Kind::approximated ? 1 : 0;
                outcome.dropped += note.kind == Note::Kind::dropped ? 1 : 0;
            }

            outcome.report = folder.getChildFile ("import-report.md");
            outcome.report.replaceWithText (juce::String::fromUTF8 (reportText (setFile, set, walked, notes, outcome).c_str()),
                                            false, false, "\n");
            return outcome;
        }

        using import::holdsAShow;

        /*  A SET WITH NO ANNOTATIONS AT ALL takes the template's, scene by scene
            (QT): the older Lazzi sets predate Live's annotations, and without this
            every one of their performances would read as "notes removed". */
        bool borrowNotes (LiveSet& set, const LiveSet& from)
        {
            const auto any = std::any_of (set.scenes.begin(), set.scenes.end(),
                                          [] (const Scene& scene) { return ! scene.annotation.empty(); });

            if (any)
                return false;

            bool borrowed = false;

            for (auto& scene : set.scenes)
                for (const auto& theirs : from.scenes)
                    if (theirs.id == scene.id && ! theirs.annotation.empty())
                    {
                        scene.annotation = theirs.annotation;
                        borrowed = true;
                    }

            return borrowed;
        }

        /*  The scenes chosen in one set, found in another by their Live
            identifier. */
        std::set<int> sameScenes (const LiveSet& chosenIn, const std::set<int>& chosen, const LiveSet& in)
        {
            std::set<std::string> ids;

            for (const auto index : chosen)
                if (index >= 0 && static_cast<std::size_t> (index) < chosenIn.scenes.size())
                    ids.insert (chosenIn.scenes[static_cast<std::size_t> (index)].id);

            std::set<int> out;

            for (std::size_t at = 0; at < in.scenes.size(); ++at)
                if (ids.count (in.scenes[at].id) != 0)
                    out.insert (static_cast<int> (at));

            return out;
        }
    }

    //==========================================================================
    ImportOutcome importSet (const juce::File& setFile, const ImportOptions& options)
    {
        ImportOutcome outcome;

        const auto say = [&options] (const std::string& sentence)
        {
            if (options.progress)
                options.progress (sentence);
        };

        say ("reading " + setFile.getFileName().toStdString());
        const auto read = readSet (setFile);

        if (! read.set.has_value())
        {
            outcome.error = read.error;
            return outcome;
        }

        const auto& set = *read.set;

        /*  NEVER OVER SOMEBODY'S SHOW. */
        if (options.into == juce::File())
        {
            outcome.error = "no folder to import into";
            return outcome;
        }

        if (holdsAShow (options.into))
        {
            outcome.error = "the folder " + options.into.getFullPathName().toStdString()
                            + " already holds a show; import into a new one";
            return outcome;
        }

        import::MadeFolder made (options.into);
        say ("walking the scenes");
        WalkOptions walkOptions;
        walkOptions.scenes = options.scenes.empty() ? defaultScenes (set) : options.scenes;
        walkOptions.laws = options.laws;
        const auto walked = walk (set, walkOptions);

        MediaBook book;
        std::vector<FolderIndex> also;

        for (const auto& folder : options.searchFolders)
            also.emplace_back (folder);

        const auto placed = placeMedia (walked, setFile.getParentDirectory(), options.into.getChildFile ("media"),
                                        options.copyMedia, book, say, also);

        if (! placed.ok)
        {
            outcome.error = placed.error;
            return outcome;
        }

        say ("writing the show");
        outcome = writeShow (setFile, set, walked, walked.notes, placed, options.into,
                             setFile.getFileNameWithoutExtension().toStdString(), options.knownPlugins);

        if (outcome.ok)
            made.keep();

        say ("done");
        return outcome;
    }

    //==========================================================================
    std::string sharedPrefix (const std::vector<std::string>& names)
    {
        if (names.size() < 2)
            return {};

        auto prefix = names.front();

        for (const auto& name : names)
        {
            std::size_t same = 0;

            while (same < prefix.size() && same < name.size() && prefix[same] == name[same])
                ++same;

            prefix.resize (same);
        }

        /*  BACK TO A WHOLE WORD: "Lazzi régie " and not "Lazzi régie s" when
            two venues happen to start with the same letter. */
        const auto space = prefix.find_last_of (' ');
        return space == std::string::npos ? std::string {} : prefix.substr (0, space + 1);
    }

    std::string performanceName (const juce::File& set, const std::string& prefix)
    {
        const auto stem = set.getFileNameWithoutExtension().toStdString();
        auto rest = stem.size() > prefix.size() && stem.compare (0, prefix.size(), prefix) == 0
                      ? stem.substr (prefix.size()) : stem;

        /*  A name a folder can take on every system: what Windows refuses, as
            a hyphen. */
        for (auto& character : rest)
            if (std::string_view ("<>:\"/\\|?*").find (character) != std::string_view::npos)
                character = '-';

        const auto date = set.getLastModificationTime().formatted ("%Y-%m-%d").toStdString();
        return date + " " + juce::String::fromUTF8 (rest.c_str()).trim().toStdString();
    }

    TourOutcome importTour (const std::vector<juce::File>& sets, const juce::File& templateSet,
                            const ImportOptions& options)
    {
        TourOutcome tour;
        auto& show = tour.show;

        const auto say = [&options] (const std::string& sentence)
        {
            if (options.progress)
                options.progress (sentence);
        };

        if (sets.empty())
        {
            show.error = "no set to import";
            return tour;
        }

        if (options.into == juce::File())
        {
            show.error = "no folder to import into";
            return tour;
        }

        if (holdsAShow (options.into))
        {
            show.error = "the folder " + options.into.getFullPathName().toStdString()
                         + " already holds a show; import into a new one";
            return tour;
        }

        import::MadeFolder made (options.into);

        //  --- Every set read, the template chosen ------------------------------
        std::vector<LiveSet> read;

        for (const auto& file : sets)
        {
            say ("reading " + file.getFileName().toStdString());
            auto result = readSet (file);

            if (! result.set.has_value())
            {
                show.error = file.getFileName().toStdString() + ": " + result.error;
                return tour;
            }

            read.push_back (std::move (*result.set));
        }

        std::size_t chosen = 0;

        for (std::size_t at = 0; at < sets.size(); ++at)
        {
            if (templateSet != juce::File() ? sets[at] == templateSet
                                            : sets[at].getLastModificationTime() > sets[chosen].getLastModificationTime())
                chosen = at;
        }

        const auto& model = read[chosen];
        const auto scenes = options.scenes.empty() ? defaultScenes (model) : options.scenes;

        std::vector<std::string> stems;

        for (const auto& file : sets)
            stems.push_back (file.getFileNameWithoutExtension().toStdString());

        const auto prefix = sharedPrefix (stems);
        const auto showName = options.into.getFileName().toStdString();

        MediaBook book;
        std::vector<FolderIndex> also;      // walked once, for every venue

        for (const auto& folder : options.searchFolders)
            also.emplace_back (folder);
        const auto mediaFolder = options.into.getChildFile ("media");

        /*  ONE SET'S SHOW: its scenes found by identifier, its notes borrowed
            where it has none, its sounds placed in the show's media/. */
        const auto one = [&] (std::size_t index, const juce::File& folder, const std::string& listName)
        {
            auto set = read[index];
            const auto borrowed = index != chosen && borrowNotes (set, model);

            WalkOptions walkOptions;
            walkOptions.scenes = index == chosen ? scenes : sameScenes (model, scenes, set);
            walkOptions.laws = options.laws;

            say ("walking " + sets[index].getFileName().toStdString());
            const auto walked = walk (set, walkOptions);
            auto notes = walked.notes;

            if (borrowed)
                notes.push_back ({ Note::Kind::info, -1, {}, "the set has no annotations of its own: each GO's notes "
                                                             "are the template's, scene by scene (namespace draft §29, QT)" });

            const auto placed = placeMedia (walked, sets[index].getParentDirectory(), mediaFolder, options.copyMedia,
                                            book, say, also);

            if (! placed.ok)
            {
                ImportOutcome failed;
                failed.error = placed.error;
                return failed;
            }

            return writeShow (sets[index], set, walked, notes, placed, folder, listName, options.knownPlugins);
        };

        //  --- The template, in the show folder ---------------------------------
        say ("writing the template from " + sets[chosen].getFileName().toStdString());
        show = one (chosen, options.into, showName);

        if (! show.ok)
            return tour;

        made.keep();

        //  --- A performance per set, folded inside it ---------------------------
        std::set<std::string> taken;

        for (std::size_t at = 0; at < sets.size(); ++at)
        {
            auto name = performanceName (sets[at], prefix);

            for (int again = 2; taken.count (name) != 0; ++again)
                name = performanceName (sets[at], prefix) + " " + std::to_string (again);

            taken.insert (name);

            const auto folder = options.into.getChildFile (juce::String::fromUTF8 (name.c_str()));
            say ("writing the performance " + name);
            /*  THE SHOW'S LIST NAME, not the venue's: the list is the piece's, and a
                name that differed in every performance would be one more change
                "Update the show's template..." listed for each of them. */
            tour.performances.push_back (one (at, folder, showName));
        }

        say ("done");
        return tour;
    }
}
