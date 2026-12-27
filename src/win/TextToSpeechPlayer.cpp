// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "TextToSpeechPlayer.h"
#include "AudioMixer.h"

#include <windows.h>
#include <sapi.h>
#include <wrl/client.h>

#ifdef NURCADE_HAS_SHERPA_ONNX_TTS
#include <sherpa-onnx/c-api/c-api.h>
#endif

#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <sstream>
#include <stop_token>
#include <thread>
#include <utility>

namespace {
using Microsoft::WRL::ComPtr;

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

std::wstring utf8ToWide(const std::string& text)
{
    if (text.empty()) {
        return {};
    }

    auto needed = MultiByteToWideChar(
        CP_UTF8,
        MB_ERR_INVALID_CHARS,
        text.c_str(),
        -1,
        nullptr,
        0);

    auto codePage = CP_UTF8;
    auto flags = MB_ERR_INVALID_CHARS;

    if (needed == 0) {
        needed = MultiByteToWideChar(
            CP_ACP,
            0,
            text.c_str(),
            -1,
            nullptr,
            0);
        codePage = CP_ACP;
        flags = 0;
    }

    if (needed <= 0) {
        return {};
    }

    std::wstring result(static_cast<size_t>(needed), L'\0');
	const auto written = MultiByteToWideChar(
		codePage,
		flags,
		text.c_str(),
		-1,
		&result[0],
		needed);

    if (written == 0) {
        return {};
    }

    if (!result.empty() && result.back() == L'\0') {
        result.pop_back();
    }

    return result;
}

std::wstring escapeXml(const std::wstring& text)
{
    std::wstring result;
    for (const auto character : text) {
        switch (character) {
        case L'&': result += L"&amp;"; break;
        case L'<': result += L"&lt;"; break;
        case L'>': result += L"&gt;"; break;
        default: result += character;
        }
    }
    return result;
}

std::string wideToUtf8(const std::wstring& text)
{
    if (text.empty()) {
        return {};
    }

    const auto needed = WideCharToMultiByte(
        CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }

    std::string result(static_cast<size_t>(needed), '\0');
    if (WideCharToMultiByte(
        CP_UTF8, 0, text.c_str(), -1, result.data(), needed, nullptr, nullptr) == 0) {
        return {};
    }
    if (!result.empty() && result.back() == '\0') {
        result.pop_back();
    }
    return result;
}

std::string executableDirectory()
{
    std::wstring path(MAX_PATH, L'\0');
    const auto written = GetModuleFileNameW(nullptr, path.data(), MAX_PATH);
    if (written == 0 || written >= MAX_PATH) {
        return {};
    }
    path.resize(written);
    const auto slash = path.find_last_of(L"/\\");
    if (slash == std::wstring::npos) {
        return {};
    }
    return wideToUtf8(path.substr(0, slash + 1));
}

std::string environmentValue(const char* name)
{
    const auto needed = GetEnvironmentVariableA(name, nullptr, 0);
    if (needed == 0) {
        return {};
    }

    std::string value(static_cast<size_t>(needed), '\0');
    const auto written = GetEnvironmentVariableA(name, value.data(), needed);
    if (written == 0 || written >= needed) {
        return {};
    }
    value.resize(written);
    return value;
}

bool fileExists(const std::string& path) noexcept
{
    return !path.empty()
        && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
}

// Creating the voice and preparing a sentence take a moment, so a thread does both.
struct TextToSpeechPlayer::Impl {
    struct Request {
        std::string text;
        Voice voice = Voice::Guide;
        std::stop_token stop;
    };

    std::mutex mutex;
    std::condition_variable_any wake;
    std::optional<Request> next; // A newer text replaces the one that waits.
    bool silence = false; // The Windows voice has to stop.
    std::stop_source utterance; // The latest text, from waiting to spoken.
    std::string backend = "AUTO";
    std::string error; // Of an earlier text.

    // Used only by the thread.
    ComPtr<ISpVoice> voice;
    std::string diagnostic;
#ifdef NURCADE_HAS_SHERPA_ONNX_TTS
    const SherpaOnnxOfflineTts* neuralVoice = nullptr;
    bool neuralChecked = false;
#endif

    std::jthread thread;

    void run(std::stop_token quit);
    void speak(const Request& request);
    bool ensureWindowsVoice(std::string& problem);
    bool ensureNeuralVoice();
    bool speakNeural(const Request& request);
};

TextToSpeechPlayer::TextToSpeechPlayer()
    : m_impl(std::make_unique<Impl>())
{
}

TextToSpeechPlayer::~TextToSpeechPlayer()
{
    stop();
    m_impl->thread = {}; // Ends the thread and waits for it.
}

void TextToSpeechPlayer::Impl::run(std::stop_token quit)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); // The game comes first.
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ensureNeuralVoice();
    for (;;) {
        std::optional<Request> request;
        bool quiet = false;
        {
            std::unique_lock lock(mutex);
            if (!wake.wait(lock, quit, [this] { return next.has_value() || silence; })) {
                break;
            }
            request = std::exchange(next, std::nullopt);
            quiet = std::exchange(silence, false);
        }
        if (quiet && voice) {
            voice->Speak(L"", SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
        }
        if (request && !request->stop.stop_requested()) {
            speak(*request);
        }
    }
#ifdef NURCADE_HAS_SHERPA_ONNX_TTS
    if (neuralVoice != nullptr) {
        SherpaOnnxDestroyOfflineTts(neuralVoice);
        neuralVoice = nullptr;
    }
#endif
    voice.Reset();
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
}

void TextToSpeechPlayer::Impl::speak(const Request& request)
{
    const auto report = [this](const char* name, std::string problem = {}) {
        std::lock_guard lock(mutex);
        if (name != nullptr) {
            backend = name;
        }
        error = std::move(problem);
    };
    if (speakNeural(request)) {
        report("SHERPA");
        return;
    }
    OutputDebugStringA(("nuRCADE TTS sherpa-onnx fallback: " + diagnostic + "\n").c_str());

    auto text = utf8ToWide(request.text);
    std::string problem;
    if (text.empty()) {
        return;
    }
    // From -10 to 10: ten steps are about an octave.
    const auto pitch = std::lround(10.0 * std::log2(voiceStyle(request.voice).pitch));
    text = L"<pitch absmiddle=\"" + std::to_wstring(pitch) + L"\">" + escapeXml(text) + L"</pitch>";
    if (!ensureWindowsVoice(problem)) {
        report(nullptr, problem);
        return;
    }
    const auto result = voice->Speak(text.c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_XML, nullptr);
    if (FAILED(result)) {
        report(nullptr, "Could not speak event message: " + hresultText(result));
        return;
    }
    report("SAPI");
}

bool TextToSpeechPlayer::Impl::ensureWindowsVoice(std::string& problem)
{
    if (voice) {
        return true;
    }
    const auto result = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voice));
    if (FAILED(result) || !voice) {
        problem = "Could not create the Windows text-to-speech voice: " + hresultText(result);
        return false;
    }
    return true;
}

bool TextToSpeechPlayer::Impl::ensureNeuralVoice()
{
#ifndef NURCADE_HAS_SHERPA_ONNX_TTS
    diagnostic = "sherpa-onnx was not enabled at build time.";
    return false;
#else
    if (neuralChecked) {
        return neuralVoice != nullptr;
    }

    neuralChecked = true;
    const auto defaultModelDirectory = executableDirectory() + "tts-model\\";
    auto model = environmentValue("NURCADE_TTS_MODEL");
    auto tokens = environmentValue("NURCADE_TTS_TOKENS");
    auto dataDir = environmentValue("NURCADE_TTS_DATA_DIR");
    const auto lexicon = environmentValue("NURCADE_TTS_LEXICON");
    if (model.empty()) {
        model = defaultModelDirectory + "en_GB-alan-medium.onnx";
    }
    if (tokens.empty()) {
        tokens = defaultModelDirectory + "tokens.txt";
    }
    if (dataDir.empty() && lexicon.empty()) {
        dataDir = defaultModelDirectory + "espeak-ng-data";
    }
    if (!fileExists(model) || !fileExists(tokens)
        || (!fileExists(dataDir) && !fileExists(lexicon))) {
        diagnostic = "sherpa-onnx TTS assets were not found. Expected model '"
            + model + "', tokens '" + tokens + "', and espeak data or lexicon under '"
            + defaultModelDirectory + "'.";
        return false;
    }

    SherpaOnnxOfflineTtsConfig config{};
    config.model.vits.model = model.c_str();
    config.model.vits.tokens = tokens.c_str();
    config.model.vits.data_dir = dataDir.empty() ? nullptr : dataDir.c_str();
    config.model.vits.lexicon = lexicon.empty() ? nullptr : lexicon.c_str();
    config.model.vits.noise_scale = 0.667f;
    config.model.vits.noise_scale_w = 0.8f;
    config.model.vits.length_scale = 1.0f;
    config.model.num_threads = 2;
    config.model.provider = "cpu";
    config.max_num_sentences = 1;
    neuralVoice = SherpaOnnxCreateOfflineTts(&config);
    if (neuralVoice == nullptr) {
        diagnostic = "sherpa-onnx could not create the offline TTS engine.";
        return false;
    }

    return true;
#endif
}

bool TextToSpeechPlayer::Impl::speakNeural(const Request& request)
{
#ifndef NURCADE_HAS_SHERPA_ONNX_TTS
    (void)request;
    diagnostic = "sherpa-onnx was not enabled at build time.";
    return false;
#else
    if (!ensureNeuralVoice()) {
        return false;
    }

    SherpaOnnxGenerationConfig config{};
    config.silence_scale = 0.2f;
    const auto style = voiceStyle(request.voice);
    config.speed = static_cast<float>(style.modelSpeed());
    // Gives up when a newer text has arrived.
    const auto goOn = [](const float*, int32_t, float, void* stop) -> int32_t {
        return !static_cast<const std::stop_token*>(stop)->stop_requested();
    };
    const auto* audio = SherpaOnnxOfflineTtsGenerateWithConfig(
        neuralVoice, request.text.c_str(), &config, goOn, const_cast<std::stop_token*>(&request.stop));
    auto sound = std::make_shared<PcmSound>();
    if (audio != nullptr && audio->samples != nullptr && audio->n > 0) {
        sound->channels = 1;
        sound->sampleRate = style.playbackRate(audio->sample_rate);
        const auto samples = shapeVoice({ audio->samples, static_cast<std::size_t>(audio->n) }, sound->sampleRate, style);
        sound->bytes.resize(samples.size() * sizeof(short));
        std::memcpy(sound->bytes.data(), samples.data(), sound->bytes.size());
    }
    if (audio != nullptr) {
        SherpaOnnxDestroyOfflineTtsGeneratedAudio(audio);
    }
    if (request.stop.stop_requested()) {
        return true;
    }
    if (sound->bytes.empty()) {
        diagnostic = "sherpa-onnx generated no audio samples.";
        return false;
    }
    return AudioMixer::instance().playEffect(std::move(sound), 100, request.stop, &diagnostic);
#endif
}

void TextToSpeechPlayer::prepare()
{
    if (!m_impl->thread.joinable()) {
        m_impl->thread = std::jthread([impl = m_impl.get()](std::stop_token quit) { impl->run(quit); });
    }
}

bool TextToSpeechPlayer::speak(const std::string& text, Voice voice, std::string* error)
{
    if (text.empty()) {
        return true;
    }
    std::string problem;
    {
        std::lock_guard lock(m_impl->mutex);
        m_impl->utterance.request_stop();
        m_impl->utterance = {};
        m_impl->next = Impl::Request{ text, voice, m_impl->utterance.get_token() };
        problem = std::exchange(m_impl->error, {});
    }
    prepare();
    m_impl->wake.notify_one();
    if (!problem.empty() && error != nullptr) {
        *error = problem;
    }
    return problem.empty();
}

std::string TextToSpeechPlayer::backendName() const
{
    std::lock_guard lock(m_impl->mutex);
    return m_impl->backend;
}

void TextToSpeechPlayer::stop() noexcept
{
    {
        std::lock_guard lock(m_impl->mutex);
        m_impl->utterance.request_stop();
        m_impl->next.reset();
        m_impl->silence = true;
    }
    m_impl->wake.notify_one();
}
