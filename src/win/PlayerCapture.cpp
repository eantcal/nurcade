// Part of nuRCADE. Licensed under the MIT License, see COPYING.
#define NOMINMAX
#include "PlayerCapture.h"

#include "Language.h"
#include "WideText.h"
#include "FrameBuffer.h"
#include "GifWriter.h"
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <optional>
#include <string>

namespace {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

void check(HRESULT hr)
{
    if (FAILED(hr)) throw hr;
}

// The known Pictures folder may be in OneDrive, which would upload every capture.
fs::path localPictures(const std::wstring& name)
{
    PWSTR folder = nullptr;
    const auto hr = SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DEFAULT, nullptr, &folder);
    const fs::path profile(SUCCEEDED(hr) ? folder : L"");
    CoTaskMemFree(folder);
    check(hr);
    return profile / L"Pictures" / name;
}

fs::path capturePath(const fs::path& folder, const std::wstring& prefix, bool gif)
{
    const auto path = folder.empty() ? localPictures(prefix) : folder;
    fs::create_directories(path);
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t name[40];
    swprintf_s(name, L"-%04u%02u%02u-%02u%02u%02u-%03u",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    return path / (prefix + name + (gif ? L".gif" : L".png"));
}

// Only publish a complete file. The stream is released before renaming on Windows.
struct Output {
    fs::path path, temp;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    std::ofstream gifFile;
    std::optional<GifWriter> gif;
    UINT width = 0, height = 0;

    ~Output()
    {
        close();
        std::error_code ec;
        if (!temp.empty()) fs::remove(temp, ec);
    }

    void close()
    {
        encoder.Reset();
        stream.Reset();
        gif.reset();
        gifFile.close();
    }

    void open(IWICImagingFactory* factory, const fs::path& folder, const std::wstring& prefix, bool isGif, UINT w, UINT h)
    {
        path = capturePath(folder, prefix, isGif);
        temp = path;
        temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".part";
        width = isGif ? std::min(w, 640u) : w;
        height = std::max(1u, UINT(1ULL * h * width / w));
        if (isGif) {
            gifFile.open(temp, std::ios::binary);
            gif.emplace(gifFile, int(width), int(height));
            checkFile();
            return;
        }
        check(factory->CreateStream(&stream));
        check(stream->InitializeFromFilename(temp.c_str(), GENERIC_WRITE));
        check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
        check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
    }

    void checkFile() const
    {
        if (!gifFile) throw E_FAIL;
    }

    static ComPtr<IWICBitmap> bitmap(IWICImagingFactory* factory, UINT w, UINT h, unsigned* pixels)
    {
        ComPtr<IWICBitmap> result;
        check(factory->CreateBitmapFromMemory(w,h,GUID_WICPixelFormat32bppBGR,
            w*4,w*h*4,reinterpret_cast<BYTE*>(pixels),&result));
        return result;
    }

    void writePhoto(IWICImagingFactory* factory, unsigned* pixels)
    {
        const auto source = bitmap(factory,width,height,pixels);
        ComPtr<IWICBitmapFrameEncode> frame;
        check(encoder->CreateNewFrame(&frame,nullptr));
        check(frame->Initialize(nullptr));
        check(frame->SetSize(width,height));
        auto format = GUID_WICPixelFormat24bppBGR;
        check(frame->SetPixelFormat(&format));
        ComPtr<IWICFormatConverter> converter;
        check(factory->CreateFormatConverter(&converter));
        check(converter->Initialize(source.Get(),format,WICBitmapDitherTypeNone,nullptr,
            0.0,WICBitmapPaletteTypeCustom));
        check(frame->WriteSource(converter.Get(),nullptr));
        check(frame->Commit());
    }

    // The encoder of Windows is too slow for ten dithered frames a second.
    void writeFrame(IWICImagingFactory* factory, UINT w, UINT h, unsigned* pixels, UINT delay)
    {
        auto picture = bitmap(factory,w,h,pixels);
        if (w != width || h != height) {
            ComPtr<IWICBitmapScaler> scaled;
            check(factory->CreateBitmapScaler(&scaled));
            check(scaled->Initialize(picture.Get(),width,height,WICBitmapInterpolationModeFant));
            // The palette and the conversion both read it: scale only once.
            ComPtr<IWICBitmap> reduced;
            check(factory->CreateBitmapFromSource(scaled.Get(),WICBitmapCacheOnLoad,&reduced));
            picture = reduced;
        }
        ComPtr<IWICPalette> palette;
        check(factory->CreatePalette(&palette));
        check(palette->InitializeFromBitmap(picture.Get(),256,FALSE));
        GifWriter::Palette colors{};
        UINT count = 0;
        check(palette->GetColors(UINT(colors.size()),colors.data(),&count));
        ComPtr<IWICFormatConverter> converter;
        check(factory->CreateFormatConverter(&converter));
        // Without dithering, 256 colors turn plain walls into green and purple spots.
        check(converter->Initialize(picture.Get(),GUID_WICPixelFormat8bppIndexed,
            WICBitmapDitherTypeErrorDiffusion,palette.Get(),0.0,WICBitmapPaletteTypeCustom));
        std::vector<BYTE> indices(size_t(width) * height);
        check(converter->CopyPixels(nullptr,width,UINT(indices.size()),indices.data()));
        gif->frame(indices,colors,int(delay));
        checkFile();
    }

    void save()
    {
        if (gif) {
            gif->finish();
            checkFile();
        }
        else {
            check(encoder->Commit());
        }
        close();
        check(HRESULT_FROM_WIN32(MoveFileW(temp.c_str(),path.c_str()) ? ERROR_SUCCESS : GetLastError()));
        temp.clear();
    }
};
}

PlayerCapture::~PlayerCapture() { finish(); }

void PlayerCapture::enqueue(Job job)
{
    if (!m_worker.joinable()) m_worker = std::thread(&PlayerCapture::run,this);
    {
        std::lock_guard lock(m_mutex);
        m_jobs.push_back(std::move(job));
    }
    m_ready.notify_one();
}

void PlayerCapture::recycle(std::vector<unsigned>&& pixels)
{
    std::lock_guard lock(m_mutex);
    if (!pixels.empty() && m_spare.size() < 4) m_spare.push_back(std::move(pixels));
}

void PlayerCapture::toggle()
{
    if (m_started) enqueue({Action::Stop,GetTickCount64(),0,0,{},m_recording});
    m_started = false;
    m_record = !m_record;
    if (m_record) ++m_recording;
    m_next = 0;
}

void PlayerCapture::submit(const FrameBuffer& frame, int width, int height)
{
    if (m_record && m_failedRecording == m_recording) m_record = m_started = false;
    const auto now = GetTickCount64();
    if (!m_photo && (!m_record || now < m_next)) return;
    if (width <= 0 || height <= 0 || UINT(width)>frame.width() || UINT(height)>frame.height()) return;
    std::vector<unsigned> pixels;
    {
        std::lock_guard lock(m_mutex);
        if (m_jobs.size() >= 3) return;
        if (!m_spare.empty()) {
            pixels = std::move(m_spare.back());
            m_spare.pop_back();
        }
    }
    const bool photo = m_photo;
    Job job{photo ? Action::Photo : (m_started ? Action::Frame : Action::Start),
        now,UINT(width),UINT(height),std::move(pixels),m_recording};
    job.pixels.resize(size_t(width)*height);
    for (int y=0;y<height;++y)
        std::copy_n(frame.pixels()+size_t(y)*frame.width(),width,job.pixels.data()+size_t(y)*width);
    enqueue(std::move(job));
    if (photo) m_photo = false;
    else {
        m_started = true;
        m_next = now + 100;
    }
}

void PlayerCapture::finish()
{
    if (!m_worker.joinable()) return;
    if (m_record) toggle();
    {
        std::lock_guard lock(m_mutex);
        m_done = true;
    }
    m_ready.notify_one();
    m_worker.join();
}

void PlayerCapture::run()
{
    const auto hr = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> factory;
    if (SUCCEEDED(hr)) CoCreateInstance(CLSID_WICImagingFactory,nullptr,
        CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
    std::optional<Output> gif;
    Job last{};
    for (;;) {
        Job job{};
        {
            std::unique_lock lock(m_mutex);
            m_ready.wait(lock,[&]{return m_done || !m_jobs.empty();});
            if (m_jobs.empty()) break;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        try {
            if (!factory) throw E_FAIL;
            if (job.action == Action::Photo) {
                Output png;
                png.open(factory.Get(),m_folder,m_name,false,job.width,job.height);
                png.writePhoto(factory.Get(),job.pixels.data());
                png.save();
                recycle(std::move(job.pixels));
                m_result = "PNG saved";
            } else if (job.action == Action::Start) {
                gif.emplace().open(factory.Get(),m_folder,m_name,true,job.width,job.height);
                last = std::move(job);
            } else if (gif) {
                // Timestamp the preceding frame so dropped frames do not speed up the clip.
                const auto delay = std::clamp<ULONGLONG>((job.time-last.time+5)/10,2,65535);
                gif->writeFrame(factory.Get(),last.width,last.height,last.pixels.data(),UINT(delay));
                recycle(std::move(last.pixels));
                last = std::move(job);
                if (last.action == Action::Stop) {
                    gif->save();
                    gif.reset();
                    m_result = "GIF saved";
                }
            }
        } catch (...) {
            if (job.action != Action::Photo) {
                gif.reset();
                last = {};
                m_failedRecording = job.recording;
            }
            m_result = "Capture failed";
        }
    }
    gif.reset();
    factory.Reset();
    if (SUCCEEDED(hr)) CoUninitialize();
}

void PlayerCapture::overlay(HDC dc, int x, int y)
{
    auto now = GetTickCount64();
    if (auto result = m_result.exchange(nullptr)) {
        m_message = result;
        m_until = now + 2500;
    }
    if (!m_record && now >= m_until) return;
    const auto state = SaveDC(dc);
    SetBkMode(dc,OPAQUE);
    SetBkColor(dc,RGB(20,25,30));
    SetTextColor(dc,RGB(255,255,255));
    int left = x + 20;
    if (m_record) {
        SetBkColor(dc,RGB(165,20,20));
        TextOutW(dc,left,y+72,L" REC GIF  F3 ",13);
        left += 150;
    }
    if (now < m_until) {
        SetBkColor(dc,RGB(20,25,30));
        const auto message = wideText(translated(m_message));
        TextOutW(dc, left, y + 72, message.c_str(), int(message.size()));
    }
    RestoreDC(dc,state);
}

