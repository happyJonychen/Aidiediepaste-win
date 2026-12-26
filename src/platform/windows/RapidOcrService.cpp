#include "platform/windows/RapidOcrService.h"

#include "core/ocr/CtcDecoder.h"
#include "core/ocr/DbNetPostProcessor.h"
#include "core/ocr/OcrOverlayLayout.h"
#include "core/ocr/OcrTextPostProcessor.h"

#include <windows.h>

#if defined(AIDIEDIEPASTE_HAS_ORT_HEADER) && AIDIEDIEPASTE_HAS_ORT_HEADER
#include <onnxruntime_c_api.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace aidiediepaste::platform {
namespace {

[[nodiscard]] std::filesystem::path currentExecutableDir() {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return {};
        }
        if (len < buf.size() - 1U) {
            buf.resize(len);
            return std::filesystem::path(buf).parent_path();
        }
        if (buf.size() >= 32768U) {
            return {};
        }
        buf.resize(buf.size() * 2U);
    }
}

[[nodiscard]] bool fileExistsRegular(const std::filesystem::path& p) noexcept {
    std::error_code ec;
    return !p.empty() && std::filesystem::is_regular_file(p, ec) && !ec;
}

#if defined(AIDIEDIEPASTE_HAS_ORT_HEADER) && AIDIEDIEPASTE_HAS_ORT_HEADER

constexpr int kQuietBorderPx = 16;
constexpr int kDetMaxSideLen = 1280;
constexpr int kRecInputHeight = 48;
constexpr int kRecMinInputWidth = 320; // Matches PP-OCRv4 official rec_img_shape [3, 48, 320]
constexpr int kRecMaxInputWidth = 1600;
constexpr int kTinyLineFallbackMaxHeightPx = 80;
constexpr auto kIdleSessionReleaseTimeout = std::chrono::seconds(5);

struct RgbColor {
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
};

// Flattens transparent pixels onto solid #FFFFFF and returns tightly packed RGBA8888.
[[nodiscard]] QImage flattenAlphaToRgba8888(const QImage& src) {
    QImage rgba = src.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.isNull()) {
        return {};
    }
    const int w = rgba.width();
    const int h = rgba.height();
    for (int y = 0; y < h; ++y) {
        auto* row = rgba.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const std::uint8_t a = row[x * 4 + 3];
            if (a == 255) {
                continue;
            }
            const int invA = 255 - static_cast<int>(a);
            row[x * 4 + 0] = static_cast<std::uint8_t>(
                (static_cast<int>(row[x * 4 + 0]) * a + 255 * invA + 127) / 255);
            row[x * 4 + 1] = static_cast<std::uint8_t>(
                (static_cast<int>(row[x * 4 + 1]) * a + 255 * invA + 127) / 255);
            row[x * 4 + 2] = static_cast<std::uint8_t>(
                (static_cast<int>(row[x * 4 + 2]) * a + 255 * invA + 127) / 255);
            row[x * 4 + 3] = 255;
        }
    }
    return rgba;
}

// Samples perimeter pixels of `rgba` and computes the per-channel median color so quiet borders
// match light pages as light and dark terminals/editors as dark without synthetic contrast edges.
[[nodiscard]] RgbColor computeEdgeMedianColor(const QImage& rgba) noexcept {
    const int w = rgba.width();
    const int h = rgba.height();
    if (w <= 0 || h <= 0) {
        return {};
    }

    std::array<int, 256> histR{};
    std::array<int, 256> histG{};
    std::array<int, 256> histB{};
    int count = 0;

    const auto samplePixel = [&](const std::uint8_t* px) noexcept {
        ++histR[px[0]];
        ++histG[px[1]];
        ++histB[px[2]];
        ++count;
    };

    const std::uint8_t* topRow = rgba.constScanLine(0);
    const std::uint8_t* botRow = rgba.constScanLine(h - 1);
    for (int x = 0; x < w; ++x) {
        samplePixel(topRow + static_cast<std::size_t>(x) * 4U);
        if (h > 1) {
            samplePixel(botRow + static_cast<std::size_t>(x) * 4U);
        }
    }
    for (int y = 1; y < h - 1; ++y) {
        const std::uint8_t* row = rgba.constScanLine(y);
        samplePixel(row);
        if (w > 1) {
            samplePixel(row + static_cast<std::size_t>(w - 1) * 4U);
        }
    }

    const auto medianFromHist = [half = count / 2](const std::array<int, 256>& hist) noexcept {
        int acc = 0;
        for (int i = 0; i < 256; ++i) {
            acc += hist[static_cast<std::size_t>(i)];
            if (acc > half) {
                return static_cast<std::uint8_t>(i);
            }
        }
        return static_cast<std::uint8_t>(255);
    };

    return RgbColor{
        .r = medianFromHist(histR),
        .g = medianFromHist(histG),
        .b = medianFromHist(histB),
    };
}

[[nodiscard]] QImage padWithBorderColor(const QImage& rgba, int borderPx, RgbColor color) {
    const int srcW = rgba.width();
    const int srcH = rgba.height();
    const int dstW = srcW + borderPx * 2;
    const int dstH = srcH + borderPx * 2;

    QImage padded(dstW, dstH, QImage::Format_RGBA8888);
    if (padded.isNull()) {
        return {};
    }

    const std::array<std::uint8_t, 4> fillPx = {color.r, color.g, color.b, 255};
    for (int y = 0; y < dstH; ++y) {
        auto* row = padded.scanLine(y);
        for (int x = 0; x < dstW; ++x) {
            std::memcpy(row + static_cast<std::size_t>(x) * 4U, fillPx.data(), 4U);
        }
    }

    const std::size_t rowBytes = static_cast<std::size_t>(srcW) * 4U;
    for (int y = 0; y < srcH; ++y) {
        std::memcpy(padded.scanLine(y + borderPx) + static_cast<std::size_t>(borderPx) * 4U,
                    rgba.constScanLine(y),
                    rowBytes);
    }

    return padded;
}

class OrtRuntimeWorkerState {
public:
    using OrtGetApiBaseFn = const OrtApiBase*(ORT_API_CALL*)();

    ~OrtRuntimeWorkerState() {
        releaseSessions();
        releaseEnv();
        // Safeguard 3: deliberately avoid FreeLibrary(ortModule_) during late process teardown
        // to prevent Windows loader/CRT lock races on exit.
    }

    [[nodiscard]] bool hasLoadedSessions() const noexcept {
        return detSession_ != nullptr || recSession_ != nullptr;
    }

    void releaseSessions() noexcept {
        if (api_ != nullptr) {
            if (detSession_ != nullptr) {
                api_->ReleaseSession(detSession_);
                detSession_ = nullptr;
            }
            if (recSession_ != nullptr) {
                api_->ReleaseSession(recSession_);
                recSession_ = nullptr;
            }
        }
        detInputName_.clear();
        detOutputName_.clear();
        recInputName_.clear();
        recOutputName_.clear();
    }

    void releaseEnv() noexcept {
        if (api_ != nullptr) {
            if (memoryInfo_ != nullptr) {
                api_->ReleaseMemoryInfo(memoryInfo_);
                memoryInfo_ = nullptr;
            }
            if (env_ != nullptr) {
                api_->ReleaseEnv(env_);
                env_ = nullptr;
            }
        }
    }

    [[nodiscard]] bool ensureInitialized(const std::filesystem::path& dllPath,
                                         const std::filesystem::path& detModelPath,
                                         const std::filesystem::path& recModelPath,
                                         std::string& outError) {
        if (detSession_ != nullptr && recSession_ != nullptr && !dictionary_.empty()) {
            return true;
        }

        if (ortModule_ == nullptr) {
            ortModule_ = ::LoadLibraryExW(
                dllPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
            if (ortModule_ == nullptr) {
                outError = "LoadLibraryExW(onnxruntime.dll) failed, win32=" +
                           std::to_string(::GetLastError());
                return false;
            }
        }

        if (api_ == nullptr) {
            const auto getApiBase = reinterpret_cast<OrtGetApiBaseFn>(
                ::GetProcAddress(ortModule_, "OrtGetApiBase"));
            if (getApiBase == nullptr) {
                outError = "GetProcAddress(OrtGetApiBase) failed";
                return false;
            }
            const OrtApiBase* base = getApiBase();
            if (base == nullptr) {
                outError = "OrtGetApiBase() returned null";
                return false;
            }
            api_ = base->GetApi(ORT_API_VERSION);
            if (api_ == nullptr) {
                outError = "OrtApiBase::GetApi(ORT_API_VERSION) returned null";
                return false;
            }
        }

        if (env_ == nullptr) {
            if (!checkStatus(api_->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "AidiediepasteOCR", &env_),
                             "CreateEnv",
                             outError)) {
                return false;
            }
        }

        if (memoryInfo_ == nullptr) {
            if (!checkStatus(
                    api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memoryInfo_),
                    "CreateCpuMemoryInfo",
                    outError)) {
                return false;
            }
        }

        OrtAllocator* allocator = nullptr;
        if (!checkStatus(api_->GetAllocatorWithDefaultOptions(&allocator),
                         "GetAllocatorWithDefaultOptions",
                         outError) ||
            allocator == nullptr) {
            return false;
        }

        OrtSessionOptions* opts = nullptr;
        if (!checkStatus(api_->CreateSessionOptions(&opts), "CreateSessionOptions", outError)) {
            return false;
        }

        const auto releaseOpts = [&]() noexcept {
            if (opts != nullptr) {
                api_->ReleaseSessionOptions(opts);
                opts = nullptr;
            }
        };

        const unsigned int hwThreads = std::thread::hardware_concurrency();
        const int intraThreads =
            std::clamp(static_cast<int>(hwThreads / 2U), 1, 4);
        (void)consumeStatus(api_->SetIntraOpNumThreads(opts, intraThreads));
        (void)consumeStatus(api_->SetInterOpNumThreads(opts, 1));
        (void)consumeStatus(
            api_->SetSessionGraphOptimizationLevel(opts, ORT_ENABLE_ALL));
        // Prevent CPU thread-pool spinning when idle between OCR runs.
        (void)consumeStatus(
            api_->AddSessionConfigEntry(opts, "session.intra_op.allow_spinning", "0"));

        if (detSession_ == nullptr) {
            if (!checkStatus(api_->CreateSession(env_, detModelPath.c_str(), opts, &detSession_),
                             "CreateSession(det)",
                             outError)) {
                releaseOpts();
                releaseSessions();
                return false;
            }
            if (!querySingleIoNames(detSession_, allocator, detInputName_, detOutputName_, outError)) {
                releaseOpts();
                releaseSessions();
                return false;
            }
        }

        if (recSession_ == nullptr) {
            if (!checkStatus(api_->CreateSession(env_, recModelPath.c_str(), opts, &recSession_),
                             "CreateSession(rec)",
                             outError)) {
                releaseOpts();
                releaseSessions();
                return false;
            }
            if (!querySingleIoNames(recSession_, allocator, recInputName_, recOutputName_, outError)) {
                releaseOpts();
                releaseSessions();
                return false;
            }
        }

        releaseOpts();

        if (dictionary_.empty()) {
            if (!loadRecDictionary(recSession_, allocator, outError)) {
                releaseSessions();
                return false;
            }
        }

        return true;
    }

    [[nodiscard]] bool runDetection(const QImage& paddedRgba,
                                    RgbColor borderColor,
                                    std::vector<core::DetectedTextBox>& outBoxes,
                                    std::string& outError) {
        const int origW = paddedRgba.width();
        const int origH = paddedRgba.height();
        const core::DbNetInputSpec spec =
            core::computeDetInputDimensions(origW, origH, kDetMaxSideLen);
        if (!spec.isValid()) {
            outError = "Invalid det input dimensions";
            return false;
        }

        QImage scaled = (spec.scaledWidth == origW && spec.scaledHeight == origH)
            ? paddedRgba
            : paddedRgba.scaled(spec.scaledWidth,
                                spec.scaledHeight,
                                Qt::IgnoreAspectRatio,
                                Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_RGBA8888);
        if (scaled.isNull()) {
            outError = "Failed to scale image for detection";
            return false;
        }

        const int padW = spec.paddedWidth;
        const int padH = spec.paddedHeight;
        const std::size_t planeSize =
            static_cast<std::size_t>(padW) * static_cast<std::size_t>(padH);
        std::vector<float> inputData(planeSize * 3U);

        // PP-OCRv4 DBNet normalization in BGR channel order:
        // (px / 255.0 - mean) / std with mean=[0.485, 0.456, 0.406], std=[0.229, 0.224, 0.225].
        constexpr float kInv255 = 1.0f / 255.0f;
        constexpr float kMean0 = 0.485f;
        constexpr float kMean1 = 0.456f;
        constexpr float kMean2 = 0.406f;
        constexpr float kInvStd0 = 1.0f / 0.229f;
        constexpr float kInvStd1 = 1.0f / 0.224f;
        constexpr float kInvStd2 = 1.0f / 0.225f;

        const float padVal0 = (static_cast<float>(borderColor.b) * kInv255 - kMean0) * kInvStd0;
        const float padVal1 = (static_cast<float>(borderColor.g) * kInv255 - kMean1) * kInvStd1;
        const float padVal2 = (static_cast<float>(borderColor.r) * kInv255 - kMean2) * kInvStd2;

        float* plane0 = inputData.data();
        float* plane1 = inputData.data() + planeSize;
        float* plane2 = inputData.data() + planeSize * 2U;

        std::fill(plane0, plane0 + planeSize, padVal0);
        std::fill(plane1, plane1 + planeSize, padVal1);
        std::fill(plane2, plane2 + planeSize, padVal2);

        for (int y = 0; y < spec.scaledHeight; ++y) {
            const std::uint8_t* srcRow = scaled.constScanLine(y);
            const std::size_t dstRow = static_cast<std::size_t>(y) * static_cast<std::size_t>(padW);
            for (int x = 0; x < spec.scaledWidth; ++x) {
                const std::uint8_t r = srcRow[x * 4 + 0];
                const std::uint8_t g = srcRow[x * 4 + 1];
                const std::uint8_t b = srcRow[x * 4 + 2];
                const std::size_t idx = dstRow + static_cast<std::size_t>(x);
                plane0[idx] = (static_cast<float>(b) * kInv255 - kMean0) * kInvStd0;
                plane1[idx] = (static_cast<float>(g) * kInv255 - kMean1) * kInvStd1;
                plane2[idx] = (static_cast<float>(r) * kInv255 - kMean2) * kInvStd2;
            }
        }

        const std::array<int64_t, 4> inputShape = {1, 3, padH, padW};
        OrtValue* inputTensor = nullptr;
        if (!checkStatus(api_->CreateTensorWithDataAsOrtValue(
                             memoryInfo_,
                             inputData.data(),
                             inputData.size() * sizeof(float),
                             inputShape.data(),
                             inputShape.size(),
                             ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                             &inputTensor),
                         "CreateTensor(det)",
                         outError)) {
            return false;
        }

        const char* inNames[] = {detInputName_.c_str()};
        const char* outNames[] = {detOutputName_.c_str()};
        OrtValue* outputTensor = nullptr;
        const bool runOk = checkStatus(
            api_->Run(detSession_, nullptr, inNames, &inputTensor, 1, outNames, 1, &outputTensor),
            "Run(det)",
            outError);
        api_->ReleaseValue(inputTensor);
        if (!runOk || outputTensor == nullptr) {
            if (outputTensor != nullptr) {
                api_->ReleaseValue(outputTensor);
            }
            return false;
        }

        OrtTensorTypeAndShapeInfo* shapeInfo = nullptr;
        if (!checkStatus(api_->GetTensorTypeAndShape(outputTensor, &shapeInfo),
                         "GetTensorTypeAndShape(det)",
                         outError)) {
            api_->ReleaseValue(outputTensor);
            return false;
        }

        size_t dimCount = 0;
        std::vector<int64_t> dims;
        bool shapeOk = checkStatus(
            api_->GetDimensionsCount(shapeInfo, &dimCount), "GetDimensionsCount(det)", outError);
        if (shapeOk && dimCount >= 2U) {
            dims.resize(dimCount);
            shapeOk = checkStatus(api_->GetDimensions(shapeInfo, dims.data(), dimCount),
                                  "GetDimensions(det)",
                                  outError);
        } else if (shapeOk) {
            outError = "Unexpected det output rank";
            shapeOk = false;
        }
        api_->ReleaseTensorTypeAndShapeInfo(shapeInfo);

        if (!shapeOk) {
            api_->ReleaseValue(outputTensor);
            return false;
        }

        const int outH = static_cast<int>(dims[dimCount - 2U]);
        const int outW = static_cast<int>(dims[dimCount - 1U]);

        float* probData = nullptr;
        if (!checkStatus(
                api_->GetTensorMutableData(outputTensor, reinterpret_cast<void**>(&probData)),
                "GetTensorMutableData(det)",
                outError) ||
            probData == nullptr) {
            api_->ReleaseValue(outputTensor);
            return false;
        }

        const int validMapW =
            std::max(1, static_cast<int>(std::lround(static_cast<double>(spec.scaledWidth) *
                                                     static_cast<double>(outW) /
                                                     static_cast<double>(padW))));
        const int validMapH =
            std::max(1, static_cast<int>(std::lround(static_cast<double>(spec.scaledHeight) *
                                                     static_cast<double>(outH) /
                                                     static_cast<double>(padH))));

        const std::size_t probCount =
            static_cast<std::size_t>(std::max(0, outW)) *
            static_cast<std::size_t>(std::max(0, outH));
        outBoxes = core::extractDbNetTextBoxes(
            std::span<const float>(probData, probCount),
            outW,
            outH,
            validMapW,
            validMapH,
            origW,
            origH);

        api_->ReleaseValue(outputTensor);
        return true;
    }

    [[nodiscard]] bool runRecognition(const QImage& cropRgba,
                                      core::CtcDecodeResult& outDecoded,
                                      std::string& outError) {
        if (cropRgba.isNull() || cropRgba.width() <= 0 || cropRgba.height() <= 0) {
            outDecoded = {};
            return true;
        }

        const double ratio =
            static_cast<double>(cropRgba.width()) / static_cast<double>(cropRgba.height());
        const int scaledW = std::clamp(
            static_cast<int>(std::ceil(static_cast<double>(kRecInputHeight) * ratio)),
            4,
            kRecMaxInputWidth);
        const int tensorW = std::max(scaledW, kRecMinInputWidth);

        QImage scaled = cropRgba.scaled(
            scaledW, kRecInputHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_RGBA8888);
        if (scaled.isNull()) {
            outError = "Failed to scale crop for recognition";
            return false;
        }

        const std::size_t planeSize =
            static_cast<std::size_t>(kRecInputHeight) * static_cast<std::size_t>(tensorW);
        // Zero-initialized so right-padded columns [scaledW..tensorW) equal 0.0f in [-1, 1] space.
        std::vector<float> inputData(planeSize * 3U, 0.0f);

        float* plane0 = inputData.data();
        float* plane1 = inputData.data() + planeSize;
        float* plane2 = inputData.data() + planeSize * 2U;

        constexpr float kScale = 2.0f / 255.0f;
        for (int y = 0; y < kRecInputHeight; ++y) {
            const std::uint8_t* srcRow = scaled.constScanLine(y);
            const std::size_t dstRow =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(tensorW);
            for (int x = 0; x < scaledW; ++x) {
                const std::uint8_t r = srcRow[x * 4 + 0];
                const std::uint8_t g = srcRow[x * 4 + 1];
                const std::uint8_t b = srcRow[x * 4 + 2];
                const std::size_t idx = dstRow + static_cast<std::size_t>(x);
                // BGR order, normalized to [-1.0, 1.0]: (px / 255.0 - 0.5) / 0.5.
                plane0[idx] = static_cast<float>(b) * kScale - 1.0f;
                plane1[idx] = static_cast<float>(g) * kScale - 1.0f;
                plane2[idx] = static_cast<float>(r) * kScale - 1.0f;
            }
        }

        const std::array<int64_t, 4> inputShape = {1, 3, kRecInputHeight, tensorW};
        OrtValue* inputTensor = nullptr;
        if (!checkStatus(api_->CreateTensorWithDataAsOrtValue(
                             memoryInfo_,
                             inputData.data(),
                             inputData.size() * sizeof(float),
                             inputShape.data(),
                             inputShape.size(),
                             ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                             &inputTensor),
                         "CreateTensor(rec)",
                         outError)) {
            return false;
        }

        const char* inNames[] = {recInputName_.c_str()};
        const char* outNames[] = {recOutputName_.c_str()};
        OrtValue* outputTensor = nullptr;
        const bool runOk = checkStatus(
            api_->Run(recSession_, nullptr, inNames, &inputTensor, 1, outNames, 1, &outputTensor),
            "Run(rec)",
            outError);
        api_->ReleaseValue(inputTensor);
        if (!runOk || outputTensor == nullptr) {
            if (outputTensor != nullptr) {
                api_->ReleaseValue(outputTensor);
            }
            return false;
        }

        OrtTensorTypeAndShapeInfo* shapeInfo = nullptr;
        if (!checkStatus(api_->GetTensorTypeAndShape(outputTensor, &shapeInfo),
                         "GetTensorTypeAndShape(rec)",
                         outError)) {
            api_->ReleaseValue(outputTensor);
            return false;
        }

        size_t dimCount = 0;
        std::vector<int64_t> dims;
        bool shapeOk = checkStatus(
            api_->GetDimensionsCount(shapeInfo, &dimCount), "GetDimensionsCount(rec)", outError);
        if (shapeOk && dimCount >= 2U) {
            dims.resize(dimCount);
            shapeOk = checkStatus(api_->GetDimensions(shapeInfo, dims.data(), dimCount),
                                  "GetDimensions(rec)",
                                  outError);
        } else if (shapeOk) {
            outError = "Unexpected rec output rank";
            shapeOk = false;
        }
        api_->ReleaseTensorTypeAndShapeInfo(shapeInfo);

        if (!shapeOk) {
            api_->ReleaseValue(outputTensor);
            return false;
        }

        const int timeSteps = static_cast<int>(dims[dimCount - 2U]);
        const int numClasses = static_cast<int>(dims[dimCount - 1U]);

        float* outData = nullptr;
        if (!checkStatus(
                api_->GetTensorMutableData(outputTensor, reinterpret_cast<void**>(&outData)),
                "GetTensorMutableData(rec)",
                outError) ||
            outData == nullptr) {
            api_->ReleaseValue(outputTensor);
            return false;
        }

        const std::size_t count =
            static_cast<std::size_t>(std::max(0, timeSteps)) *
            static_cast<std::size_t>(std::max(0, numClasses));
        outDecoded = core::decodeCtcGreedy(
            std::span<const float>(outData, count), timeSteps, numClasses, dictionary_, 0.50f);

        api_->ReleaseValue(outputTensor);
        return true;
    }

private:
    bool consumeStatus(OrtStatus* status) const noexcept {
        if (status == nullptr) {
            return true;
        }
        api_->ReleaseStatus(status);
        return false;
    }

    bool checkStatus(OrtStatus* status, const char* context, std::string& outError) const {
        if (status == nullptr) {
            return true;
        }
        const char* msg = api_->GetErrorMessage(status);
        outError = std::string(context) + ": " + (msg != nullptr ? msg : "unknown ORT error");
        api_->ReleaseStatus(status);
        return false;
    }

    bool querySingleIoNames(OrtSession* session,
                            OrtAllocator* allocator,
                            std::string& outInputName,
                            std::string& outOutputName,
                            std::string& outError) const {
        char* inName = nullptr;
        if (!checkStatus(api_->SessionGetInputName(session, 0, allocator, &inName),
                         "SessionGetInputName",
                         outError) ||
            inName == nullptr) {
            return false;
        }
        outInputName = inName;
        (void)consumeStatus(api_->AllocatorFree(allocator, inName));

        char* outName = nullptr;
        if (!checkStatus(api_->SessionGetOutputName(session, 0, allocator, &outName),
                         "SessionGetOutputName",
                         outError) ||
            outName == nullptr) {
            return false;
        }
        outOutputName = outName;
        (void)consumeStatus(api_->AllocatorFree(allocator, outName));
        return true;
    }

    bool loadRecDictionary(OrtSession* recSession,
                           OrtAllocator* allocator,
                           std::string& outError) {
        OrtModelMetadata* meta = nullptr;
        if (!checkStatus(api_->SessionGetModelMetadata(recSession, &meta),
                         "SessionGetModelMetadata",
                         outError) ||
            meta == nullptr) {
            return false;
        }

        char* dictStr = nullptr;
        const bool ok = checkStatus(
            api_->ModelMetadataLookupCustomMetadataMap(meta, allocator, "character", &dictStr),
            "ModelMetadataLookupCustomMetadataMap(character)",
            outError);
        api_->ReleaseModelMetadata(meta);

        if (!ok || dictStr == nullptr) {
            if (dictStr != nullptr) {
                (void)consumeStatus(api_->AllocatorFree(allocator, dictStr));
            }
            if (outError.empty()) {
                outError = "Embedded 'character' dictionary missing from PP-OCRv4 rec model metadata";
            }
            return false;
        }

        dictionary_ = core::parseCharacterDictionary(std::string_view(dictStr));
        (void)consumeStatus(api_->AllocatorFree(allocator, dictStr));

        if (dictionary_.empty()) {
            outError = "Parsed PP-OCRv4 'character' dictionary is empty";
            return false;
        }
        return true;
    }

    HMODULE ortModule_ = nullptr;
    const OrtApi* api_ = nullptr;
    OrtEnv* env_ = nullptr;
    OrtMemoryInfo* memoryInfo_ = nullptr;
    OrtSession* detSession_ = nullptr;
    OrtSession* recSession_ = nullptr;
    std::string detInputName_;
    std::string detOutputName_;
    std::string recInputName_;
    std::string recOutputName_;
    std::vector<std::string> dictionary_;
};

#endif // AIDIEDIEPASTE_HAS_ORT_HEADER

} // namespace

bool RapidOcrService::AssetPaths::allPresent() const noexcept {
    return fileExistsRegular(dllPath) &&
           fileExistsRegular(detModelPath) &&
           fileExistsRegular(recModelPath);
}

RapidOcrService::RapidOcrService(std::filesystem::path assetRootOverride)
    : assetRootOverride_(std::move(assetRootOverride)) {}

RapidOcrService::~RapidOcrService() {
    shutdown();
}

RapidOcrService::AssetPaths RapidOcrService::resolveAssetPaths() const {
    const std::filesystem::path root =
        assetRootOverride_.empty() ? currentExecutableDir() : assetRootOverride_;
    if (root.empty()) {
        return {};
    }

    AssetPaths paths;
    paths.dllPath = root / L"onnxruntime.dll";
    // Also support cache layout (<cache>/bin/onnxruntime.dll) when explicit override points at cache.
    if (!fileExistsRegular(paths.dllPath) && !assetRootOverride_.empty()) {
        const auto binDll = root / L"bin" / L"onnxruntime.dll";
        if (fileExistsRegular(binDll)) {
            paths.dllPath = binDll;
        }
    }
    paths.detModelPath = root / L"ocr" / L"ch_PP-OCRv4_det_infer.onnx";
    paths.recModelPath = root / L"ocr" / L"ch_PP-OCRv4_rec_infer.onnx";
    return paths;
}

bool RapidOcrService::isRapidOcrAvailable() const {
#if defined(AIDIEDIEPASTE_HAS_ORT_HEADER) && AIDIEDIEPASTE_HAS_ORT_HEADER
    return resolveAssetPaths().allPresent();
#else
    return false;
#endif
}

std::vector<OcrLanguageInfo> RapidOcrService::availableLanguages() const {
    return {};
}

void RapidOcrService::recognizeAsync(OcrRequest request, OcrCallback onDone) {
    if (!onDone) {
        return;
    }

    std::optional<PendingWork> superseded;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) {
            return;
        }
        // Always assign a service-owned monotonic token so independent callers sharing one
        // service instance can never collide or have active requests silently dropped.
        const std::uint64_t token = ++currentToken_;
        activeToken_.store(token, std::memory_order_release);
        releaseRequested_ = false;
        superseded = std::move(pendingWork_);

        if (!workerStarted_) {
            workerStarted_ = true;
            workerThread_ = std::thread(&RapidOcrService::workerLoop, this);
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
        cancelled.engineKind = OcrEngineKind::RapidOcr;
        superseded->callback(superseded->request.requestGeneration, std::move(cancelled));
    }
}

void RapidOcrService::cancelPending(std::uint64_t /*newGeneration*/) {
    std::optional<PendingWork> aborted;
    bool notifyCancelled = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        aborted = std::move(pendingWork_);
        pendingWork_.reset();
        ++currentToken_;
        activeToken_.store(currentToken_, std::memory_order_release);
        notifyCancelled = !shuttingDown_;
    }

    if (notifyCancelled && aborted.has_value() && aborted->callback) {
        OcrResultData cancelled;
        cancelled.ok = false;
        cancelled.errorKind = OcrErrorKind::Cancelled;
        cancelled.engineKind = OcrEngineKind::RapidOcr;
        aborted->callback(aborted->request.requestGeneration, std::move(cancelled));
    }
}

void RapidOcrService::releaseIdleResources() {
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!workerStarted_ || shuttingDown_) {
            return;
        }
        releaseRequested_ = true;
        notify = true;
    }
    if (notify) {
        cv_.notify_one();
    }
}

void RapidOcrService::shutdown() {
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
        threadToJoin = std::move(workerThread_);
    }
    cv_.notify_all();
    if (threadToJoin.joinable()) {
        threadToJoin.join();
    }
}

void RapidOcrService::workerLoop() {
#if defined(AIDIEDIEPASTE_HAS_ORT_HEADER) && AIDIEDIEPASTE_HAS_ORT_HEADER
    OrtRuntimeWorkerState ort;

    for (;;) {
        std::optional<PendingWork> work;
        bool doRelease = false;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (ort.hasLoadedSessions()) {
                const bool woken = cv_.wait_for(
                    lock, kIdleSessionReleaseTimeout, [this]() {
                        return shuttingDown_ || pendingWork_.has_value() || releaseRequested_;
                    });
                if (!woken && !shuttingDown_ && !pendingWork_.has_value()) {
                    doRelease = true;
                }
            } else {
                cv_.wait(lock, [this]() {
                    return shuttingDown_ || pendingWork_.has_value() || releaseRequested_;
                });
            }

            if (shuttingDown_) {
                break;
            }
            if (pendingWork_.has_value()) {
                work = std::move(pendingWork_);
                pendingWork_.reset();
                releaseRequested_ = false;
            } else if (releaseRequested_) {
                releaseRequested_ = false;
                doRelease = true;
            }
        }

        if (doRelease) {
            if (ort.hasLoadedSessions()) {
                ort.releaseSessions();
                (void)::HeapCompact(::GetProcessHeap(), 0);
            }
            continue;
        }

        if (!work.has_value()) {
            continue;
        }

        const std::uint64_t token = work->internalToken;
        const std::uint64_t callerGen = work->request.requestGeneration;
        const auto isCancelled = [&]() noexcept {
            return shuttingDownFlag_.load(std::memory_order_acquire) ||
                   activeToken_.load(std::memory_order_acquire) != token;
        };
        const auto deliverCancelledIfActive = [&]() {
            if (!shuttingDownFlag_.load(std::memory_order_acquire) && work->callback) {
                OcrResultData cancelled;
                cancelled.ok = false;
                cancelled.errorKind = OcrErrorKind::Cancelled;
                cancelled.engineKind = OcrEngineKind::RapidOcr;
                work->callback(callerGen, std::move(cancelled));
            }
        };
        const auto deliverOutcome = [&](OcrResultData&& outcome) {
            if (!work->callback) {
                return;
            }
            if (isCancelled()) {
                deliverCancelledIfActive();
            } else {
                work->callback(callerGen, std::move(outcome));
            }
        };

        OcrResultData result;
        result.engineKind = OcrEngineKind::RapidOcr;

        if (isCancelled()) {
            deliverCancelledIfActive();
            continue;
        }

        if (work->request.image.isNull() ||
            work->request.image.width() <= 0 ||
            work->request.image.height() <= 0) {
            result.errorKind = OcrErrorKind::EmptyImage;
            deliverOutcome(std::move(result));
            continue;
        }

        const AssetPaths assets = resolveAssetPaths();
        if (!assets.allPresent()) {
            result.errorKind = OcrErrorKind::InitFailed;
            result.detail = "RapidOCR assets missing (onnxruntime.dll or ocr/ch_PP-OCRv4_*.onnx)";
            deliverOutcome(std::move(result));
            continue;
        }

        std::string ortError;
        if (!ort.ensureInitialized(assets.dllPath, assets.detModelPath, assets.recModelPath, ortError)) {
            result.errorKind = OcrErrorKind::InitFailed;
            result.detail = std::move(ortError);
            deliverOutcome(std::move(result));
            continue;
        }

        if (isCancelled()) {
            deliverCancelledIfActive();
            continue;
        }

        const int origW = work->request.image.width();
        const int origH = work->request.image.height();
        const QImage flatRgba = flattenAlphaToRgba8888(work->request.image);
        // Release source QImage early on the worker thread.
        work->request.image = QImage();

        if (flatRgba.isNull()) {
            result.errorKind = OcrErrorKind::RecognitionFailed;
            result.detail = "Failed to normalize input image";
            deliverOutcome(std::move(result));
            continue;
        }

        const RgbColor borderColor = computeEdgeMedianColor(flatRgba);
        const QImage padded = padWithBorderColor(flatRgba, kQuietBorderPx, borderColor);
        if (padded.isNull()) {
            result.errorKind = OcrErrorKind::RecognitionFailed;
            result.detail = "Failed to pad input image";
            deliverOutcome(std::move(result));
            continue;
        }

        std::vector<core::DetectedTextBox> boxes;
        if (!ort.runDetection(padded, borderColor, boxes, ortError)) {
            result.errorKind = OcrErrorKind::RecognitionFailed;
            result.detail = std::move(ortError);
            deliverOutcome(std::move(result));
            continue;
        }

        if (isCancelled()) {
            deliverCancelledIfActive();
            continue;
        }

        // Tiny single-line fallback: small cropped UI labels/numbers can be missed by DBNet.
        if (boxes.empty() && origH < kTinyLineFallbackMaxHeightPx && origW >= 4 && origH >= 4) {
            constexpr int kMargin = 4;
            const int bx = std::max(0, kQuietBorderPx - kMargin);
            const int by = std::max(0, kQuietBorderPx - kMargin);
            const int bw = std::min(padded.width() - bx, origW + kMargin * 2);
            const int bh = std::min(padded.height() - by, origH + kMargin * 2);
            if (bw >= 4 && bh >= 4) {
                boxes.push_back(core::DetectedTextBox{
                    .x = bx,
                    .y = by,
                    .width = bw,
                    .height = bh,
                    .score = 1.0f,
                });
            }
        }

        const auto lines = core::groupAndSortTextBoxes(std::move(boxes));
        std::string fullText;
        std::vector<core::OcrTextLineBox> allTextLines;
        bool recFailed = false;

        for (const auto& lineBoxes : lines) {
            if (isCancelled()) {
                break;
            }

            std::vector<std::string> segments;
            std::vector<int> gaps;
            std::vector<core::OcrTextLineBox> rowBoxes;
            segments.reserve(lineBoxes.size());
            rowBoxes.reserve(lineBoxes.size());
            if (lineBoxes.size() > 1U) {
                gaps.reserve(lineBoxes.size() - 1U);
            }

            int heightSum = 0;
            const core::DetectedTextBox* prevKeptBox = nullptr;

            for (const auto& box : lineBoxes) {
                if (isCancelled()) {
                    break;
                }
                const QImage crop = padded.copy(box.x, box.y, box.width, box.height);
                core::CtcDecodeResult decoded;
                if (!ort.runRecognition(crop, decoded, ortError)) {
                    recFailed = true;
                    break;
                }
                if (!decoded.text.empty()) {
                    // Map padded coordinates (including tiny-crop fallback) strictly back to
                    // original unscaled input QImage bounds [0..origW) x [0..origH).
                    const int ox1 = std::clamp(box.left() - kQuietBorderPx, 0, origW);
                    const int oy1 = std::clamp(box.top() - kQuietBorderPx, 0, origH);
                    const int ox2 = std::clamp(box.right() - kQuietBorderPx, 0, origW);
                    const int oy2 = std::clamp(box.bottom() - kQuietBorderPx, 0, origH);
                    if (ox2 > ox1 && oy2 > oy1) {
                        rowBoxes.push_back(core::OcrTextLineBox{
                            .bounds = {ox1, oy1, ox2 - ox1, oy2 - oy1},
                            .text = decoded.text,
                        });
                    }

                    if (prevKeptBox != nullptr) {
                        gaps.push_back(std::max(0, box.left() - prevKeptBox->right()));
                    }
                    segments.push_back(std::move(decoded.text));
                    heightSum += box.height;
                    prevKeptBox = &box;
                }
            }

            if (recFailed || isCancelled()) {
                break;
            }

            if (!rowBoxes.empty()) {
                auto mergedRow = core::mergeAdjacentRowBoxes(rowBoxes);
                for (auto& mergedBox : mergedRow) {
                    allTextLines.push_back(std::move(mergedBox));
                }
            }

            if (!segments.empty()) {
                const int avgHeight =
                    std::max(1, heightSum / static_cast<int>(segments.size()));
                const std::string lineText =
                    core::joinOcrLineSegments(segments, gaps, avgHeight);
                if (!lineText.empty()) {
                    if (!fullText.empty()) {
                        fullText.push_back('\n');
                    }
                    fullText.append(lineText);
                }
            }
        }

        if (isCancelled()) {
            deliverCancelledIfActive();
            continue;
        }

        if (recFailed) {
            result.errorKind = OcrErrorKind::RecognitionFailed;
            result.detail = std::move(ortError);
        } else {
            result.ok = true;
            result.errorKind = OcrErrorKind::None;
            result.usedLanguageTag = "auto";
            result.recognizedText = std::move(fullText);
            result.textLines = std::move(allTextLines);
        }

        deliverOutcome(std::move(result));
    }

    // Safeguard 3: strictly release sessions first, then OrtEnv, before worker thread returns.
    ort.releaseSessions();
    ort.releaseEnv();
#else
    for (;;) {
        std::optional<PendingWork> work;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return shuttingDown_ || pendingWork_.has_value(); });
            if (shuttingDown_) {
                break;
            }
            work = std::move(pendingWork_);
            pendingWork_.reset();
        }
        if (work.has_value() && work->callback &&
            !shuttingDownFlag_.load(std::memory_order_acquire)) {
            OcrResultData result;
            result.engineKind = OcrEngineKind::RapidOcr;
            if (activeToken_.load(std::memory_order_acquire) != work->internalToken) {
                result.errorKind = OcrErrorKind::Cancelled;
            } else {
                result.errorKind = OcrErrorKind::InitFailed;
                result.detail = "Built without onnxruntime_c_api.h (AIDIEDIEPASTE_HAS_ORT_HEADER=0)";
            }
            work->callback(work->request.requestGeneration, std::move(result));
        }
    }
#endif
}

} // namespace aidiediepaste::platform
