// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SoundFile.h"
#include "OggVorbisDecoder.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <mutex>
#include <sstream>

namespace {
using Microsoft::WRL::ComPtr;

std::string lowerExtension(const std::string& path)
{
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos) {
        return {};
    }

    auto extension = path.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return extension;
}

bool isOggExtension(const std::string& extension) noexcept
{
    return extension == ".ogg" || extension == ".oga";
}

std::string hresultText(HRESULT result)
{
    char text[256] = { 0 };
    const auto length = FormatMessageA(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        static_cast<DWORD>(result),
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        text,
        sizeof(text),
        nullptr);

    if (length > 0) {
        return text;
    }

    std::ostringstream stream;
    stream << "HRESULT 0x" << std::hex << static_cast<unsigned long>(result);
    return stream.str();
}

std::wstring widenPath(const std::string& path)
{
    auto codePage = CP_UTF8;
    auto length = MultiByteToWideChar(
        codePage, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (length == 0) {
        codePage = CP_ACP;
        length = MultiByteToWideChar(
            codePage, 0, path.c_str(), -1, nullptr, 0);
    }

    if (length <= 0) {
        return {};
    }

    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(
        codePage,
        codePage == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0,
        path.c_str(),
        -1,
        &wide[0],
        length);
    if (!wide.empty() && wide.back() == L'\0') {
        wide.pop_back();
    }
    return wide;
}

bool ensureMediaFoundationStarted(std::string* error)
{
    static const HRESULT startupResult = MFStartup(MF_VERSION);
    if (SUCCEEDED(startupResult)) {
        return true;
    }

    if (error != nullptr) {
        *error = "Could not start Media Foundation: " + hresultText(startupResult);
    }
    return false;
}

bool decodePcmWithMediaFoundation(
    const std::string& path,
    PcmSound& sound,
    std::string* error)
{
    if (!ensureMediaFoundationStarted(error)) {
        return false;
    }

    const auto coinitResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto shouldUninitialize =
        SUCCEEDED(coinitResult) && coinitResult != RPC_E_CHANGED_MODE;
    if (FAILED(coinitResult) && coinitResult != RPC_E_CHANGED_MODE) {
        if (error != nullptr) {
            *error = "Could not initialize COM for audio decoding: "
                + hresultText(coinitResult);
        }
        return false;
    }

    const auto cleanupCom = [shouldUninitialize]() {
        if (shouldUninitialize) {
            CoUninitialize();
        }
    };

    const auto widePath = widenPath(path);
    if (widePath.empty()) {
        if (error != nullptr) {
            *error = "Could not convert sound effect path to UTF-16: " + path;
        }
        cleanupCom();
        return false;
    }

    ComPtr<IMFSourceReader> reader;
    auto result = MFCreateSourceReaderFromURL(widePath.c_str(), nullptr, &reader);
    if (FAILED(result)) {
        if (error != nullptr) {
            *error = "Could not open sound effect with Media Foundation: "
                + hresultText(result);
        }
        cleanupCom();
        return false;
    }

    reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    result = reader->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    if (FAILED(result)) {
        if (error != nullptr) {
            *error = "Could not select audio stream: " + hresultText(result);
        }
        cleanupCom();
        return false;
    }

    ComPtr<IMFMediaType> outputType;
    result = MFCreateMediaType(&outputType);
    if (FAILED(result)) {
        if (error != nullptr) {
            *error = "Could not create audio output type: " + hresultText(result);
        }
        cleanupCom();
        return false;
    }

    outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    outputType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    result = reader->SetCurrentMediaType(
        MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, outputType.Get());
    if (FAILED(result)) {
        if (error != nullptr) {
            *error = "Could not request PCM sound effect output: "
                + hresultText(result);
        }
        cleanupCom();
        return false;
    }

    ComPtr<IMFMediaType> currentType;
    result = reader->GetCurrentMediaType(
        MF_SOURCE_READER_FIRST_AUDIO_STREAM, &currentType);
    if (FAILED(result)) {
        if (error != nullptr) {
            *error = "Could not inspect decoded audio format: "
                + hresultText(result);
        }
        cleanupCom();
        return false;
    }

    UINT32 channels = 0;
    UINT32 sampleRate = 0;
    UINT32 bitsPerSample = 16;
    currentType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    currentType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
    currentType->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bitsPerSample);

    if (channels == 0 || sampleRate == 0 || bitsPerSample == 0) {
        if (error != nullptr) {
            *error = "Decoded audio format is invalid.";
        }
        cleanupCom();
        return false;
    }

    sound.channels = static_cast<int>(channels);
    sound.sampleRate = static_cast<int>(sampleRate);
    sound.bitsPerSample = static_cast<int>(bitsPerSample);

    auto& bytes = sound.bytes;
    bytes.clear();
    for (;;) {
        DWORD flags = 0;
        ComPtr<IMFSample> sample;
        result = reader->ReadSample(
            MF_SOURCE_READER_FIRST_AUDIO_STREAM,
            0,
            nullptr,
            &flags,
            nullptr,
            &sample);

        if (FAILED(result)) {
            if (error != nullptr) {
                *error = "Could not read decoded audio sample: "
                    + hresultText(result);
            }
            cleanupCom();
            return false;
        }

        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) {
            break;
        }

        if (sample == nullptr) {
            continue;
        }

        ComPtr<IMFMediaBuffer> buffer;
        result = sample->ConvertToContiguousBuffer(&buffer);
        if (FAILED(result)) {
            if (error != nullptr) {
                *error = "Could not flatten decoded audio sample: "
                    + hresultText(result);
            }
            cleanupCom();
            return false;
        }

        BYTE* data = nullptr;
        DWORD maxLength = 0;
        DWORD currentLength = 0;
        result = buffer->Lock(&data, &maxLength, &currentLength);
        if (FAILED(result)) {
            if (error != nullptr) {
                *error = "Could not lock decoded audio sample: "
                    + hresultText(result);
            }
            cleanupCom();
            return false;
        }

        bytes.insert(bytes.end(), data, data + currentLength);
        buffer->Unlock();
    }

    cleanupCom();

    if (bytes.empty()) {
        if (error != nullptr) {
            *error = "Decoded sound effect is empty: " + path;
        }
        return false;
    }

    return true;
}

bool decodeVorbis(const std::string& path, PcmSound& sound, std::string* error)
{
    std::vector<short> samples;
    if (!decodeVorbisFile(path, samples, sound.channels, sound.sampleRate, error) || samples.empty()) {
        return false;
    }
    sound.bytes.resize(samples.size() * sizeof(short));
    std::memcpy(sound.bytes.data(), samples.data(), sound.bytes.size());
    return true;
}
}

std::shared_ptr<const PcmSound> loadSoundFile(const std::string& path, std::string* error)
{
    static std::mutex mutex;
    static std::map<std::string, std::shared_ptr<const PcmSound>> cache;
    {
        std::lock_guard lock(mutex);
        if (const auto item = cache.find(path); item != cache.end()) {
            return item->second;
        }
    }
    auto sound = std::make_shared<PcmSound>();
    const auto decoded = isOggExtension(lowerExtension(path))
        ? decodeVorbis(path, *sound, error)
        : decodePcmWithMediaFoundation(path, *sound, error);
    if (!decoded) {
        return nullptr;
    }
    std::lock_guard lock(mutex);
    return cache.try_emplace(path, std::move(sound)).first->second;
}

bool isSampledSoundFile(const std::string& path)
{
    const auto extension = lowerExtension(path);
    return extension != ".mid" && extension != ".midi";
}
