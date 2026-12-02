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

#include <wfg/engine/tree/Watch.h>

#include <wfg/engine/json/JsonValue.h>

#include <algorithm>
#include <cmath>

namespace wfg::tree::watch
{
    namespace
    {
        bool exactly (double a, double b) noexcept { return ! (a < b) && ! (b < a); }

        bool exactly (const std::optional<double>& a, const std::optional<double>& b) noexcept
        {
            return a.has_value() == b.has_value() && (! a || exactly (*a, *b));
        }

        std::vector<Match> matchesOf (const json::Value* list)
        {
            std::vector<Match> out;
            if (list == nullptr)
                return out;

            const auto take = [&out] (const json::Value& v)
            {
                if (v.isNumber())
                    out.push_back ({ true, v.asNumber(), {} });
                else if (v.isString())
                    out.push_back ({ false, 0.0, v.asString() });
                else if (v.isBool())
                    out.push_back ({ true, v.asBool() ? 1.0 : 0.0, {} });
            };

            if (list->isArray())
                for (const auto& v : list->asArray())
                    take (v);
            else
                take (*list);

            return out;
        }

        double numberOr (const json::Value& node, const char* key, double fallback)
        {
            const auto* v = node.find (key);
            return v != nullptr && v->isNumber() ? v->asNumber() : fallback;
        }

        std::optional<Role> roleOf (const json::Value& node, const std::string& what, std::vector<std::string>& warnings)
        {
            if (! node.isObject())
            {
                warnings.push_back ("WATCH: the role " + what + " is not an object");
                return std::nullopt;
            }

            const auto* path = node.find ("PATH");
            if (path == nullptr || ! path->isString() || path->asString().empty())
            {
                warnings.push_back ("WATCH: the role " + what + " has no PATH");
                return std::nullopt;
            }

            Role role;
            role.path = path->asString();
            role.index = static_cast<int> (std::clamp (numberOr (node, "INDEX", 0.0), -1.0, 65535.0));  // no cast past an int (audit 2026-12-02)
            role.scale = numberOr (node, "SCALE", 1.0);
            role.offset = numberOr (node, "OFFSET", 0.0);
            role.max = numberOr (node, "MAX", 0.0);
            role.unknown = matchesOf (node.find ("UNKNOWN"));
            role.when = matchesOf (node.find ("WHEN"));

            if (const auto* map = node.find ("MAP"); map != nullptr && map->isObject())
                for (const auto& [word, number] : map->asObject())
                    if (number.isNumber())
                        role.words.emplace_back (word, number.asNumber());

            if (const auto* format = node.find ("FORMAT"); format != nullptr && format->isString())
            {
                if (format->asString() == "h:mm")
                    role.hoursMinutes = true;
                else
                    warnings.push_back ("WATCH: the role " + what + " has a FORMAT not read: " + format->asString());
            }

            if (role.index < 0)
            {
                warnings.push_back ("WATCH: the role " + what + " has an INDEX below nought");
                return std::nullopt;
            }

            return role;
        }

        Roles rolesOf (const json::Value& node, const std::string& where, std::vector<std::string>& warnings)
        {
            Roles roles;
            if (! node.isObject())
            {
                warnings.push_back ("WATCH: " + where + "'s ROLES is not an object");
                return roles;
            }

            for (const auto& [name, value] : node.asObject())
            {
                const auto what = where + "/" + name;

                if (name == "rf")
                {
                    if (value.isArray())
                        for (const auto& antenna : value.asArray())
                        {
                            if (auto role = roleOf (antenna, what, warnings))
                                roles.rf.push_back (std::move (*role));
                        }
                    else if (auto role = roleOf (value, what, warnings))
                        roles.rf.push_back (std::move (*role));

                    continue;
                }

                std::optional<Role>* slot = name == "name"           ? &roles.name
                                          : name == "batteryPercent" ? &roles.batteryPercent
                                          : name == "batteryMinutes" ? &roles.batteryMinutes
                                          : name == "batteryBars"    ? &roles.batteryBars
                                          : name == "batteryLow"     ? &roles.batteryLow
                                          : name == "audio"          ? &roles.audio
                                          : name == "packMute"       ? &roles.packMute
                                          : name == "rxMute"         ? &roles.rxMute
                                          : name == "interference"   ? &roles.interference
                                          : name == "noPack"         ? &roles.noPack
                                                                     : nullptr;
                if (slot == nullptr)
                {
                    warnings.push_back ("WATCH: " + what + " is no role Go.dot reads");
                    continue;
                }

                *slot = roleOf (value, what, warnings);
            }

            return roles;
        }

        const osc::Value* argument (const osc::Values* values, int index)
        {
            if (values == nullptr || index < 0 || static_cast<std::size_t> (index) >= values->size())
                return nullptr;

            return &(*values)[static_cast<std::size_t> (index)];
        }

        bool unknown (const Role& role, const osc::Value& v)
        {
            return std::any_of (role.unknown.begin(), role.unknown.end(), [&v] (const Match& m) { return m.matches (v); });
        }

        //  A role's number: MAP for words, h:mm, a number's own; then SCALE and OFFSET. Nothing guessed.
        std::optional<double> numberOf (const Role& role, const osc::Value& v)
        {
            if (unknown (role, v))
                return std::nullopt;

            std::optional<double> raw;
            if (v.isString())
            {
                const auto& text = v.getString();
                for (const auto& [word, number] : role.words)
                    if (word == text)
                        raw = number;

                if (! raw && role.hoursMinutes)
                    raw = hoursAndMinutes (text);
            }
            else if (v.isNumber())
                raw = v.asDouble();
            else if (v.isBool())
                raw = v.getBool() ? 1.0 : 0.0;

            if (! raw || ! std::isfinite (*raw))
                return std::nullopt;

            return *raw * role.scale + role.offset;
        }

        struct Heard
        {
            const Lookup& lookup;
            const std::string& base;
            std::int64_t newest = -1;

            const osc::Value* at (const Role& role)
            {
                const auto [values, tick] = lookup (base + role.path);
                if (values == nullptr)
                    return nullptr;

                newest = std::max (newest, tick);
                return argument (values, role.index);
            }

            //  A flag looks at every argument for its WHEN: a warning list is one string each.
            std::optional<bool> flag (const Role& role)
            {
                const auto [values, tick] = lookup (base + role.path);
                if (values == nullptr)
                    return std::nullopt;

                newest = std::max (newest, tick);

                if (! role.when.empty())
                {
                    for (const auto& v : *values)
                        for (const auto& m : role.when)
                            if (m.matches (v))
                                return true;

                    return false;
                }

                const auto* v = argument (values, role.index);
                if (v == nullptr || unknown (role, *v))
                    return std::nullopt;

                if (v->isBool())   return v->getBool();
                if (v->isNumber()) return ! exactly (v->asDouble(), 0.0);

                return std::nullopt;
            }

            std::optional<double> number (const Role& role)
            {
                const auto* v = at (role);
                return v != nullptr ? numberOf (role, *v) : std::nullopt;
            }
        };
    }

    bool Match::matches (const osc::Value& heard) const
    {
        if (isNumber)
        {
            if (heard.isNumber()) return exactly (heard.asDouble(), number);
            if (heard.isBool())   return exactly (heard.getBool() ? 1.0 : 0.0, number);
            return false;
        }

        return heard.isString() && heard.getString() == text;
    }

    bool Roles::empty() const noexcept
    {
        return ! name && ! batteryPercent && ! batteryMinutes && ! batteryBars && ! batteryLow && ! audio && ! packMute
            && ! rxMute
            && ! interference && ! noPack && rf.empty();
    }

    std::vector<std::string> Roles::addresses (const std::string& base) const
    {
        std::vector<std::string> out;
        const auto add = [&] (const std::optional<Role>& r) { if (r) out.push_back (base + r->path); };

        add (name); add (batteryPercent); add (batteryMinutes); add (batteryBars); add (batteryLow);
        add (audio); add (packMute); add (rxMute); add (interference); add (noPack);
        for (const auto& r : rf)
            out.push_back (base + r.path);

        std::sort (out.begin(), out.end());
        out.erase (std::unique (out.begin(), out.end()), out.end());
        return out;
    }

    Map parse (const json::Value& watch, std::vector<std::string>& warnings)
    {
        Map map;
        if (! watch.isObject())
        {
            warnings.push_back ("WATCH is not an object");
            return map;
        }

        if (const auto* t = watch.find ("THRESHOLDS"); t != nullptr && t->isObject())
        {
            map.thresholds.batteryPercent = numberOr (*t, "BATTERY_PERCENT", map.thresholds.batteryPercent);
            map.thresholds.batteryMinutes = numberOr (*t, "BATTERY_MINUTES", map.thresholds.batteryMinutes);
            map.thresholds.rfDbm = numberOr (*t, "RF_DBM", map.thresholds.rfDbm);
            map.thresholds.silentSeconds = numberOr (*t, "SILENT_SECONDS", map.thresholds.silentSeconds);
        }

        if (const auto* channels = watch.find ("CHANNELS"); channels != nullptr)
        {
            if (! channels->isArray())
                warnings.push_back ("WATCH: CHANNELS is not a list");
            else
                for (const auto& entry : channels->asArray())
                {
                    const auto* key = entry.isObject() ? entry.find ("KEY") : nullptr;
                    const auto* roles = entry.isObject() ? entry.find ("ROLES") : nullptr;
                    if (key == nullptr || ! key->isString() || key->asString().empty() || roles == nullptr)
                    {
                        warnings.push_back ("WATCH: a channel needs a KEY and its ROLES");
                        continue;
                    }

                    const auto& k = key->asString();
                    if (std::any_of (map.channels.begin(), map.channels.end(), [&k] (const Channel& c) { return c.key == k; }))
                    {
                        warnings.push_back ("WATCH: the channel " + k + " is named twice");
                        continue;
                    }

                    map.channels.push_back ({ k, rolesOf (*roles, "channel " + k, warnings) });
                }
        }

        if (const auto* collection = watch.find ("COLLECTION"); collection != nullptr)
        {
            const auto* path = collection->isObject() ? collection->find ("PATH") : nullptr;
            const auto* roles = collection->isObject() ? collection->find ("ROLES") : nullptr;
            if (path == nullptr || ! path->isString() || path->asString().empty() || roles == nullptr)
                warnings.push_back ("WATCH: COLLECTION needs a PATH and its ROLES");
            else
            {
                map.collection = path->asString();
                map.element = rolesOf (*roles, "the collection", warnings);

                //  An element's role is a path inside it: one written from its root would be read twice over.
                const auto fix = [] (std::optional<Role>& r) { if (r && r->path.front() != '/') r->path = "/" + r->path; };
                fix (map.element.name); fix (map.element.batteryPercent); fix (map.element.batteryMinutes);
                fix (map.element.batteryBars); fix (map.element.batteryLow); fix (map.element.audio);
                fix (map.element.packMute); fix (map.element.rxMute); fix (map.element.interference); fix (map.element.noPack);
                for (auto& r : map.element.rf)
                    if (r.path.front() != '/')
                        r.path = "/" + r.path;
            }
        }

        return map;
    }

    Reading read (const Roles& roles, const std::string& base, const Lookup& lookup)
    {
        Reading out;
        Heard heard { lookup, base };

        if (roles.name)
            if (const auto* v = heard.at (*roles.name); v != nullptr && v->isString() && ! unknown (*roles.name, *v))
                out.name = v->getString();

        if (roles.batteryPercent) out.batteryPercent = heard.number (*roles.batteryPercent);
        if (roles.batteryMinutes) out.batteryMinutes = heard.number (*roles.batteryMinutes);
        if (roles.batteryBars)
        {
            out.batteryBars = heard.number (*roles.batteryBars);
            out.batteryBarsMax = roles.batteryBars->max;
        }
        if (roles.audio)        out.audio = heard.number (*roles.audio);
        if (roles.batteryLow)   out.batteryLow = heard.flag (*roles.batteryLow);
        if (roles.packMute)     out.packMute = heard.flag (*roles.packMute);
        if (roles.rxMute)
        {
            out.rxMute = heard.flag (*roles.rxMute);
            out.rxMuteAddress = base + roles.rxMute->path;
        }
        if (roles.interference) out.interference = heard.flag (*roles.interference);
        if (roles.noPack)       out.noPack = heard.flag (*roles.noPack);

        for (const auto& antenna : roles.rf)
            out.rf.push_back (heard.number (antenna));

        out.heardTick = heard.newest;
        return out;
    }

    bool same (const Reading& a, const Reading& b) noexcept
    {
        if (a.rf.size() != b.rf.size())
            return false;
        for (std::size_t i = 0; i < a.rf.size(); ++i)
            if (! exactly (a.rf[i], b.rf[i]))
                return false;

        return a.name == b.name && exactly (a.batteryPercent, b.batteryPercent)
            && exactly (a.batteryMinutes, b.batteryMinutes) && exactly (a.batteryBars, b.batteryBars)
            && exactly (a.batteryBarsMax, b.batteryBarsMax) && a.batteryLow == b.batteryLow
            && exactly (a.audio, b.audio) && a.packMute == b.packMute && a.rxMute == b.rxMute
            && a.rxMuteAddress == b.rxMuteAddress && a.interference == b.interference
            && a.noPack == b.noPack && a.heardTick == b.heardTick;
    }

    bool same (const Thresholds& a, const Thresholds& b) noexcept
    {
        return exactly (a.batteryPercent, b.batteryPercent) && exactly (a.batteryMinutes, b.batteryMinutes)
            && exactly (a.rfDbm, b.rfDbm) && exactly (a.silentSeconds, b.silentSeconds);
    }

    std::optional<double> hoursAndMinutes (const std::string& text)
    {
        const auto colon = text.find (':');
        if (colon == std::string::npos || colon == 0 || colon + 1 >= text.size())
            return std::nullopt;

        double hours = 0.0, minutes = 0.0;
        for (std::size_t i = 0; i < colon; ++i)
        {
            if (text[i] < '0' || text[i] > '9')
                return std::nullopt;
            hours = hours * 10.0 + (text[i] - '0');
        }
        for (std::size_t i = colon + 1; i < text.size(); ++i)
        {
            if (text[i] < '0' || text[i] > '9')
                return std::nullopt;
            minutes = minutes * 10.0 + (text[i] - '0');
        }

        return hours * 60.0 + minutes;
    }
}
