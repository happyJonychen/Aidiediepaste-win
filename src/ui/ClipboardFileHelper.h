#pragma once

#include "core/i18n/AppLanguage.h"

#include <QImage>
#include <QObject>
#include <QString>

#include <cstdint>
#include <functional>

namespace aidiediepaste::ui {

// Shared off-GUI-thread PNG staging and stale temp-file pruning helper for Copy Image as File (CF_HDROP).
// Stages PNGs under %TEMP%\Aidiediepaste\clipboard\ (strictly non-admin, zero <exe_dir> writes)
// on QThreadPool::globalInstance() and exposes a single global clipboard-write generation token
// shared across CaptureController and PinWindow so older background encodes never clobber newer copies.
class ClipboardFileHelper {
public:
    using CompletionCallback = std::function<void(bool ok, const QString& pathOrError)>;

    [[nodiscard]] static std::uint64_t advanceClipboardGeneration() noexcept;
    [[nodiscard]] static std::uint64_t currentClipboardGeneration() noexcept;

    [[nodiscard]] static QString stagingDirectoryPath();

    // Schedules a best-effort async stale-file cleanup pass on QThreadPool (zero GUI-thread disk I/O).
    static void scheduleStartupCleanup();

    // Encodes `image` to a collision-safe PNG in %TEMP%\Aidiediepaste\clipboard\ and prunes stale
    // temp files off the GUI thread, then posts the result back to the GUI thread guarded by
    // `contextReceiver`.
    static void stagePngForClipboardAsync(QImage image,
                                          core::ResolvedLanguage lang,
                                          QObject* contextReceiver,
                                          CompletionCallback onFinished);
};

} // namespace aidiediepaste::ui
