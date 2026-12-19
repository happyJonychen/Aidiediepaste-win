#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <functional>

namespace aidiediepaste::core {
class AppSettings;
}

namespace aidiediepaste::ui {

class LocalizationManager;

// Shared native Save dialog + off-GUI-thread QThreadPool PNG/JPEG encoder/writer.
// Reused by both CaptureController and PinWindow so all disk I/O stays off the GUI thread.
class ImageSaveHelper {
public:
    using FailureCallback = std::function<void(const QString& title, const QString& message)>;

    static void promptAndSaveAsync(QImage image,
                                   core::AppSettings& settings,
                                   const LocalizationManager& localization,
                                   QObject* contextReceiver,
                                   FailureCallback onFailure);
};

} // namespace aidiediepaste::ui
