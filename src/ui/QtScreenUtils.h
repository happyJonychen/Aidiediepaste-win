#pragma once

#include "core/capture/MonitorScreenMatcher.h"

#include <QGuiApplication>
#include <QRect>
#include <QScreen>

#include <vector>

namespace aidiediepaste::ui {

// Resolves the best live QScreen* for a MonitorDescriptor using matchedScreenName,
// Windows display device id, exact logical geometry, and geometry/DPR fallback.
inline QScreen* findBestQtScreenForDescriptor(const core::MonitorDescriptor& desc) {
    if (QGuiApplication::instance() == nullptr) {
        return nullptr;
    }

    const QList<QScreen*> rawScreens = QGuiApplication::screens();
    const QScreen* primaryScreen = QGuiApplication::primaryScreen();

    std::vector<QScreen*> validScreens;
    std::vector<core::QtScreenSnapshot> snapshots;
    validScreens.reserve(static_cast<std::size_t>(rawScreens.size()));
    snapshots.reserve(static_cast<std::size_t>(rawScreens.size()));

    for (QScreen* screen : rawScreens) {
        if (screen == nullptr) {
            continue;
        }
        const QRect g = screen->geometry();
        validScreens.push_back(screen);
        snapshots.push_back(core::QtScreenSnapshot{
            .name = screen->name().toStdString(),
            .logicalGeometry = {g.x(), g.y(), g.width(), g.height()},
            .devicePixelRatio = screen->devicePixelRatio(),
            .isPrimary = (screen == primaryScreen),
        });
    }

    const int bestIdx = core::findBestQtScreenIndexForDescriptor(desc, snapshots);
    if (bestIdx >= 0 && static_cast<std::size_t>(bestIdx) < validScreens.size()) {
        return validScreens[static_cast<std::size_t>(bestIdx)];
    }
    return nullptr;
}

} // namespace aidiediepaste::ui
