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

#include <wfg/engine/midi/MidiService.h>

#include <juce_core/juce_core.h>

#if defined (_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <setupapi.h>
 #include <cfgmgr32.h>
 #include <objbase.h>
 #include <shellapi.h>
#endif

#include <algorithm>
#include <thread>
#include <utility>

namespace wfg::midi
{
    ServiceRestart::ServiceRestart (Work workToDo)
        : work (workToDo ? std::move (workToDo) : Work ([] { return restartMidiService(); })),
          state (std::make_shared<std::atomic<int>> (0)),
          here (std::make_shared<std::atomic<bool>> (true))
    {
    }

    ServiceRestart::~ServiceRestart()
    {
        //  Said, and not waited for: the thread, if there is one, finds this false and touches nothing.
        here->store (false);
    }

    bool ServiceRestart::ask (std::function<void()> then)
    {
        //  One at a time, and a finished one may be asked again.
        auto was = state->load();

        if (was == 1 || ! state->compare_exchange_strong (was, 1))
            return false;

        std::thread ([doIt = work, said = state, alive = here, after = std::move (then)]
                     {
                         const auto done = doIt();
                         said->store (done ? 2 : 3);

                         if (done && alive->load() && after)
                             after();
                     }).detach();

        return true;
    }

    std::string ServiceRestart::word() const
    {
        switch (state->load (std::memory_order_relaxed))
        {
            case 1:  return "restarting";
            case 2:  return "done";
            case 3:  return "refused";
            default: return {};
        }
    }

   #if defined (_WIN32)
    namespace
    {
        //  GUID_DEVCLASS_MEDIA, written out rather than defined through <initguid.h> here.
        const GUID soundClass { 0x4d36e96c, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

        bool serviceInstalled()
        {
            const auto manager = ::OpenSCManagerW (nullptr, nullptr, SC_MANAGER_CONNECT);

            if (manager == nullptr)
                return false;

            const auto service = ::OpenServiceW (manager, L"midisrv", SERVICE_QUERY_STATUS);
            const auto installed = service != nullptr;

            if (service != nullptr)
                ::CloseServiceHandle (service);

            ::CloseServiceHandle (manager);
            return installed;
        }

        std::string propertyOf (HDEVINFO devices, SP_DEVINFO_DATA& device, DWORD property)
        {
            wchar_t buffer[512] {};
            DWORD type = 0;

            if (! ::SetupDiGetDeviceRegistryPropertyW (devices, &device, property, &type,
                                                       reinterpret_cast<BYTE*> (buffer), sizeof (buffer) - sizeof (wchar_t),
                                                       nullptr)
                  || type != REG_SZ)
                return {};

            return juce::String (buffer).trim().toStdString();
        }
    }
   #endif

    std::vector<std::string> pluggedSoundDevices()
    {
        std::vector<std::string> names;

       #if defined (_WIN32)
        if (! serviceInstalled())
            return names;

        const auto devices = ::SetupDiGetClassDevsW (&soundClass, L"USB", nullptr, DIGCF_PRESENT);

        if (devices == INVALID_HANDLE_VALUE)
            return names;

        SP_DEVINFO_DATA device {};
        device.cbSize = sizeof (device);

        for (DWORD at = 0; ::SetupDiEnumDeviceInfo (devices, at, &device); ++at)
        {
            ULONG status = 0, problem = 0;

            //  Working: started, and nothing wrong with it.
            if (::CM_Get_DevNode_Status (&status, &problem, device.DevInst, 0) != CR_SUCCESS
                  || (status & DN_STARTED) == 0 || problem != 0)
                continue;

            auto name = propertyOf (devices, device, SPDRP_FRIENDLYNAME);

            if (name.empty())
                name = propertyOf (devices, device, SPDRP_DEVICEDESC);

            if (! name.empty() && std::find (names.begin(), names.end(), name) == names.end())
                names.push_back (name);
        }

        ::SetupDiDestroyDeviceInfoList (devices);
       #endif

        return names;
    }

    std::vector<std::string> stuckAmong (const std::vector<std::string>& wanted,
                                         const std::vector<std::string>& plugged)
    {
        std::vector<std::string> stuck;

        for (const auto& device : plugged)
        {
            const auto name = juce::String (device).trim();

            if (name.length() < 2)
                continue;

            for (const auto& want : wanted)
                if (juce::String (want).containsIgnoreCase (name))
                {
                    if (std::find (stuck.begin(), stuck.end(), device) == stuck.end())
                        stuck.push_back (device);

                    break;
                }
        }

        return stuck;
    }

    std::string stuckSentence (const std::string& device)
    {
        return "the " + device + " is plugged in and Windows sees it, but Windows' MIDI service gives it no port:"
               " the service is stuck and wants restarting";
    }

    bool restartMidiService()
    {
       #if defined (_WIN32)
        const auto com = ::CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

        SHELLEXECUTEINFOW run {};
        run.cbSize = sizeof (run);
        run.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        run.lpVerb = L"runas";
        run.lpFile = L"powershell.exe";
        run.lpParameters = L"-NoProfile -NonInteractive -WindowStyle Hidden -Command \"Restart-Service midisrv -Force\"";
        run.nShow = SW_HIDE;

        auto done = false;

        //  Refused at Windows' prompt, it answers false here: nothing was started.
        if (::ShellExecuteExW (&run) && run.hProcess != nullptr)
        {
            if (::WaitForSingleObject (run.hProcess, 60000) == WAIT_OBJECT_0)
            {
                DWORD code = 1;
                done = ::GetExitCodeProcess (run.hProcess, &code) && code == 0;
            }

            ::CloseHandle (run.hProcess);
        }

        if (SUCCEEDED (com))
            ::CoUninitialize();

        return done;
       #else
        return false;
       #endif
    }
}
