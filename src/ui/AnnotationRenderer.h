#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/capture/GeometryTypes.h"

#include <QImage>
#include <QPainter>

namespace aidiediepaste::ui {

class MosaicCache;

// Unified physical-pixel renderer shared by both live CaptureOverlayWidget preview/cache
// and final Copy/Save flattening (CaptureController::composeCroppedSelection) for 100% WYSIWYG.
class AnnotationRenderer {
public:
    static void renderItem(QPainter& painter,
                           const core::AnnotationItem& item,
                           core::PhysicalPoint surfaceOriginPhys,
                           const QImage* pixelatedSource = nullptr);

    static void renderDocument(QPainter& painter,
                               const core::AnnotationDocument& document,
                               core::PhysicalPoint surfaceOriginPhys,
                               MosaicCache& mosaicCache,
                               const QImage& untouchedBaseImage);
};

} // namespace aidiediepaste::ui
