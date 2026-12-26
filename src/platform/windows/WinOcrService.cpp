#include "platform/windows/WinOcrService.h"

#include "core/ocr/OcrOverlayLayout.h"
#include "core/ocr/OcrTextPostProcessor.h"

#include <QPainter>
#include <QString>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <roapi.h>
#include <robuffer.h>
#include <winstring.h>
#include <wrl/client.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.foundation.h>
#include <windows.globalization.h>
#include <windows.graphics.imaging.h>
#include <windows.media.ocr.h>
#include <windows.storage.streams.h>

namespace aidiediepaste::platform {
namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;

constexpr int kFallbackMaxImageDimension = 2600;
constexpr DWORD kOcrTimeoutMs = 15000U;

struct AsyncWaitState {
    HANDLE doneEvent = nullptr;
    std::atomic<AsyncStatus> status{AsyncStatus::Started};

    AsyncWaitState() {
        doneEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    ~AsyncWaitState() {
        if (doneEvent != nullptr) {
            ::CloseHandle(doneEvent);
        }
    }
    AsyncWaitState(const AsyncWaitState&) = delete;
    AsyncWaitState& operator=(const AsyncWaitState&) = delete;
};

[[nodiscard]] std::string hstringToUtf8(HSTRING hs) {
    if (hs == nullptr) {
        return {};
    }
    UINT32 len = 0;
    const wchar_t* raw = ::WindowsGetStringRawBuffer(hs, &len);
    if (raw == nullptr || len == 0) {
        return {};
    }
    const int needed = ::WideCharToMultiByte(
        CP_UTF8, 0, raw, static_cast<int>(len), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    const int written = ::WideCharToMultiByte(
        CP_UTF8, 0, raw, static_cast<int>(len), utf8.data(), needed, nullptr, nullptr);
    if (written <= 0) {
        return {};
    }
    utf8.resize(static_cast<std::size_t>(written));
    return utf8;
}

[[nodiscard]] std::wstring utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    const int written = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
    if (written <= 0) {
        return {};
    }
    wide.resize(static_cast<std::size_t>(written));
    return wide;
}

[[nodiscard]] bool isAutoLanguageTag(std::string_view tag) noexcept {
    std::size_t start = 0;
    while (start < tag.size() && std::isspace(static_cast<unsigned char>(tag[start])) != 0) {
        ++start;
    }
    std::size_t end = tag.size();
    while (end > start && std::isspace(static_cast<unsigned char>(tag[end - 1U])) != 0) {
        --end;
    }
    const std::string_view trimmed = tag.substr(start, end - start);
    if (trimmed.empty()) {
        return true;
    }
    if (trimmed.size() != 4U) {
        return false;
    }
    return (trimmed[0] == 'a' || trimmed[0] == 'A') &&
           (trimmed[1] == 'u' || trimmed[1] == 'U') &&
           (trimmed[2] == 't' || trimmed[2] == 'T') &&
           (trimmed[3] == 'o' || trimmed[3] == 'O');
}

[[nodiscard]] std::string formatHResult(HRESULT hr) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "0x%08lX", static_cast<unsigned long>(hr));
    return std::string(buf);
}

[[nodiscard]] std::vector<OcrLanguageInfo> queryAvailableLanguages(
    ABI::Windows::Media::Ocr::IOcrEngineStatics* ocrStatics) {
    std::vector<OcrLanguageInfo> languages;
    if (ocrStatics == nullptr) {
        return languages;
    }

    ComPtr<__FIVectorView_1_Windows__CGlobalization__CLanguage> langView;
    if (FAILED(ocrStatics->get_AvailableRecognizerLanguages(&langView)) || !langView) {
        return languages;
    }

    UINT32 count = 0;
    if (FAILED(langView->get_Size(&count)) || count == 0) {
        return languages;
    }

    languages.reserve(count);
    for (UINT32 i = 0; i < count; ++i) {
        ComPtr<ABI::Windows::Globalization::ILanguage> lang;
        if (FAILED(langView->GetAt(i, &lang)) || !lang) {
            continue;
        }
        HString tagHs;
        HString displayHs;
        if (FAILED(lang->get_LanguageTag(tagHs.GetAddressOf()))) {
            continue;
        }
        (void)lang->get_DisplayName(displayHs.GetAddressOf());

        OcrLanguageInfo info;
        info.tag = hstringToUtf8(tagHs.Get());
        info.displayName = hstringToUtf8(displayHs.Get());
        if (info.displayName.empty()) {
            info.displayName = info.tag;
        }
        if (!info.tag.empty()) {
            languages.push_back(std::move(info));
        }
    }
    return languages;
}

[[nodiscard]] QImage prepareOcrImage(const QImage& source, int maxDimension) {
    if (source.isNull() || source.width() <= 0 || source.height() <= 0) {
        return {};
    }

    // Flatten transparent PNGs (e.g. PinWindow) onto solid white so dark text on transparent
    // backgrounds never turns black-on-black inside Windows.Media.Ocr.
    QImage prepared;
    if (source.hasAlphaChannel()) {
        prepared = QImage(source.size(), QImage::Format_ARGB32_Premultiplied);
        if (prepared.isNull()) {
            return {};
        }
        prepared.fill(Qt::white);
        QPainter painter(&prepared);
        painter.drawImage(0, 0, source);
    } else if (source.format() == QImage::Format_RGB32 ||
               source.format() == QImage::Format_ARGB32 ||
               source.format() == QImage::Format_ARGB32_Premultiplied) {
        prepared = source;
    } else {
        prepared = source.convertToFormat(QImage::Format_ARGB32);
    }

    if (prepared.isNull()) {
        return {};
    }

    const core::OcrTargetDimensions target =
        core::computeOcrTargetSize(prepared.width(), prepared.height(), maxDimension);
    if (target.width <= 0 || target.height <= 0) {
        return {};
    }

    if (target.scaled) {
        prepared = prepared.scaled(
            target.width, target.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    if (prepared.format() != QImage::Format_RGB32 &&
        prepared.format() != QImage::Format_ARGB32 &&
        prepared.format() != QImage::Format_ARGB32_Premultiplied) {
        prepared = prepared.convertToFormat(QImage::Format_ARGB32);
    }

    return prepared;
}

[[nodiscard]] HRESULT createSoftwareBitmapFromImage(
    const QImage& prepared,
    ABI::Windows::Graphics::Imaging::ISoftwareBitmap** outBitmap) {
    if (outBitmap == nullptr) {
        return E_POINTER;
    }
    *outBitmap = nullptr;

    const int width = prepared.width();
    const int height = prepared.height();
    if (width <= 0 || height <= 0) {
        return E_INVALIDARG;
    }

    const std::size_t rowBytes = static_cast<std::size_t>(width) * 4U;
    const std::size_t totalBytes = rowBytes * static_cast<std::size_t>(height);
    if (totalBytes == 0 || totalBytes > static_cast<std::size_t>(UINT32_MAX)) {
        return E_INVALIDARG;
    }

    ComPtr<ABI::Windows::Storage::Streams::IBufferFactory> bufferFactory;
    HRESULT hr = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Storage_Streams_Buffer).Get(),
        IID_PPV_ARGS(&bufferFactory));
    if (FAILED(hr) || !bufferFactory) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    ComPtr<ABI::Windows::Storage::Streams::IBuffer> buffer;
    hr = bufferFactory->Create(static_cast<UINT32>(totalBytes), &buffer);
    if (FAILED(hr) || !buffer) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    // Required: IBufferFactory::Create sets Capacity only; Length must match payload size.
    hr = buffer->put_Length(static_cast<UINT32>(totalBytes));
    if (FAILED(hr)) {
        return hr;
    }

    ComPtr<::Windows::Storage::Streams::IBufferByteAccess> byteAccess;
    hr = buffer.As(&byteAccess);
    if (FAILED(hr) || !byteAccess) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    byte* dstBytes = nullptr;
    hr = byteAccess->Buffer(&dstBytes);
    if (FAILED(hr) || dstBytes == nullptr) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    // Copy row-by-row tightly (handles any QImage scanline padding cleanly).
    for (int y = 0; y < height; ++y) {
        std::memcpy(dstBytes + static_cast<std::size_t>(y) * rowBytes,
                    prepared.constScanLine(y),
                    rowBytes);
    }

    ComPtr<ABI::Windows::Graphics::Imaging::ISoftwareBitmapStatics> bitmapStatics;
    hr = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Graphics_Imaging_SoftwareBitmap).Get(),
        IID_PPV_ARGS(&bitmapStatics));
    if (FAILED(hr) || !bitmapStatics) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    return bitmapStatics->CreateCopyWithAlphaFromBuffer(
        buffer.Get(),
        ABI::Windows::Graphics::Imaging::BitmapPixelFormat_Bgra8,
        static_cast<INT32>(width),
        static_cast<INT32>(height),
        ABI::Windows::Graphics::Imaging::BitmapAlphaMode_Ignore,
        outBitmap);
}

[[nodiscard]] OcrResultData runOcrOnMtaThread(
    const OcrRequest& request,
    std::uint64_t workToken,
    HANDLE cancelWakeEvent,
    const std::atomic<std::uint64_t>& activeToken,
    const std::atomic<bool>& shuttingDown,
    std::vector<OcrLanguageInfo>& outLanguages) {
    OcrResultData result;

    const auto isCancelled = [&]() noexcept {
        return shuttingDown.load(std::memory_order_acquire) ||
               activeToken.load(std::memory_order_acquire) != workToken;
    };

    if (request.image.isNull() || request.image.width() <= 0 || request.image.height() <= 0) {
        result.errorKind = OcrErrorKind::EmptyImage;
        return result;
    }

    ComPtr<ABI::Windows::Media::Ocr::IOcrEngineStatics> ocrStatics;
    HRESULT hr = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Media_Ocr_OcrEngine).Get(),
        IID_PPV_ARGS(&ocrStatics));
    if (FAILED(hr) || !ocrStatics) {
        result.errorKind = OcrErrorKind::InitFailed;
        result.detail = "RoGetActivationFactory(OcrEngine): " + formatHResult(hr);
        return result;
    }

    outLanguages = queryAvailableLanguages(ocrStatics.Get());
    result.availableLanguages = outLanguages;

    if (isCancelled()) {
        result.errorKind = OcrErrorKind::Cancelled;
        return result;
    }

    if (outLanguages.empty()) {
        result.errorKind = OcrErrorKind::NoLanguagePackInstalled;
        return result;
    }

    // Resolve OcrEngine from user profile ("auto") or requested BCP-47 tag.
    ComPtr<ABI::Windows::Media::Ocr::IOcrEngine> engine;
    if (isAutoLanguageTag(request.languageTag)) {
        hr = ocrStatics->TryCreateFromUserProfileLanguages(&engine);
        if (FAILED(hr) || !engine) {
            // Profile fallback: use first installed recognizer language if profile language lacks OCR.
            ComPtr<ABI::Windows::Globalization::ILanguageFactory> langFactory;
            if (SUCCEEDED(::RoGetActivationFactory(
                    HStringReference(RuntimeClass_Windows_Globalization_Language).Get(),
                    IID_PPV_ARGS(&langFactory))) &&
                langFactory) {
                const std::wstring firstTagW = utf8ToWide(outLanguages.front().tag);
                ComPtr<ABI::Windows::Globalization::ILanguage> firstLang;
                if (!firstTagW.empty() &&
                    SUCCEEDED(langFactory->CreateLanguage(
                        HStringReference(firstTagW.c_str()).Get(), &firstLang)) &&
                    firstLang) {
                    (void)ocrStatics->TryCreateFromLanguage(firstLang.Get(), &engine);
                }
            }
        }
        if (!engine) {
            result.errorKind = OcrErrorKind::NoLanguagePackInstalled;
            return result;
        }
    } else {
        ComPtr<ABI::Windows::Globalization::ILanguageFactory> langFactory;
        hr = ::RoGetActivationFactory(
            HStringReference(RuntimeClass_Windows_Globalization_Language).Get(),
            IID_PPV_ARGS(&langFactory));
        if (FAILED(hr) || !langFactory) {
            result.errorKind = OcrErrorKind::InitFailed;
            result.detail = "RoGetActivationFactory(Language): " + formatHResult(hr);
            return result;
        }

        const std::wstring tagW = utf8ToWide(request.languageTag);
        ComPtr<ABI::Windows::Globalization::ILanguage> requestedLang;
        if (tagW.empty() ||
            FAILED(langFactory->CreateLanguage(
                HStringReference(tagW.c_str()).Get(), &requestedLang)) ||
            !requestedLang) {
            result.errorKind = OcrErrorKind::LanguageNotSupported;
            result.detail = request.languageTag;
            return result;
        }

        boolean supported = 0;
        if (FAILED(ocrStatics->IsLanguageSupported(requestedLang.Get(), &supported)) ||
            supported == 0) {
            result.errorKind = OcrErrorKind::LanguageNotSupported;
            result.detail = request.languageTag;
            return result;
        }

        hr = ocrStatics->TryCreateFromLanguage(requestedLang.Get(), &engine);
        if (FAILED(hr) || !engine) {
            result.errorKind = OcrErrorKind::LanguageNotSupported;
            result.detail = request.languageTag;
            return result;
        }
    }

    {
        ComPtr<ABI::Windows::Globalization::ILanguage> actualLang;
        if (SUCCEEDED(engine->get_RecognizerLanguage(&actualLang)) && actualLang) {
            HString actualTag;
            if (SUCCEEDED(actualLang->get_LanguageTag(actualTag.GetAddressOf()))) {
                result.usedLanguageTag = hstringToUtf8(actualTag.Get());
            }
        }
    }

    UINT32 maxDimRaw = 0;
    const int maxDim = (SUCCEEDED(ocrStatics->get_MaxImageDimension(&maxDimRaw)) && maxDimRaw > 0)
                           ? static_cast<int>(maxDimRaw)
                           : kFallbackMaxImageDimension;

    if (isCancelled()) {
        result.errorKind = OcrErrorKind::Cancelled;
        return result;
    }

    const int origW = request.image.width();
    const int origH = request.image.height();
    const QImage prepared = prepareOcrImage(request.image, maxDim);
    if (prepared.isNull()) {
        result.errorKind = OcrErrorKind::EmptyImage;
        return result;
    }
    const double invScaleX =
        static_cast<double>(origW) / static_cast<double>(std::max(1, prepared.width()));
    const double invScaleY =
        static_cast<double>(origH) / static_cast<double>(std::max(1, prepared.height()));

    ComPtr<ABI::Windows::Graphics::Imaging::ISoftwareBitmap> softwareBitmap;
    hr = createSoftwareBitmapFromImage(prepared, &softwareBitmap);
    if (FAILED(hr) || !softwareBitmap) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        result.detail = "CreateSoftwareBitmap: " + formatHResult(hr);
        return result;
    }

    // RAII guard ensures IClosable::Close() frees underlying native bitmap pixels immediately.
    struct BitmapClosableGuard {
        ComPtr<ABI::Windows::Graphics::Imaging::ISoftwareBitmap>& bmp;
        ~BitmapClosableGuard() {
            if (bmp) {
                ComPtr<ABI::Windows::Foundation::IClosable> closable;
                if (SUCCEEDED(bmp.As(&closable)) && closable) {
                    (void)closable->Close();
                }
                bmp.Reset();
            }
        }
    } bitmapGuard{softwareBitmap};

    if (isCancelled()) {
        result.errorKind = OcrErrorKind::Cancelled;
        return result;
    }

    ComPtr<__FIAsyncOperation_1_Windows__CMedia__COcr__COcrResult> asyncOp;
    hr = engine->RecognizeAsync(softwareBitmap.Get(), &asyncOp);
    if (FAILED(hr) || !asyncOp) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        result.detail = "RecognizeAsync: " + formatHResult(hr);
        return result;
    }

    auto waitState = std::make_shared<AsyncWaitState>();
    if (waitState->doneEvent == nullptr) {
        result.errorKind = OcrErrorKind::InitFailed;
        result.detail = "CreateEventW failed";
        return result;
    }

    auto completedHandler =
        Callback<__FIAsyncOperationCompletedHandler_1_Windows__CMedia__COcr__COcrResult>(
            [waitState](__FIAsyncOperation_1_Windows__CMedia__COcr__COcrResult* /*op*/,
                        AsyncStatus status) -> HRESULT {
                waitState->status.store(status, std::memory_order_release);
                ::SetEvent(waitState->doneEvent);
                return S_OK;
            });

    hr = asyncOp->put_Completed(completedHandler.Get());
    if (FAILED(hr)) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        result.detail = "put_Completed: " + formatHResult(hr);
        return result;
    }

    HANDLE waitHandles[2] = {waitState->doneEvent, cancelWakeEvent};
    const DWORD handleCount = (cancelWakeEvent != nullptr) ? 2U : 1U;
    const DWORD waitRes = ::WaitForMultipleObjects(handleCount, waitHandles, FALSE, kOcrTimeoutMs);

    const auto cancelAsyncOp = [&]() {
        ComPtr<ABI::Windows::Foundation::IAsyncInfo> asyncInfo;
        if (SUCCEEDED(asyncOp.As(&asyncInfo)) && asyncInfo) {
            (void)asyncInfo->Cancel();
        }
    };

    if (waitRes == WAIT_OBJECT_0 + 1U || isCancelled()) {
        cancelAsyncOp();
        result.errorKind = OcrErrorKind::Cancelled;
        return result;
    }
    if (waitRes == WAIT_TIMEOUT) {
        cancelAsyncOp();
        result.errorKind = OcrErrorKind::Timeout;
        return result;
    }
    if (waitRes != WAIT_OBJECT_0) {
        cancelAsyncOp();
        result.errorKind = OcrErrorKind::RecognitionFailed;
        return result;
    }

    const AsyncStatus finalStatus = waitState->status.load(std::memory_order_acquire);
    if (finalStatus == AsyncStatus::Canceled) {
        result.errorKind = OcrErrorKind::Cancelled;
        return result;
    }
    if (finalStatus != AsyncStatus::Completed) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        return result;
    }

    ComPtr<ABI::Windows::Media::Ocr::IOcrResult> ocrResult;
    hr = asyncOp->GetResults(&ocrResult);
    if (FAILED(hr) || !ocrResult) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        result.detail = "GetResults: " + formatHResult(hr);
        return result;
    }

    ComPtr<__FIVectorView_1_Windows__CMedia__COcr__COcrLine> linesView;
    hr = ocrResult->get_Lines(&linesView);
    if (FAILED(hr) || !linesView) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        result.detail = "get_Lines: " + formatHResult(hr);
        return result;
    }

    UINT32 lineCount = 0;
    if (FAILED(linesView->get_Size(&lineCount))) {
        result.errorKind = OcrErrorKind::RecognitionFailed;
        return result;
    }

    std::vector<std::vector<std::string>> linesOfWords;
    linesOfWords.reserve(lineCount);
    std::vector<core::OcrTextLineBox> allTextLines;
    allTextLines.reserve(lineCount);

    for (UINT32 li = 0; li < lineCount; ++li) {
        if (isCancelled()) {
            result.errorKind = OcrErrorKind::Cancelled;
            return result;
        }
        ComPtr<ABI::Windows::Media::Ocr::IOcrLine> line;
        if (FAILED(linesView->GetAt(li, &line)) || !line) {
            continue;
        }
        ComPtr<__FIVectorView_1_Windows__CMedia__COcr__COcrWord> wordsView;
        if (FAILED(line->get_Words(&wordsView)) || !wordsView) {
            continue;
        }
        UINT32 wordCount = 0;
        if (FAILED(wordsView->get_Size(&wordCount)) || wordCount == 0) {
            continue;
        }

        std::vector<std::string> words;
        words.reserve(wordCount);
        std::vector<core::OcrTextLineBox> rowWordBoxes;
        rowWordBoxes.reserve(wordCount);

        for (UINT32 wi = 0; wi < wordCount; ++wi) {
            ComPtr<ABI::Windows::Media::Ocr::IOcrWord> word;
            if (FAILED(wordsView->GetAt(wi, &word)) || !word) {
                continue;
            }
            HString textHs;
            if (SUCCEEDED(word->get_Text(textHs.GetAddressOf()))) {
                std::string utf8 = hstringToUtf8(textHs.Get());
                if (!utf8.empty()) {
                    ABI::Windows::Foundation::Rect wordRect{};
                    if (SUCCEEDED(word->get_BoundingRect(&wordRect)) &&
                        wordRect.Width > 0.0f && wordRect.Height > 0.0f) {
                        const int ox1 = std::clamp(
                            static_cast<int>(std::floor(static_cast<double>(wordRect.X) * invScaleX)),
                            0,
                            origW);
                        const int oy1 = std::clamp(
                            static_cast<int>(std::floor(static_cast<double>(wordRect.Y) * invScaleY)),
                            0,
                            origH);
                        const int ox2 = std::clamp(
                            static_cast<int>(
                                std::ceil(static_cast<double>(wordRect.X + wordRect.Width) * invScaleX)),
                            0,
                            origW);
                        const int oy2 = std::clamp(
                            static_cast<int>(
                                std::ceil(static_cast<double>(wordRect.Y + wordRect.Height) * invScaleY)),
                            0,
                            origH);
                        if (ox2 > ox1 && oy2 > oy1) {
                            rowWordBoxes.push_back(core::OcrTextLineBox{
                                .bounds = {ox1, oy1, ox2 - ox1, oy2 - oy1},
                                .text = utf8,
                            });
                        }
                    }
                    words.push_back(std::move(utf8));
                }
            }
        }
        if (!rowWordBoxes.empty()) {
            auto mergedRow = core::mergeAdjacentRowBoxes(rowWordBoxes);
            for (auto& mergedBox : mergedRow) {
                allTextLines.push_back(std::move(mergedBox));
            }
        }
        if (!words.empty()) {
            linesOfWords.push_back(std::move(words));
        }
    }

    result.recognizedText = core::joinOcrLines(linesOfWords);
    result.textLines = std::move(allTextLines);
    result.ok = true;
    result.errorKind = OcrErrorKind::None;
    result.engineKind = OcrEngineKind::WindowsOcr;
    return result;
}

} // namespace

WinOcrService::~WinOcrService() {
    shutdown();
    if (cancelWakeEvent_ != nullptr) {
        ::CloseHandle(static_cast<HANDLE>(cancelWakeEvent_));
        cancelWakeEvent_ = nullptr;
    }
}

std::vector<OcrLanguageInfo> WinOcrService::availableLanguages() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return cachedLanguages_;
}

std::vector<OcrLanguageInfo> WinOcrService::queryInstalledLanguagesOnWorkerThread() {
    const HRESULT initHr = ::RoInitialize(RO_INIT_MULTITHREADED);
    const bool shouldUninit = SUCCEEDED(initHr);
    if (FAILED(initHr) && initHr != RPC_E_CHANGED_MODE) {
        return {};
    }

    std::vector<OcrLanguageInfo> langs;
    {
        ComPtr<ABI::Windows::Media::Ocr::IOcrEngineStatics> ocrStatics;
        if (SUCCEEDED(::RoGetActivationFactory(
                HStringReference(RuntimeClass_Windows_Media_Ocr_OcrEngine).Get(),
                IID_PPV_ARGS(&ocrStatics))) &&
            ocrStatics) {
            langs = queryAvailableLanguages(ocrStatics.Get());
        }
    }

    if (shouldUninit) {
        ::RoUninitialize();
    }
    return langs;
}

void WinOcrService::recognizeAsync(OcrRequest request, OcrCallback onDone) {
    if (!onDone) {
        return;
    }

    std::optional<PendingWork> superseded;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) {
            return;
        }

        if (cancelWakeEvent_ == nullptr) {
            cancelWakeEvent_ = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        }

        // Always assign a service-owned monotonic token so independent callers sharing one
        // service instance can never collide or have active requests silently dropped.
        const std::uint64_t token = ++currentToken_;
        activeToken_.store(token, std::memory_order_release);
        // Signal any currently running older WinRT recognition op to abort immediately.
        if (cancelWakeEvent_ != nullptr) {
            ::SetEvent(static_cast<HANDLE>(cancelWakeEvent_));
        }

        superseded = std::move(pendingWork_);

        if (!workerStarted_) {
            workerStarted_ = true;
            workerThread_ = std::thread(&WinOcrService::workerLoop, this);
        }

        pendingWork_ = PendingWork{
            .internalToken = token,
            .request = std::move(request),
            .callback = std::move(onDone),
        };
    }
    cv_.notify_one();

    if (superseded.has_value() && superseded->callback) {
        OcrResultData cancelled;
        cancelled.ok = false;
        cancelled.errorKind = OcrErrorKind::Cancelled;
        cancelled.engineKind = OcrEngineKind::WindowsOcr;
        superseded->callback(superseded->request.requestGeneration, std::move(cancelled));
    }
}

void WinOcrService::cancelPending(std::uint64_t /*newGeneration*/) {
    std::optional<PendingWork> aborted;
    bool notifyCancelled = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        aborted = std::move(pendingWork_);
        pendingWork_.reset();
        ++currentToken_;
        activeToken_.store(currentToken_, std::memory_order_release);
        if (cancelWakeEvent_ != nullptr) {
            ::SetEvent(static_cast<HANDLE>(cancelWakeEvent_));
        }
        notifyCancelled = !shuttingDown_;
    }

    if (notifyCancelled && aborted.has_value() && aborted->callback) {
        OcrResultData cancelled;
        cancelled.ok = false;
        cancelled.errorKind = OcrErrorKind::Cancelled;
        cancelled.engineKind = OcrEngineKind::WindowsOcr;
        aborted->callback(aborted->request.requestGeneration, std::move(cancelled));
    }
}

void WinOcrService::shutdown() {
    std::thread threadToJoin;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) {
            return;
        }
        shuttingDown_ = true;
        shuttingDownFlag_.store(true, std::memory_order_release);
        pendingWork_.reset();
        ++currentToken_;
        activeToken_.store(currentToken_, std::memory_order_release);
        if (cancelWakeEvent_ != nullptr) {
            ::SetEvent(static_cast<HANDLE>(cancelWakeEvent_));
        }
        threadToJoin = std::move(workerThread_);
    }
    cv_.notify_all();
    if (threadToJoin.joinable()) {
        threadToJoin.join();
    }
}

void WinOcrService::workerLoop() {
    const HRESULT roHr = ::RoInitialize(RO_INIT_MULTITHREADED);
    const bool roInitialized = SUCCEEDED(roHr);

    // Inner scope guarantees every WinRT ComPtr is released strictly BEFORE ::RoUninitialize().
    {
        for (;;) {
            PendingWork work;
            HANDLE wakeHandle = nullptr;
            bool staleBeforeStart = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return shuttingDown_ || pendingWork_.has_value(); });
                if (shuttingDown_) {
                    break;
                }
                work = std::move(*pendingWork_);
                pendingWork_.reset();

                // Lock-synchronized ResetEvent: clear stale cancel signal ONLY for the active,
                // non-shutting-down token while holding mutex_.
                if (work.internalToken != activeToken_.load(std::memory_order_acquire)) {
                    staleBeforeStart = true;
                } else {
                    wakeHandle = static_cast<HANDLE>(cancelWakeEvent_);
                    if (wakeHandle != nullptr) {
                        ::ResetEvent(wakeHandle);
                    }
                }
            }

            const std::uint64_t callerGen = work.request.requestGeneration;
            if (staleBeforeStart) {
                work.request.image = QImage();
                if (!shuttingDownFlag_.load(std::memory_order_acquire) && work.callback) {
                    OcrResultData cancelled;
                    cancelled.ok = false;
                    cancelled.errorKind = OcrErrorKind::Cancelled;
                    cancelled.engineKind = OcrEngineKind::WindowsOcr;
                    work.callback(callerGen, std::move(cancelled));
                }
                continue;
            }

            OcrResultData result;
            result.engineKind = OcrEngineKind::WindowsOcr;

            if (!roInitialized && roHr != RPC_E_CHANGED_MODE) {
                result.errorKind = OcrErrorKind::InitFailed;
                result.detail = "RoInitialize: " + formatHResult(roHr);
            } else {
                std::vector<OcrLanguageInfo> refreshedLanguages;
                result = runOcrOnMtaThread(work.request,
                                           work.internalToken,
                                           wakeHandle,
                                           activeToken_,
                                           shuttingDownFlag_,
                                           refreshedLanguages);
                if (!refreshedLanguages.empty()) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    cachedLanguages_ = std::move(refreshedLanguages);
                }
            }

            // Immediately drop input QImage pixel buffer before posting back to GUI.
            work.request.image = QImage();

            if (!shuttingDownFlag_.load(std::memory_order_acquire) && work.callback) {
                if (activeToken_.load(std::memory_order_acquire) != work.internalToken &&
                    result.errorKind != OcrErrorKind::Cancelled) {
                    result.ok = false;
                    result.errorKind = OcrErrorKind::Cancelled;
                    result.engineKind = OcrEngineKind::WindowsOcr;
                    result.recognizedText.clear();
                }
                work.callback(callerGen, std::move(result));
            }
        }
    }

    if (roInitialized) {
        ::RoUninitialize();
    }
}

} // namespace aidiediepaste::platform
