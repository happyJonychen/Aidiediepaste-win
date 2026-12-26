#include "ui/OverlayTranslationRenderer.h"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QRectF>
#include <QString>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace aidiediepaste::ui {
namespace {

constexpr int kPatchPadPx = 2;
constexpr int kSiblingGapPx = 2;
constexpr int kMinOverlayFontPx = 9;
constexpr int kMaxOverlayFontPx = 48;

[[nodiscard]] QColor toQColor(core::RgbaColor c) noexcept {
    return QColor(c.r, c.g, c.b, c.a);
}

[[nodiscard]] QFont makeOverlayFont(int pixelSize) {
    QFont font;
    font.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei UI")});
    font.setPixelSize(std::clamp(pixelSize, kMinOverlayFontPx, kMaxOverlayFontPx));
    font.setWeight(QFont::Normal);
    return font;
}

[[nodiscard]] int rectRightExcl(const QRect& r) noexcept {
    return r.x() + r.width();
}

[[nodiscard]] int rectBottomExcl(const QRect& r) noexcept {
    return r.y() + r.height();
}

[[nodiscard]] bool rectsOverlapExcl(const QRect& a, const QRect& b) noexcept {
    if (a.isEmpty() || b.isEmpty()) {
        return false;
    }
    return a.x() < rectRightExcl(b) && rectRightExcl(a) > b.x() &&
           a.y() < rectBottomExcl(b) && rectBottomExcl(a) > b.y();
}

[[nodiscard]] bool spansOverlap1D(int aStart, int aEnd, int bStart, int bEnd) noexcept {
    return aStart < bEnd && aEnd > bStart;
}

[[nodiscard]] QRect clampAndPadBounds(core::PhysicalRect bounds, int imageW, int imageH) noexcept {
    if (bounds.isEmpty() || imageW <= 0 || imageH <= 0) {
        return {};
    }
    const int x1 = std::clamp(bounds.left(), 0, imageW);
    const int y1 = std::clamp(bounds.top(), 0, imageH);
    const int x2 = std::clamp(bounds.right(), 0, imageW);
    const int y2 = std::clamp(bounds.bottom(), 0, imageH);
    if (x2 <= x1 || y2 <= y1) {
        return {};
    }

    const int px1 = std::max(0, x1 - kPatchPadPx);
    const int py1 = std::max(0, y1 - kPatchPadPx);
    const int px2 = std::min(imageW, x2 + kPatchPadPx);
    const int py2 = std::min(imageH, y2 + kPatchPadPx);
    if (px2 <= px1 || py2 <= py1) {
        return {};
    }
    return QRect(px1, py1, px2 - px1, py2 - py1);
}

[[nodiscard]] QRect innerTextRect(const QRect& drawRect) noexcept {
    const int padX = (drawRect.width() >= 12) ? 2 : 1;
    const int padY = (drawRect.height() >= 10) ? 1 : 0;
    const int w = std::max(1, drawRect.width() - padX * 2);
    const int h = std::max(1, drawRect.height() - padY * 2);
    return QRect(drawRect.x() + padX, drawRect.y() + padY, w, h);
}

[[nodiscard]] bool textFitsInRect(const QString& text,
                                  int fontPx,
                                  const QRect& drawRect,
                                  int wrapFlag) {
    const QRect inner = innerTextRect(drawRect);
    const QFontMetrics fm(makeOverlayFont(fontPx));
    const QRect measured = fm.boundingRect(
        QRect(0, 0, inner.width(), 100000),
        Qt::AlignLeft | Qt::AlignTop | wrapFlag,
        text);
    return measured.width() <= inner.width() && measured.height() <= inner.height();
}

[[nodiscard]] std::optional<int> bestFittingFontSize(const QString& text,
                                                     const QRect& drawRect,
                                                     int minFontPx,
                                                     int maxFontPx,
                                                     int wrapFlag) {
    if (drawRect.isEmpty() || minFontPx > maxFontPx) {
        return std::nullopt;
    }
    if (!textFitsInRect(text, minFontPx, drawRect, wrapFlag)) {
        return std::nullopt;
    }
    int lo = minFontPx;
    int hi = maxFontPx;
    int best = minFontPx;
    while (lo <= hi) {
        const int mid = lo + (hi - lo) / 2;
        if (textFitsInRect(text, mid, drawRect, wrapFlag)) {
            best = mid;
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return best;
}

[[nodiscard]] bool collidesWithAnySibling(const QRect& candidate,
                                          const QRect& baseRect,
                                          std::size_t selfIdx,
                                          const std::vector<QRect>& siblingRects) noexcept {
    for (std::size_t j = 0; j < siblingRects.size(); ++j) {
        if (j == selfIdx || siblingRects[j].isEmpty()) {
            continue;
        }
        // Only disallow introducing a NEW collision (or expanding deeper into an already
        // unrelated box). Siblings already overlapping baseRect are ignored so pre-existing
        // tight OCR regions still render cleanly.
        if (rectsOverlapExcl(baseRect, siblingRects[j])) {
            continue;
        }
        const QRect guarded(siblingRects[j].x() - kSiblingGapPx,
                            siblingRects[j].y() - kSiblingGapPx,
                            siblingRects[j].width() + kSiblingGapPx * 2,
                            siblingRects[j].height() + kSiblingGapPx * 2);
        if (rectsOverlapExcl(candidate, guarded)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] int computeMaxRightSlack(const QRect& baseRect,
                                       std::size_t selfIdx,
                                       const std::vector<QRect>& siblingRects,
                                       int imageW,
                                       int maxExpandPx) noexcept {
    const int baseRight = rectRightExcl(baseRect);
    int limitRight = std::min(imageW, baseRight + maxExpandPx);
    for (std::size_t j = 0; j < siblingRects.size(); ++j) {
        if (j == selfIdx || siblingRects[j].isEmpty() || rectsOverlapExcl(baseRect, siblingRects[j])) {
            continue;
        }
        const QRect& sib = siblingRects[j];
        if (!spansOverlap1D(baseRect.y() - kSiblingGapPx,
                            rectBottomExcl(baseRect) + kSiblingGapPx,
                            sib.y(),
                            rectBottomExcl(sib))) {
            continue;
        }
        if (sib.x() >= baseRight) {
            limitRight = std::min(limitRight, sib.x() - kSiblingGapPx);
        }
    }
    return std::max(0, limitRight - baseRight);
}

[[nodiscard]] int computeMaxLeftSlack(const QRect& baseRect,
                                      std::size_t selfIdx,
                                      const std::vector<QRect>& siblingRects,
                                      int maxExpandPx) noexcept {
    int limitLeft = std::max(0, baseRect.x() - maxExpandPx);
    for (std::size_t j = 0; j < siblingRects.size(); ++j) {
        if (j == selfIdx || siblingRects[j].isEmpty() || rectsOverlapExcl(baseRect, siblingRects[j])) {
            continue;
        }
        const QRect& sib = siblingRects[j];
        if (!spansOverlap1D(baseRect.y() - kSiblingGapPx,
                            rectBottomExcl(baseRect) + kSiblingGapPx,
                            sib.y(),
                            rectBottomExcl(sib))) {
            continue;
        }
        const int sibRight = rectRightExcl(sib);
        if (sibRight <= baseRect.x()) {
            limitLeft = std::max(limitLeft, sibRight + kSiblingGapPx);
        }
    }
    return std::max(0, baseRect.x() - limitLeft);
}

[[nodiscard]] int computeMaxBottomSlack(const QRect& horizRect,
                                        const QRect& baseRect,
                                        std::size_t selfIdx,
                                        const std::vector<QRect>& siblingRects,
                                        int imageH,
                                        int maxExpandPx) noexcept {
    const int baseBottom = rectBottomExcl(horizRect);
    int limitBottom = std::min(imageH, baseBottom + maxExpandPx);
    for (std::size_t j = 0; j < siblingRects.size(); ++j) {
        if (j == selfIdx || siblingRects[j].isEmpty() || rectsOverlapExcl(baseRect, siblingRects[j])) {
            continue;
        }
        const QRect& sib = siblingRects[j];
        if (!spansOverlap1D(horizRect.x() - kSiblingGapPx,
                            rectRightExcl(horizRect) + kSiblingGapPx,
                            sib.x(),
                            rectRightExcl(sib))) {
            continue;
        }
        if (sib.y() >= baseBottom) {
            limitBottom = std::min(limitBottom, sib.y() - kSiblingGapPx);
        }
    }
    return std::max(0, limitBottom - baseBottom);
}

[[nodiscard]] int chooseTextFlags(const QString& text,
                                  const QRect& drawRect,
                                  int fontPx,
                                  int avgLineH,
                                  bool wrapAnywhere) {
    const int wrapFlag = wrapAnywhere
                             ? static_cast<int>(Qt::TextWordWrap | Qt::TextWrapAnywhere)
                             : static_cast<int>(Qt::TextWordWrap);
    const QRect inner = innerTextRect(drawRect);
    const QFontMetrics fm(makeOverlayFont(fontPx));
    const QRect measured = fm.boundingRect(
        QRect(0, 0, inner.width(), 100000),
        Qt::AlignLeft | Qt::AlignTop | wrapFlag,
        text);

    const bool isSingleLineVisual =
        !text.contains(QLatin1Char('\n')) &&
        measured.height() <= std::max(fm.height() + 4, static_cast<int>(std::lround(fm.lineSpacing() * 1.35)));

    if (isSingleLineVisual && drawRect.height() <= std::max(avgLineH * 2, fm.height() * 2)) {
        // Short pill/button/badge boxes look cleanest centered; wider labels align left-vcenter.
        if (drawRect.width() <= std::max(110, avgLineH * 7)) {
            return static_cast<int>(Qt::AlignCenter) | wrapFlag;
        }
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter) | wrapFlag;
    }

    return static_cast<int>(Qt::AlignLeft | Qt::AlignTop) | wrapFlag;
}

} // namespace

std::vector<OverlayTranslationRenderer::PatchLayout> OverlayTranslationRenderer::computeLayouts(
    std::span<const OverlayTranslatedPatch> patches,
    int imageWidth,
    int imageHeight) {
    std::vector<PatchLayout> layouts(patches.size());
    if (patches.empty() || imageWidth <= 0 || imageHeight <= 0) {
        return layouts;
    }

    // Track working rects: initially every patch's padded bounds; as each patch finalizes,
    // its entry updates to its finalized drawRect so subsequent patches never collide with it.
    std::vector<QRect> workingRects(patches.size());
    for (std::size_t i = 0; i < patches.size(); ++i) {
        workingRects[i] = clampAndPadBounds(patches[i].bounds, imageWidth, imageHeight);
    }

    for (std::size_t i = 0; i < patches.size(); ++i) {
        const auto& patch = patches[i];
        const QRect baseRect = workingRects[i];
        if (baseRect.isEmpty() || patch.translatedText.empty()) {
            continue;
        }

        const QString text = QString::fromUtf8(
            patch.translatedText.data(), static_cast<qsizetype>(patch.translatedText.size()));
        if (text.trimmed().isEmpty()) {
            continue;
        }

        const int avgLineH =
            patch.averageLineHeightPx > 0 ? patch.averageLineHeightPx : baseRect.height();
        const int targetMax = static_cast<int>(std::lround(std::max(12.0, avgLineH * 0.82)));
        const int maxFontPx = std::clamp(
            std::min(targetMax, std::max(kMinOverlayFontPx, baseRect.height() - 2)),
            kMinOverlayFontPx,
            kMaxOverlayFontPx);
        const int comfortableFontPx = std::clamp(
            static_cast<int>(std::lround(maxFontPx * 0.78)),
            kMinOverlayFontPx,
            maxFontPx);

        QRect chosenRect = baseRect;
        std::optional<int> chosenFont =
            bestFittingFontSize(text, baseRect, kMinOverlayFontPx, maxFontPx, Qt::TextWordWrap);

        // If the translated text overflows or shrinks below comfortable readability inside baseRect,
        // try bounded collision-free expansion clamped strictly to image bounds & sibling gaps.
        if (!chosenFont.has_value() || *chosenFont < comfortableFontPx) {
            const int maxExpandX = std::clamp(std::max(baseRect.width(), avgLineH * 6), 36, 240);
            const int maxExpandY = std::clamp(std::max(baseRect.height(), avgLineH * 3), 24, 140);

            const int rightSlack =
                computeMaxRightSlack(baseRect, i, workingRects, imageWidth, maxExpandX);
            const int leftSlack =
                computeMaxLeftSlack(baseRect, i, workingRects, maxExpandX / 2);

            std::vector<QRect> candidates;
            candidates.reserve(8);

            const auto pushCandidate = [&](const QRect& cand) {
                if (cand.isEmpty() || cand == baseRect) {
                    return;
                }
                if (cand.x() < 0 || cand.y() < 0 ||
                    rectRightExcl(cand) > imageWidth || rectBottomExcl(cand) > imageHeight) {
                    return;
                }
                if (collidesWithAnySibling(cand, baseRect, i, workingRects)) {
                    return;
                }
                candidates.push_back(cand);
            };

            if (rightSlack > 0) {
                if (rightSlack >= 8) {
                    pushCandidate(QRect(baseRect.x(),
                                        baseRect.y(),
                                        baseRect.width() + rightSlack / 2,
                                        baseRect.height()));
                }
                pushCandidate(QRect(baseRect.x(),
                                    baseRect.y(),
                                    baseRect.width() + rightSlack,
                                    baseRect.height()));
            }
            if (leftSlack > 0) {
                const int halfLeft = std::max(1, leftSlack / 2);
                const int halfRight = rightSlack / 2;
                pushCandidate(QRect(baseRect.x() - halfLeft,
                                    baseRect.y(),
                                    baseRect.width() + halfLeft + halfRight,
                                    baseRect.height()));
                pushCandidate(QRect(baseRect.x() - leftSlack,
                                    baseRect.y(),
                                    baseRect.width() + leftSlack + rightSlack,
                                    baseRect.height()));
            }

            const QRect fullRightRect(baseRect.x(),
                                      baseRect.y(),
                                      baseRect.width() + rightSlack,
                                      baseRect.height());
            const int bottomSlackBase =
                computeMaxBottomSlack(baseRect, baseRect, i, workingRects, imageHeight, maxExpandY);
            if (bottomSlackBase > 0) {
                pushCandidate(QRect(baseRect.x(),
                                    baseRect.y(),
                                    baseRect.width(),
                                    baseRect.height() + bottomSlackBase));
            }
            const int bottomSlackRight = computeMaxBottomSlack(
                fullRightRect, baseRect, i, workingRects, imageHeight, maxExpandY);
            if (rightSlack > 0 && bottomSlackRight > 0) {
                if (bottomSlackRight >= 8) {
                    pushCandidate(QRect(fullRightRect.x(),
                                        fullRightRect.y(),
                                        fullRightRect.width(),
                                        fullRightRect.height() + bottomSlackRight / 2));
                }
                pushCandidate(QRect(fullRightRect.x(),
                                    fullRightRect.y(),
                                    fullRightRect.width(),
                                    fullRightRect.height() + bottomSlackRight));
            }

            const QRect fullHorizRect(baseRect.x() - leftSlack,
                                      baseRect.y(),
                                      baseRect.width() + leftSlack + rightSlack,
                                      baseRect.height());
            const int bottomSlackFull = computeMaxBottomSlack(
                fullHorizRect, baseRect, i, workingRects, imageHeight, maxExpandY);
            if (leftSlack > 0 && bottomSlackFull > 0) {
                pushCandidate(QRect(fullHorizRect.x(),
                                    fullHorizRect.y(),
                                    fullHorizRect.width(),
                                    fullHorizRect.height() + bottomSlackFull));
            }

            for (const QRect& cand : candidates) {
                const int candMaxFont = std::clamp(
                    std::min(targetMax, std::max(kMinOverlayFontPx, cand.height() - 2)),
                    kMinOverlayFontPx,
                    kMaxOverlayFontPx);
                const std::optional<int> candFont = bestFittingFontSize(
                    text, cand, kMinOverlayFontPx, candMaxFont, Qt::TextWordWrap);
                if (!candFont.has_value()) {
                    continue;
                }
                const bool strictlyBetter =
                    !chosenFont.has_value() || *candFont > *chosenFont;
                if (strictlyBetter) {
                    chosenRect = cand;
                    chosenFont = candFont;
                    if (*chosenFont >= comfortableFontPx) {
                        break;
                    }
                }
            }

            // If still overflowing at min font with strict word boundaries (e.g. a single very long
            // unbreakable URL/identifier in a tight box), expand to the largest collision-free
            // candidate and allow character wrap as a last resort.
            if (!chosenFont.has_value() && !candidates.empty()) {
                const auto bestLargest = std::max_element(
                    candidates.begin(),
                    candidates.end(),
                    [](const QRect& a, const QRect& b) {
                        return static_cast<long long>(a.width()) * a.height() <
                               static_cast<long long>(b.width()) * b.height();
                    });
                chosenRect = *bestLargest;
                chosenFont = bestFittingFontSize(
                    text,
                    chosenRect,
                    kMinOverlayFontPx,
                    maxFontPx,
                    Qt::TextWordWrap | Qt::TextWrapAnywhere);
            }
        }

        const bool useWrapAnywhere = !chosenFont.has_value() ||
            !textFitsInRect(text, *chosenFont, chosenRect, Qt::TextWordWrap);
        const int finalFontPx = chosenFont.value_or(kMinOverlayFontPx);

        workingRects[i] = chosenRect;
        layouts[i] = PatchLayout{
            chosenRect,
            finalFontPx,
            chooseTextFlags(text, chosenRect, finalFontPx, avgLineH, useWrapAnywhere),
        };
    }

    return layouts;
}

void OverlayTranslationRenderer::renderCachedOverlayPatches(
    QPainter& painter,
    QPointF originOffset,
    double scaleX,
    double scaleY,
    std::span<const OverlayTranslatedPatch> patches,
    std::span<const PatchLayout> layouts,
    std::optional<QRect> dirtyLogicalRect) {
    if (patches.empty() || layouts.size() != patches.size() || scaleX <= 0.0 || scaleY <= 0.0) {
        return;
    }

    // Strictly isolate transform & render hints so live CaptureOverlayWidget rendering matches
    // composeTranslatedImage() 1:1 across 100%-200% DPI without leaking state to committedPixmap_.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.translate(originOffset);
    painter.scale(scaleX, scaleY);

    for (std::size_t i = 0; i < patches.size(); ++i) {
        const auto& patch = patches[i];
        const auto& layout = layouts[i];
        if (!layout.drawRect.isValid() || layout.drawRect.isEmpty() || patch.translatedText.empty()) {
            continue;
        }

        if (dirtyLogicalRect.has_value()) {
            const QRectF mappedLogical(
                originOffset.x() + static_cast<double>(layout.drawRect.x()) * scaleX,
                originOffset.y() + static_cast<double>(layout.drawRect.y()) * scaleY,
                static_cast<double>(layout.drawRect.width()) * scaleX,
                static_cast<double>(layout.drawRect.height()) * scaleY);
            const QRect mappedAligned = mappedLogical.toAlignedRect().adjusted(-2, -2, 2, 2);
            if (!mappedAligned.intersects(*dirtyLogicalRect)) {
                continue;
            }
        }

        const qreal cornerRadius = std::clamp(
            static_cast<qreal>(std::min(layout.drawRect.width(), layout.drawRect.height())) * 0.14,
            2.0,
            5.0);

        painter.save();
        painter.setClipRect(QRectF(layout.drawRect));
        painter.setPen(Qt::NoPen);
        painter.setBrush(toQColor(patch.backgroundColor));
        painter.drawRoundedRect(QRectF(layout.drawRect), cornerRadius, cornerRadius);

        const QRect textRect = innerTextRect(layout.drawRect);
        if (textRect.isValid() && !textRect.isEmpty()) {
            painter.setFont(makeOverlayFont(layout.fontPixelSize));
            painter.setPen(toQColor(patch.foregroundColor));
            const QString qText = QString::fromUtf8(
                patch.translatedText.data(), static_cast<qsizetype>(patch.translatedText.size()));
            painter.drawText(textRect, layout.textFlags, qText);
        }
        painter.restore();
    }

    painter.restore();
}

void OverlayTranslationRenderer::renderOverlayPatches(
    QPainter& painter,
    QPointF originOffset,
    double scaleX,
    double scaleY,
    std::span<const OverlayTranslatedPatch> patches,
    int imageWidth,
    int imageHeight,
    std::optional<QRect> dirtyLogicalRect) {
    if (patches.empty() || imageWidth <= 0 || imageHeight <= 0) {
        return;
    }
    const std::vector<PatchLayout> layouts = computeLayouts(patches, imageWidth, imageHeight);
    renderCachedOverlayPatches(
        painter, originOffset, scaleX, scaleY, patches, layouts, dirtyLogicalRect);
}

QImage OverlayTranslationRenderer::composeTranslatedImage(
    const QImage& baseImage,
    std::span<const OverlayTranslatedPatch> patches) {
    if (baseImage.isNull() || patches.empty()) {
        return baseImage;
    }

    QImage composited =
        (baseImage.format() == QImage::Format_RGB32 ||
         baseImage.format() == QImage::Format_ARGB32_Premultiplied ||
         baseImage.format() == QImage::Format_ARGB32)
            ? baseImage.copy()
            : baseImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (composited.isNull()) {
        return baseImage;
    }

    const qreal origDpr = composited.devicePixelRatio();
    composited.setDevicePixelRatio(1.0);
    {
        QPainter painter(&composited);
        renderOverlayPatches(
            painter, QPointF(0.0, 0.0), 1.0, 1.0, patches, composited.width(), composited.height());
    }
    composited.setDevicePixelRatio(origDpr);
    return composited;
}

} // namespace aidiediepaste::ui
