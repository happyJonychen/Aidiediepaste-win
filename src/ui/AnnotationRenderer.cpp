#include "ui/AnnotationRenderer.h"

#include "ui/MosaicCache.h"

#include <QAbstractTextDocumentLayout>
#include <QColor>
#include <QFont>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPalette>
#include <QPen>
#include <QPolygonF>
#include <QStringList>
#include <QTextDocument>
#include <QTextOption>

#include <algorithm>
#include <cmath>

namespace aidiediepaste::ui {
namespace {

QColor toQColor(core::RgbaColor c) {
    return QColor(c.r, c.g, c.b, c.a);
}

void renderBox(QPainter& painter,
               const core::BoxAnnotation& box,
               core::PhysicalPoint origin) {
    if (box.bounds.isEmpty() || box.strokeWidthPx <= 0) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(toQColor(box.color),
             static_cast<qreal>(box.strokeWidthPx),
             Qt::SolidLine,
             Qt::SquareCap,
             Qt::MiterJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    const QRectF localRect(static_cast<qreal>(box.bounds.x - origin.x),
                           static_cast<qreal>(box.bounds.y - origin.y),
                           static_cast<qreal>(box.bounds.width),
                           static_cast<qreal>(box.bounds.height));
    painter.drawRect(localRect);
    painter.restore();
}

void renderArrow(QPainter& painter,
                 const core::ArrowAnnotation& arrow,
                 core::PhysicalPoint origin) {
    if (arrow.start == arrow.end || arrow.strokeWidthPx <= 0) {
        return;
    }

    const QPointF p1(static_cast<qreal>(arrow.start.x - origin.x),
                     static_cast<qreal>(arrow.start.y - origin.y));
    const QPointF p2(static_cast<qreal>(arrow.end.x - origin.x),
                     static_cast<qreal>(arrow.end.y - origin.y));
    const qreal dx = p2.x() - p1.x();
    const qreal dy = p2.y() - p1.y();
    const qreal len = std::hypot(dx, dy);
    if (len < 1.0) {
        return;
    }

    const qreal ux = dx / len;
    const qreal uy = dy / len;
    const qreal nx = -uy;
    const qreal ny = ux;

    const qreal stroke = static_cast<qreal>(arrow.strokeWidthPx);
    const QColor color = toQColor(arrow.color);
    const bool isDashed = (arrow.strokeStyle == core::LineStrokeStyle::Dashed);

    QPen shaftPen(color,
                  stroke,
                  isDashed ? Qt::CustomDashLine : Qt::SolidLine,
                  isDashed ? Qt::FlatCap : Qt::RoundCap,
                  Qt::RoundJoin);
    if (isDashed) {
        // Dash units scale with strokeWidthPx (already DPR-scaled physical pixels) for 100% WYSIWYG.
        shaftPen.setDashPattern({4.0, 3.0});
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (arrow.headStyle == core::LineHeadStyle::None) {
        painter.setPen(shaftPen);
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(p1, p2);
        painter.restore();
        return;
    }

    const qreal headLen = std::clamp(stroke * 4.2, 12.0, len * 0.65);
    const qreal headHalfW = headLen * 0.44;
    const qreal neckOffset = headLen * 0.78;

    const QPointF shaftEnd(p2.x() - ux * neckOffset, p2.y() - uy * neckOffset);
    const QPointF baseCenter(p2.x() - ux * headLen, p2.y() - uy * headLen);
    const QPointF leftWing(baseCenter.x() + nx * headHalfW, baseCenter.y() + ny * headHalfW);
    const QPointF rightWing(baseCenter.x() - nx * headHalfW, baseCenter.y() - ny * headHalfW);

    if (len > neckOffset) {
        painter.setPen(shaftPen);
        painter.drawLine(p1, shaftEnd);
    }

    // Always fill arrowhead solid with Qt::NoPen so dashed arrows never have dashed head outlines.
    QPolygonF head;
    head << p2 << leftWing << shaftEnd << rightWing;
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPolygon(head);
    painter.restore();
}

void renderBrush(QPainter& painter,
                 const core::BrushAnnotation& brush,
                 core::PhysicalPoint origin) {
    if (brush.points.empty() || brush.strokeWidthPx <= 0) {
        return;
    }

    const QColor color = toQColor(brush.color);
    const qreal stroke = static_cast<qreal>(brush.strokeWidthPx);
    const auto toLocal = [origin](core::PhysicalPoint p) -> QPointF {
        return {static_cast<qreal>(p.x - origin.x), static_cast<qreal>(p.y - origin.y)};
    };

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (brush.points.size() == 1U) {
        const qreal radius = stroke * 0.5;
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(toLocal(brush.points.front()), radius, radius);
        painter.restore();
        return;
    }

    QPen pen(color, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    if (brush.points.size() == 2U) {
        painter.drawLine(toLocal(brush.points[0]), toLocal(brush.points[1]));
        painter.restore();
        return;
    }

    // Smooth C1-continuous quadratic-Bezier midpoint spline passing smoothly through midpoints
    // while anchored cleanly at exact start (P_0) and end (P_{n-1}) points.
    QPainterPath path;
    const QPointF p0 = toLocal(brush.points[0]);
    const QPointF p1 = toLocal(brush.points[1]);
    path.moveTo(p0);
    path.lineTo((p0 + p1) * 0.5);
    for (std::size_t i = 1U; i + 1U < brush.points.size(); ++i) {
        const QPointF cur = toLocal(brush.points[i]);
        const QPointF next = toLocal(brush.points[i + 1U]);
        path.quadTo(cur, (cur + next) * 0.5);
    }
    path.lineTo(toLocal(brush.points.back()));
    painter.drawPath(path);
    painter.restore();
}

void configureTextDocument(QTextDocument& doc, const core::TextAnnotation& text) {
    const QFont font = AnnotationRenderer::buildTextFont(
        text.fontPixelSize,
        text.formatStyle(),
        QString::fromStdString(text.fontFamily));

    doc.setDocumentMargin(0.0);
    doc.setDefaultFont(font);
    QTextOption opt = doc.defaultTextOption();
    opt.setWrapMode(text.wrapWidthPx > 0 ? QTextOption::WrapAtWordBoundaryOrAnywhere
                                         : QTextOption::NoWrap);
    doc.setDefaultTextOption(opt);
    doc.setPlainText(QString::fromUtf8(text.utf8Text.data(),
                                       static_cast<qsizetype>(text.utf8Text.size())));
    if (text.wrapWidthPx > 0) {
        doc.setTextWidth(static_cast<qreal>(text.wrapWidthPx));
    }
}

void renderText(QPainter& painter,
                const core::TextAnnotation& text,
                core::PhysicalPoint origin) {
    if (text.utf8Text.empty() || text.fontPixelSize <= 0) {
        return;
    }

    // Using QTextDocument with the exact same QFont + WrapMode as InlineTextEditor preserves
    // pixel-for-pixel CJK/Latin baseline, wrapping, and formatting parity.
    QTextDocument doc;
    configureTextDocument(doc, text);

    painter.save();
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.translate(static_cast<qreal>(text.anchor.x - origin.x),
                      static_cast<qreal>(text.anchor.y - origin.y));
    QAbstractTextDocumentLayout::PaintContext ctx;
    ctx.palette.setColor(QPalette::Text, toQColor(text.color));
    doc.documentLayout()->draw(&painter, ctx);
    painter.restore();
}

void renderMosaic(QPainter& painter,
                  const core::MosaicAnnotation& mosaic,
                  core::PhysicalPoint origin,
                  const QImage* pixelatedSource) {
    if (pixelatedSource == nullptr || pixelatedSource->isNull()) {
        return;
    }

    const QRect imgRect = pixelatedSource->rect();

    if (mosaic.shape == core::MosaicShape::Rect) {
        if (mosaic.rect.isEmpty()) {
            return;
        }
        const QRect localRect(mosaic.rect.x - origin.x,
                              mosaic.rect.y - origin.y,
                              mosaic.rect.width,
                              mosaic.rect.height);
        const QRect clipped = localRect.intersected(imgRect);
        if (clipped.isEmpty()) {
            return;
        }
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.drawImage(clipped, *pixelatedSource, clipped);
        painter.restore();
        return;
    }

    if (mosaic.points.empty() || mosaic.brushWidthPx <= 0) {
        return;
    }

    QPainterPath clipPath;
    const qreal width = static_cast<qreal>(mosaic.brushWidthPx);

    if (mosaic.points.size() == 1) {
        const QPointF center(static_cast<qreal>(mosaic.points.front().x - origin.x),
                             static_cast<qreal>(mosaic.points.front().y - origin.y));
        const qreal radius = width * 0.5;
        clipPath.addEllipse(center, radius, radius);
    } else {
        QPainterPath strokePath;
        strokePath.moveTo(static_cast<qreal>(mosaic.points.front().x - origin.x),
                          static_cast<qreal>(mosaic.points.front().y - origin.y));
        for (std::size_t i = 1; i < mosaic.points.size(); ++i) {
            strokePath.lineTo(static_cast<qreal>(mosaic.points[i].x - origin.x),
                              static_cast<qreal>(mosaic.points[i].y - origin.y));
        }
        QPainterPathStroker stroker;
        stroker.setWidth(width);
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        clipPath = stroker.createStroke(strokePath);
    }

    const QRect blitBounds = clipPath.boundingRect().toAlignedRect().intersected(imgRect);
    if (blitBounds.isEmpty()) {
        return;
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter.setClipPath(clipPath, Qt::IntersectClip);
    painter.drawImage(blitBounds, *pixelatedSource, blitBounds);
    painter.restore();
}

} // namespace

QFont AnnotationRenderer::buildTextFont(int pixelSize,
                                        core::TextFormatStyle format,
                                        const QString& primaryFamily) {
    QFont font;
    QStringList families;
    if (!primaryFamily.isEmpty()) {
        families << primaryFamily;
    } else {
        families << QStringLiteral("Segoe UI");
    }
    if (families.front().compare(QStringLiteral("Microsoft YaHei UI"), Qt::CaseInsensitive) != 0) {
        families << QStringLiteral("Microsoft YaHei UI");
    }
    font.setFamilies(families);
    font.setPixelSize(std::max(1, pixelSize));
    font.setBold(format.bold);
    font.setItalic(format.italic);
    font.setUnderline(format.underline);
    font.setStrikeOut(format.strikethrough);
    return font;
}

core::PhysicalSize AnnotationRenderer::measureTextPhysicalSize(const core::TextAnnotation& text) {
    if (text.utf8Text.empty() || text.fontPixelSize <= 0) {
        return {};
    }

    QTextDocument doc;
    configureTextDocument(doc, text);

    const QSizeF sz = doc.size();
    const int measuredW = std::max(1, static_cast<int>(std::ceil(sz.width())));
    const int measuredH = std::max(1, static_cast<int>(std::ceil(sz.height())));
    return {
        text.wrapWidthPx > 0 ? std::max(text.wrapWidthPx, measuredW) : measuredW,
        measuredH,
    };
}

void AnnotationRenderer::renderItem(QPainter& painter,
                                    const core::AnnotationItem& item,
                                    core::PhysicalPoint surfaceOriginPhys,
                                    const QImage* pixelatedSource) {
    std::visit(
        [&](const auto& shape) {
            using T = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<T, core::BoxAnnotation>) {
                renderBox(painter, shape, surfaceOriginPhys);
            } else if constexpr (std::is_same_v<T, core::ArrowAnnotation>) {
                renderArrow(painter, shape, surfaceOriginPhys);
            } else if constexpr (std::is_same_v<T, core::BrushAnnotation>) {
                renderBrush(painter, shape, surfaceOriginPhys);
            } else if constexpr (std::is_same_v<T, core::TextAnnotation>) {
                renderText(painter, shape, surfaceOriginPhys);
            } else if constexpr (std::is_same_v<T, core::MosaicAnnotation>) {
                renderMosaic(painter, shape, surfaceOriginPhys, pixelatedSource);
            }
        },
        item);
}

void AnnotationRenderer::renderDocument(QPainter& painter,
                                        const core::AnnotationDocument& document,
                                        core::PhysicalPoint surfaceOriginPhys,
                                        MosaicCache& mosaicCache,
                                        const QImage& untouchedBaseImage,
                                        std::optional<std::size_t> skipIndex,
                                        std::optional<core::PhysicalRect> cullGlobalRect,
                                        core::AnnotationRenderFilter filter) {
    const auto& items = document.items();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (skipIndex.has_value() && i == *skipIndex) {
            continue;
        }
        const auto& item = items[i];
        if (!core::matchesAnnotationRenderFilter(item, filter)) {
            continue;
        }
        if (cullGlobalRect.has_value() &&
            core::annotationBounds(item).intersected(*cullGlobalRect).isEmpty()) {
            continue;
        }
        const QImage* pixelated = nullptr;
        if (const auto* mosaic = std::get_if<core::MosaicAnnotation>(&item)) {
            pixelated = mosaicCache.getOrBuild(
                untouchedBaseImage, mosaic->blockSizePx, surfaceOriginPhys);
        }
        renderItem(painter, item, surfaceOriginPhys, pixelated);
    }
}

} // namespace aidiediepaste::ui
