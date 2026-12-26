#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <QFont>
#include <QImage>
#include <QPainter>
#include <QString>

#include <cstddef>
#include <optional>

namespace aidiediepaste::ui {

class MosaicCache;

// Unified physical-pixel renderer shared by both live CaptureOverlayWidget preview/cache
// and final Copy/Save flattening (CaptureController::composeCroppedSelection) for 100% WYSIWYG.
class AnnotationRenderer {
public:
    // Shared exact QFont builder used by InlineTextEditor, measureTextPhysicalSize(), and renderText().
    [[nodiscard]] static QFont buildTextFont(
        int pixelSize,
        core::TextFormatStyle format = {},
        const QString& primaryFamily = QStringLiteral("Segoe UI"));

    [[nodiscard]] static core::PhysicalSize measureTextPhysicalSize(
        const core::TextAnnotation& text);

    static void renderItem(QPainter& painter,
                           const core::AnnotationItem& item,
                           core::PhysicalPoint surfaceOriginPhys,
                           const QImage* pixelatedSource = nullptr);

    static void renderDocument(QPainter& painter,
                               const core::AnnotationDocument& document,
                               core::PhysicalPoint surfaceOriginPhys,
                               MosaicCache& mosaicCache,
                               const QImage& untouchedBaseImage,
                               std::optional<std::size_t> skipIndex = std::nullopt,
                               std::optional<core::PhysicalRect> cullGlobalRect = std::nullopt);
};

} // namespace aidiediepaste::ui
