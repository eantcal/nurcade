// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "AudioSession.h"

#include <windows.h>
#include <mmsystem.h>

#include <fstream>
#include <string>

void restoreProgramVolume(const std::filesystem::path& settingsDirectory)
{
    char program[MAX_PATH]{};
    if (GetModuleFileNameA(nullptr, program, MAX_PATH) == 0) {
        return;
    }
    const auto list = settingsDirectory / "volume-restored.txt";
    {
        std::ifstream input(list);
        for (std::string line; std::getline(input, line);) {
            if (line == program) {
                return;
            }
        }
    }
    WAVEFORMATEX format{ WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    HWAVEOUT device = nullptr;
    if (waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        return;
    }
    if (waveOutSetVolume(device, 0xFFFFFFFF) == MMSYSERR_NOERROR) {
        std::ofstream(list, std::ios::app) << program << '\n';
    }
    waveOutClose(device);
}
