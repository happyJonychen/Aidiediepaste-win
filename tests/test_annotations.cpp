#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationEditing.h"
#include "core/annotation/AnnotationEraser.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/annotation/AnnotationWheelSizing.h"
#include "core/annotation/ColorUtils.h"
#include "core/annotation/CommandStack.h"
#include "core/capture/CaptureHistory.h"
#include "core/config/AppSettings.h"
#include "core/config/PortableConfig.h"

#include <QCoreApplication>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

namespace {

using namespace aidiediepaste::core;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        return false;
    }
    return true;
}

bool testDocumentAndCommandStackUndoRedo() {
    AnnotationDocument doc;
    CommandStack stack;

    bool ok = true;
    ok &= expect(doc.empty() && doc.revision() == 0, "Initial document must be empty at rev 0");
    ok &= expect(!stack.canUndo() && !stack.canRedo(), "Initial CommandStack must be empty");

    BoxAnnotation box{
        .bounds = {10, 20, 100, 50},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
    };
    ArrowAnnotation arrow{
        .start = {0, 0},
        .end = {120, 80},
        .color = {59, 130, 246, 255},
        .strokeWidthPx = 3,
    };
    TextAnnotation text{
        .anchor = {50, 60},
        .utf8Text = "Line 1\n第二行",
        .color = {255, 255, 255, 255},
        .fontPixelSize = 27,
        .fontFamily = "Segoe UI",
    };
    MosaicAnnotation mosaic{
        .shape = MosaicShape::Brush,
        .points = {{10, 10}, {40, 25}, {70, 35}},
        .rect = {},
        .brushWidthPx = 32,
        .blockSizePx = 12,
    };

    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{box}));
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{arrow}));
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{text}));
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{mosaic}));

    ok &= expect(doc.size() == 4, "Document must contain 4 committed items");
    ok &= expect(doc.revision() == 4, "Revision must increment on each add");
    ok &= expect(stack.canUndo() && !stack.canRedo(), "Undo available, Redo empty");

    // Undo two items
    ok &= expect(stack.undo(), "First undo succeeds");
    ok &= expect(stack.undo(), "Second undo succeeds");
    ok &= expect(doc.size() == 2, "Document has 2 items after 2 undos");
    ok &= expect(stack.canUndo() && stack.canRedo(), "Both undo and redo available");
    ok &= expect(stack.redoCount() == 2, "Redo count must be 2");

    // Redo one item
    ok &= expect(stack.redo(), "Redo succeeds");
    ok &= expect(doc.size() == 3, "Document has 3 items after redo");
    ok &= expect(std::holds_alternative<TextAnnotation>(doc.items().back()),
                 "Redone item must be TextAnnotation");

    // Execute new command after undo -> must truncate remaining redo branch
    BoxAnnotation box2{
        .bounds = {200, 200, 40, 40},
        .color = {34, 197, 94, 255},
        .strokeWidthPx = 2,
    };
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{box2}));
    ok &= expect(!stack.canRedo(), "New edit after undo must clear redo stack");
    ok &= expect(doc.size() == 4, "Document must have 4 items after branch edit");

    // Clear resets both cleanly
    const auto revBeforeClear = doc.revision();
    doc.clear();
    stack.clear();
    ok &= expect(doc.empty() && doc.revision() > revBeforeClear, "Clear empties doc & bumps rev");
    ok &= expect(!stack.canUndo() && !stack.canRedo(), "Clear empties CommandStack");
    return ok;
}

bool testValidationAndBoundsPadding() {
    bool ok = true;

    // Invalid empty/degenerate primitives
    ok &= expect(!isAnnotationValid(BoxAnnotation{.bounds = {10, 10, 0, 50}, .strokeWidthPx = 3}),
                 "Zero-width Box must be invalid");
    ok &= expect(!isAnnotationValid(ArrowAnnotation{.start = {50, 50}, .end = {50, 50}, .strokeWidthPx = 3}),
                 "Zero-length Arrow must be invalid");
    ok &= expect(!isAnnotationValid(TextAnnotation{.anchor = {0, 0}, .utf8Text = "   \n\t ", .fontPixelSize = 20}),
                 "Whitespace-only Text must be invalid");
    ok &= expect(!isAnnotationValid(MosaicAnnotation{.shape = MosaicShape::Brush, .points = {}, .blockSizePx = 12}),
                 "Empty Mosaic brush must be invalid");
    ok &= expect(!isAnnotationValid(MosaicAnnotation{.shape = MosaicShape::Rect, .rect = {0, 0, 0, 10}, .blockSizePx = 12}),
                 "Empty Mosaic rect must be invalid");

    // Valid primitives + generous bounds padding checks
    const BoxAnnotation box{.bounds = {100, 100, 50, 40}, .strokeWidthPx = 6};
    const PhysicalRect boxBounds = annotationBounds(box);
    ok &= expect(boxBounds.left() < 100 && boxBounds.right() > 150 &&
                     boxBounds.top() < 100 && boxBounds.bottom() > 140,
                 "Box bounds must pad for stroke width & AA");

    const ArrowAnnotation arrow{.start = {100, 100}, .end = {200, 100}, .strokeWidthPx = 6};
    const PhysicalRect arrowBounds = annotationBounds(arrow);
    ok &= expect(arrowBounds.top() < 100 - 12 && arrowBounds.bottom() > 100 + 12,
                 "Horizontal Arrow bounds must pad for arrowhead wing height");

    const MosaicAnnotation mosaic{
        .shape = MosaicShape::Brush,
        .points = {{-50, 20}, {-10, 40}},
        .brushWidthPx = 30,
        .blockSizePx = 16,
    };
    const PhysicalRect mosaicBounds = annotationBounds(mosaic);
    ok &= expect(mosaicBounds.left() <= -50 - 31 && mosaicBounds.right() >= -10 + 31,
                 "Mosaic bounds must pad for brush radius + blockSizePx");
    return ok;
}

bool testFloorDivAndNegativeCoordinateTranslation() {
    bool ok = true;

    // True Euclidean floor division (no double-wide seam at 0 across negative monitors)
    ok &= expect(floorDiv(-13, 12) == -2, "floorDiv(-13, 12) == -2");
    ok &= expect(floorDiv(-12, 12) == -1, "floorDiv(-12, 12) == -1");
    ok &= expect(floorDiv(-1, 12) == -1, "floorDiv(-1, 12) == -1");
    ok &= expect(floorDiv(0, 12) == 0, "floorDiv(0, 12) == 0");
    ok &= expect(floorDiv(11, 12) == 0, "floorDiv(11, 12) == 0");
    ok &= expect(floorDiv(12, 12) == 1, "floorDiv(12, 12) == 1");

    // Translate annotation on a negative-X monitor (-1920, 0) into selection-local space
    const PhysicalRect selection{-500, 100, 800, 400};
    const ArrowAnnotation globalArrow{.start = {-400, 150}, .end = {100, 350}, .strokeWidthPx = 4};
    const AnnotationItem localItem =
        translatedAnnotation(globalArrow, -selection.x, -selection.y);
    const auto* localArrow = std::get_if<ArrowAnnotation>(&localItem);
    ok &= expect(localArrow != nullptr, "Translated item retains ArrowAnnotation type");
    ok &= expect(localArrow->start == PhysicalPoint{100, 50},
                 "Negative X start translates accurately to selection-local coords");
    ok &= expect(localArrow->end == PhysicalPoint{600, 250},
                 "Positive X end translates accurately across x=0 seam");
    return ok;
}

bool testAnnotationStyleSettingsPersistence() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tempRoot =
        fs::temp_directory_path() / ("aidiediepaste_m3_cfg_" + std::to_string(stamp));
    fs::create_directories(tempRoot / "app");

    bool ok = true;
    {
        auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");
        AppSettings settings(loc);
        ok &= expect(settings.annotationColor() == QStringLiteral("#EF4444"),
                     "Default annotation color");
        ok &= expect(settings.annotationStrokeWidth() == 4, "Default stroke width");
        ok &= expect(settings.annotationFontSize() == 18, "Default font size");
        ok &= expect(settings.annotationMosaicBlockSize() == 12, "Default mosaic block size");
        ok &= expect(settings.annotationMosaicShape() == QStringLiteral("brush"),
                     "Default mosaic shape");
        ok &= expect(settings.annotationArrowLinePreset() == ArrowLinePreset::SolidArrow,
                     "Default arrow/line preset must be SolidArrow");

        settings.setAnnotationColor(QStringLiteral("#22C55E"));
        settings.setAnnotationStrokeWidth(7);
        settings.setAnnotationFontSize(34);
        settings.setAnnotationMosaicBlockSize(18);
        settings.setAnnotationMosaicBrushWidth(44);
        settings.setAnnotationMosaicShape(QStringLiteral("rect"));
        settings.setAnnotationArrowLinePreset(ArrowLinePreset::DashedLine);
    }

    {
        auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");
        AppSettings reloaded(loc);
        ok &= expect(reloaded.annotationColor() == QStringLiteral("#22C55E"),
                     "Reloaded annotation color");
        ok &= expect(reloaded.annotationStrokeWidth() == 7, "Reloaded stroke width");
        ok &= expect(reloaded.annotationFontSize() == 34, "Reloaded font size");
        ok &= expect(reloaded.annotationMosaicBlockSize() == 18, "Reloaded mosaic block size");
        ok &= expect(reloaded.annotationMosaicBrushWidth() == 44, "Reloaded mosaic brush width");
        ok &= expect(reloaded.annotationMosaicShape() == QStringLiteral("rect"),
                     "Reloaded mosaic shape");
        ok &= expect(reloaded.annotationArrowLinePreset() == ArrowLinePreset::DashedLine,
                     "Reloaded arrow/line preset must persist as DashedLine");
    }

    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    return ok;
}

bool testHollowBoxHitTestResizeAndClampedMove() {
    bool ok = true;
    AnnotationDocument doc;
    const BoxAnnotation box{
        .bounds = {100, 100, 200, 150},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
    };
    doc.addItem(box);

    // Interior center MUST miss so users can draw Arrows/Text inside a hollow Box
    const auto interiorHit = hitTestDocument(doc, {200, 175}, std::nullopt, 8, 6);
    ok &= expect(!interiorHit.hit(), "Hollow Box interior center must return miss");

    // All 4 border edges MUST hit Body
    ok &= expect(hitTestDocument(doc, {200, 100}, std::nullopt, 8, 6).handle == AnnotationHandle::Body,
                 "Box top border must hit Body");
    ok &= expect(hitTestDocument(doc, {200, 250}, std::nullopt, 8, 6).handle == AnnotationHandle::Body,
                 "Box bottom border must hit Body");
    ok &= expect(hitTestDocument(doc, {100, 175}, std::nullopt, 8, 6).handle == AnnotationHandle::Body,
                 "Box left border must hit Body");
    ok &= expect(hitTestDocument(doc, {300, 175}, std::nullopt, 8, 6).handle == AnnotationHandle::Body,
                 "Box right border must hit Body");

    // All 8 handles hit when Box is selected
    ok &= expect(hitTestDocument(doc, {100, 100}, 0, 8, 6).handle == AnnotationHandle::BoxTopLeft,
                 "Selected Box TopLeft handle");
    ok &= expect(hitTestDocument(doc, {200, 100}, 0, 8, 6).handle == AnnotationHandle::BoxTop,
                 "Selected Box Top handle");
    ok &= expect(hitTestDocument(doc, {300, 100}, 0, 8, 6).handle == AnnotationHandle::BoxTopRight,
                 "Selected Box TopRight handle");
    ok &= expect(hitTestDocument(doc, {100, 175}, 0, 8, 6).handle == AnnotationHandle::BoxLeft,
                 "Selected Box Left handle");
    ok &= expect(hitTestDocument(doc, {300, 175}, 0, 8, 6).handle == AnnotationHandle::BoxRight,
                 "Selected Box Right handle");
    ok &= expect(hitTestDocument(doc, {100, 250}, 0, 8, 6).handle == AnnotationHandle::BoxBottomLeft,
                 "Selected Box BottomLeft handle");
    ok &= expect(hitTestDocument(doc, {200, 250}, 0, 8, 6).handle == AnnotationHandle::BoxBottom,
                 "Selected Box Bottom handle");
    ok &= expect(hitTestDocument(doc, {300, 250}, 0, 8, 6).handle == AnnotationHandle::BoxBottomRight,
                 "Selected Box BottomRight handle");

    // 8-handle resize with edge-flip normalization & minimum 2px enforcement
    const PhysicalRect clamp{0, 0, 800, 600};
    const BoxAnnotation flipped = resizeBoxByHandle(box, AnnotationHandle::BoxRight, {40, 175}, clamp);
    ok &= expect(flipped.bounds == PhysicalRect{40, 100, 60, 150},
                 "Box edge-flip resize across left edge must normalize cleanly");

    const BoxAnnotation minClamped =
        resizeBoxByHandle(box, AnnotationHandle::BoxRight, {100, 175}, clamp);
    ok &= expect(minClamped.bounds.width >= 2 && minClamped.bounds.height >= 2,
                 "Box resize must enforce minimum 2px valid size");

    // Move clamping preserves exact 200x150 dimensions
    const AnnotationItem movedItem = moveAnnotationClamped(box, 900, -500, clamp);
    const auto* movedBox = std::get_if<BoxAnnotation>(&movedItem);
    ok &= expect(movedBox != nullptr && movedBox->bounds == PhysicalRect{600, 0, 200, 150},
                 "Box move clamping must preserve exact 200x150 dimensions");
    return ok;
}

bool testArrowHitTestEndpointDragAndVectorMove() {
    bool ok = true;
    AnnotationDocument doc;
    const ArrowAnnotation arrow{
        .start = {100, 100},
        .end = {300, 100},
        .color = {59, 130, 246, 255},
        .strokeWidthPx = 6,
    };
    doc.addItem(arrow);

    // Shaft midpoint hits Body; point far away misses
    ok &= expect(hitTestDocument(doc, {200, 103}, std::nullopt, 8, 6).handle == AnnotationHandle::Body,
                 "Arrow shaft proximity must hit Body");
    ok &= expect(!hitTestDocument(doc, {200, 140}, std::nullopt, 8, 6).hit(),
                 "Point far from Arrow shaft must miss");

    // Arrowhead wing near end hits Body even off the centerline
    ok &= expect(hitTestDocument(doc, {282, 109}, std::nullopt, 8, 4).handle == AnnotationHandle::Body,
                 "Arrowhead wing proximity must hit Body");

    // Selected endpoint handles
    ok &= expect(hitTestDocument(doc, {102, 99}, 0, 8, 6).handle == AnnotationHandle::ArrowStart,
                 "Selected Arrow start handle must hit ArrowStart");
    ok &= expect(hitTestDocument(doc, {298, 102}, 0, 8, 6).handle == AnnotationHandle::ArrowEnd,
                 "Selected Arrow end handle must hit ArrowEnd");

    // Independent endpoint drag clamped inside selection
    const PhysicalRect clamp{0, 0, 500, 400};
    const ArrowAnnotation draggedEnd =
        moveArrowEndpoint(arrow, AnnotationHandle::ArrowEnd, {600, 250}, clamp);
    ok &= expect(draggedEnd.start == PhysicalPoint{100, 100} &&
                     draggedEnd.end == PhysicalPoint{500, 250},
                 "Arrow end drag updates end independently and clamps to selection");

    const ArrowAnnotation collapsed =
        moveArrowEndpoint(arrow, AnnotationHandle::ArrowEnd, {100, 100}, clamp);
    ok &= expect(!isAnnotationValid(collapsed),
                 "Arrow collapsed to zero length must fail isAnnotationValid");

    // Vector-preserving clamped move
    const AnnotationItem movedItem = moveAnnotationClamped(arrow, 400, 50, clamp);
    const auto* movedArrow = std::get_if<ArrowAnnotation>(&movedItem);
    ok &= expect(movedArrow != nullptr &&
                     movedArrow->start == PhysicalPoint{300, 150} &&
                     movedArrow->end == PhysicalPoint{500, 150},
                 "Arrow clamped move must preserve exact (end - start) vector");
    return ok;
}

bool testTextHitTestNegativeMoveZOrderAndMosaicExclusion() {
    bool ok = true;
    AnnotationDocument doc;

    const BoxAnnotation bottomBox{
        .bounds = {-500, 100, 200, 120},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
    };
    const TextAnnotation middleText{
        .anchor = {-450, 110},
        .utf8Text = "Hello 世界",
        .color = {255, 255, 255, 255},
        .fontPixelSize = 24,
        .fontFamily = "Segoe UI",
        .measuredSize = {120, 32},
    };
    const MosaicAnnotation topMosaic{
        .shape = MosaicShape::Rect,
        .points = {},
        .rect = {-520, 80, 300, 200},
        .brushWidthPx = 28,
        .blockSizePx = 12,
    };

    doc.addItem(bottomBox);   // index 0
    doc.addItem(middleText);  // index 1
    doc.addItem(topMosaic);   // index 2 (topmost, MUST be skipped)

    // Topmost Mosaic must NOT hijack clicks meant for Text or Box underneath
    const auto hitText = hitTestDocument(doc, {-400, 125}, std::nullopt, 8, 6);
    ok &= expect(hitText.hit() && hitText.index == 1 && hitText.handle == AnnotationHandle::Body,
                 "Text underneath Mosaic must be hit cleanly via anchor + measuredSize");

    // Box border outside Text hits index 0 (still underneath Mosaic)
    const auto hitBox = hitTestDocument(doc, {-500, 180}, std::nullopt, 8, 6);
    ok &= expect(hitBox.hit() && hitBox.index == 0 && hitBox.handle == AnnotationHandle::Body,
                 "Box border underneath Mosaic must be hit cleanly");

    // Selected handle of lower item beats body of higher overlapping item
    const TextAnnotation overlapText{
        .anchor = {-510, 90},
        .utf8Text = "Overlap",
        .color = {255, 255, 255, 255},
        .fontPixelSize = 20,
        .fontFamily = "Segoe UI",
        .measuredSize = {80, 28},
    };
    doc.addItem(overlapText); // index 3 overlaps bottomBox TopLeft (-500, 100)
    const auto handleBeatsBody = hitTestDocument(doc, {-500, 100}, 0, 8, 6);
    ok &= expect(handleBeatsBody.index == 0 && handleBeatsBody.handle == AnnotationHandle::BoxTopLeft,
                 "Selected item's handle must take priority over higher overlapping body");

    // Negative multi-monitor clamped Text move (clamps at both left/top and right/bottom edges)
    const PhysicalRect negSelection{-1000, 0, 800, 400};
    const AnnotationItem movedTextItem = moveAnnotationClamped(middleText, -900, -250, negSelection);
    const auto* movedText = std::get_if<TextAnnotation>(&movedTextItem);
    ok &= expect(movedText != nullptr && movedText->anchor == PhysicalPoint{-1000, 0} &&
                     movedText->measuredSize == PhysicalSize{120, 32},
                 "Text clamped move on negative monitor must clamp anchor and preserve measuredSize");

    const AnnotationItem movedTextBR = moveAnnotationClamped(middleText, 900, 500, negSelection);
    const auto* movedTextBRPtr = std::get_if<TextAnnotation>(&movedTextBR);
    ok &= expect(movedTextBRPtr != nullptr &&
                     movedTextBRPtr->anchor == PhysicalPoint{-320, 368} &&
                     movedTextBRPtr->measuredSize == PhysicalSize{120, 32},
                 "Text clamped move to bottom-right must keep measuredSize inside selection");
    return ok;
}

bool testUpdateAndDeleteCommandsPreserveZOrder() {
    bool ok = true;
    AnnotationDocument doc;
    CommandStack stack;

    const BoxAnnotation item0{.bounds = {10, 10, 80, 60}, .strokeWidthPx = 4};
    const ArrowAnnotation item1{.start = {20, 20}, .end = {120, 80}, .strokeWidthPx = 4};
    const TextAnnotation item2{
        .anchor = {30, 30},
        .utf8Text = "Original",
        .fontPixelSize = 20,
        .measuredSize = {90, 26},
    };

    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{item0}));
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{item1}));
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{item2}));

    // Update middle Arrow (index 1)
    ArrowAnnotation updated1 = item1;
    updated1.end = {220, 140};
    ok &= expect(AnnotationItem{item1} != AnnotationItem{updated1},
                 "Modified item must compare unequal for no-op detection");
    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 1, AnnotationItem{item1}, AnnotationItem{updated1}));
    ok &= expect(*doc.at(1) == AnnotationItem{updated1}, "UpdateAnnotationCommand replaces index 1");

    // Delete middle item (index 1) and verify Undo restores exact Z-order
    stack.execute(std::make_unique<DeleteAnnotationCommand>(doc, 1, AnnotationItem{updated1}));
    ok &= expect(doc.size() == 2 && *doc.at(0) == AnnotationItem{item0} &&
                     *doc.at(1) == AnnotationItem{item2},
                 "DeleteAnnotationCommand removes index 1");

    ok &= expect(stack.undo(), "Undo DeleteAnnotationCommand");
    ok &= expect(doc.size() == 3 && *doc.at(0) == AnnotationItem{item0} &&
                     *doc.at(1) == AnnotationItem{updated1} && *doc.at(2) == AnnotationItem{item2},
                 "Undo Delete must restore item at exact original Z-order index 1");

    ok &= expect(stack.undo(), "Undo UpdateAnnotationCommand");
    ok &= expect(*doc.at(1) == AnnotationItem{item1},
                 "Undo Update must restore pre-edit Arrow geometry");

    ok &= expect(stack.redo(), "Redo UpdateAnnotationCommand");
    ok &= expect(*doc.at(1) == AnnotationItem{updated1}, "Redo Update must re-apply edit");

    // Branch edit after undo truncates remaining Delete redo
    TextAnnotation edited2 = item2;
    edited2.utf8Text = "Updated";
    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 2, AnnotationItem{item2}, AnnotationItem{edited2}));
    ok &= expect(!stack.canRedo(), "New Update command after undo must truncate redo branch");
    ok &= expect(*doc.at(2) == AnnotationItem{edited2}, "Text update applied at index 2");
    return ok;
}

bool testArrowLinePresetsPlainLineHitTestAndUndoRedo() {
    bool ok = true;

    // Preset <-> style / key / display name round-trips
    ok &= expect(headStyleForPreset(ArrowLinePreset::SolidArrow) == LineHeadStyle::Arrow &&
                     strokeStyleForPreset(ArrowLinePreset::SolidArrow) == LineStrokeStyle::Solid &&
                     arrowLinePresetToKey(ArrowLinePreset::SolidArrow) == "solid_arrow" &&
                     arrowLinePresetDisplayName(ArrowLinePreset::SolidArrow) == "Solid Arrow",
                 "SolidArrow preset mapping");

    ok &= expect(headStyleForPreset(ArrowLinePreset::DashedArrow) == LineHeadStyle::Arrow &&
                     strokeStyleForPreset(ArrowLinePreset::DashedArrow) == LineStrokeStyle::Dashed &&
                     arrowLinePresetToKey(ArrowLinePreset::DashedArrow) == "dashed_arrow" &&
                     arrowLinePresetDisplayName(ArrowLinePreset::DashedArrow) == "Dashed Arrow",
                 "DashedArrow preset mapping");

    ok &= expect(headStyleForPreset(ArrowLinePreset::SolidLine) == LineHeadStyle::None &&
                     strokeStyleForPreset(ArrowLinePreset::SolidLine) == LineStrokeStyle::Solid &&
                     arrowLinePresetToKey(ArrowLinePreset::SolidLine) == "solid_line" &&
                     arrowLinePresetDisplayName(ArrowLinePreset::SolidLine) == "Solid Line",
                 "SolidLine preset mapping");

    ok &= expect(headStyleForPreset(ArrowLinePreset::DashedLine) == LineHeadStyle::None &&
                     strokeStyleForPreset(ArrowLinePreset::DashedLine) == LineStrokeStyle::Dashed &&
                     arrowLinePresetToKey(ArrowLinePreset::DashedLine) == "dashed_line" &&
                     arrowLinePresetDisplayName(ArrowLinePreset::DashedLine) == "Dashed Line",
                 "DashedLine preset mapping");

    ok &= expect(arrowLinePresetFromKey("  DASHED_ARROW  ") == ArrowLinePreset::DashedArrow,
                 "Case-insensitive & trimmed key parsing for dashed_arrow");
    ok &= expect(arrowLinePresetFromKey("solid_line") == ArrowLinePreset::SolidLine,
                 "Key parsing for solid_line");
    ok &= expect(arrowLinePresetFromKey("Dashed_Line") == ArrowLinePreset::DashedLine,
                 "Key parsing for dashed_line");
    ok &= expect(arrowLinePresetFromKey("unknown_preset") == ArrowLinePreset::SolidArrow,
                 "Unknown preset key must safely default to SolidArrow");

    ok &= expect(arrowLinePresetFromStyles(LineHeadStyle::None, LineStrokeStyle::Dashed) ==
                     ArrowLinePreset::DashedLine,
                 "arrowLinePresetFromStyles(None, Dashed) == DashedLine");

    // Plain Line hit-testing: misses phantom arrowhead wing area, still hits shaft & endpoints
    AnnotationDocument doc;
    CommandStack stack;
    const ArrowAnnotation plainLine{
        .start = {100, 100},
        .end = {300, 100},
        .color = {59, 130, 246, 255},
        .strokeWidthPx = 6,
        .headStyle = LineHeadStyle::None,
        .strokeStyle = LineStrokeStyle::Dashed,
    };
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{plainLine}));

    ok &= expect(hitTestDocument(doc, {200, 103}, std::nullopt, 8, 4).handle == AnnotationHandle::Body,
                 "Plain Line shaft midpoint must hit Body");
    ok &= expect(!hitTestDocument(doc, {282, 109}, std::nullopt, 8, 4).hit(),
                 "Plain Line must miss phantom arrowhead wing area (y=109, 9px off 6px shaft)");
    ok &= expect(hitTestDocument(doc, {102, 99}, 0, 8, 4).handle == AnnotationHandle::ArrowStart,
                 "Selected Plain Line must still hit ArrowStart handle");
    ok &= expect(hitTestDocument(doc, {298, 102}, 0, 8, 4).handle == AnnotationHandle::ArrowEnd,
                 "Selected Plain Line must still hit ArrowEnd handle");

    // Operator== detects preset style changes and UpdateAnnotationCommand undoes/redoes cleanly
    ArrowAnnotation switchedToSolidArrow = plainLine;
    switchedToSolidArrow.headStyle = LineHeadStyle::Arrow;
    switchedToSolidArrow.strokeStyle = LineStrokeStyle::Solid;
    ok &= expect(plainLine != switchedToSolidArrow,
                 "ArrowAnnotation operator== must detect headStyle / strokeStyle changes");

    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 0, AnnotationItem{plainLine}, AnnotationItem{switchedToSolidArrow}));
    ok &= expect(*doc.at(0) == AnnotationItem{switchedToSolidArrow},
                 "Live preset switch applied via UpdateAnnotationCommand");
    ok &= expect(hitTestDocument(doc, {282, 109}, std::nullopt, 8, 4).handle == AnnotationHandle::Body,
                 "After switching to SolidArrow, arrowhead wing area now hits Body");

    ok &= expect(stack.undo(), "Undo live preset switch");
    ok &= expect(*doc.at(0) == AnnotationItem{plainLine},
                 "Undo restores DashedLine headStyle and strokeStyle");
    ok &= expect(!hitTestDocument(doc, {282, 109}, std::nullopt, 8, 4).hit(),
                 "After undo back to DashedLine, arrowhead wing misses again");

    ok &= expect(stack.redo(), "Redo live preset switch");
    ok &= expect(*doc.at(0) == AnnotationItem{switchedToSolidArrow},
                 "Redo re-applies SolidArrow preset");

    // Exhaustive 4-preset construction + live UpdateAnnotationCommand round-trip + settings INI persistence
    constexpr ArrowLinePreset kAllPresets[4] = {
        ArrowLinePreset::SolidArrow,
        ArrowLinePreset::DashedArrow,
        ArrowLinePreset::SolidLine,
        ArrowLinePreset::DashedLine,
    };

    AnnotationDocument cycleDoc;
    CommandStack cycleStack;
    ArrowAnnotation current{
        .start = {20, 40},
        .end = {240, 160},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
        .headStyle = headStyleForPreset(ArrowLinePreset::SolidArrow),
        .strokeStyle = strokeStyleForPreset(ArrowLinePreset::SolidArrow),
    };
    cycleStack.execute(std::make_unique<AddAnnotationCommand>(cycleDoc, AnnotationItem{current}));

    for (const ArrowLinePreset preset : kAllPresets) {
        const ArrowAnnotation newlyBuilt{
            .start = {10, 10},
            .end = {110, 60},
            .color = {239, 68, 68, 255},
            .strokeWidthPx = 4,
            .headStyle = headStyleForPreset(preset),
            .strokeStyle = strokeStyleForPreset(preset),
        };
        ok &= expect(isAnnotationValid(newlyBuilt), "Newly constructed preset ArrowAnnotation must be valid");
        ok &= expect(arrowLinePresetFromStyles(newlyBuilt.headStyle, newlyBuilt.strokeStyle) == preset,
                     "ArrowAnnotation headStyle/strokeStyle must round-trip cleanly to ArrowLinePreset");

        ArrowAnnotation updated = current;
        updated.headStyle = headStyleForPreset(preset);
        updated.strokeStyle = strokeStyleForPreset(preset);
        if (updated != current) {
            cycleStack.execute(std::make_unique<UpdateAnnotationCommand>(
                cycleDoc, 0, AnnotationItem{current}, AnnotationItem{updated}));
            current = updated;
        }
        const auto* stored = std::get_if<ArrowAnnotation>(cycleDoc.at(0));
        ok &= expect(stored != nullptr &&
                         arrowLinePresetFromStyles(stored->headStyle, stored->strokeStyle) == preset,
                     "Live preset update must persist selected preset on committed ArrowAnnotation");
    }

    // Rewind all 3 live transitions (DashedLine -> SolidLine -> DashedArrow -> SolidArrow) and replay
    ok &= expect(cycleStack.undo() &&
                     arrowLinePresetFromStyles(
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).headStyle,
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).strokeStyle) ==
                         ArrowLinePreset::SolidLine,
                 "Undo 1 restores SolidLine");
    ok &= expect(cycleStack.undo() &&
                     arrowLinePresetFromStyles(
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).headStyle,
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).strokeStyle) ==
                         ArrowLinePreset::DashedArrow,
                 "Undo 2 restores DashedArrow");
    ok &= expect(cycleStack.undo() &&
                     arrowLinePresetFromStyles(
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).headStyle,
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).strokeStyle) ==
                         ArrowLinePreset::SolidArrow,
                 "Undo 3 restores SolidArrow");
    ok &= expect(cycleStack.redo() && cycleStack.redo() && cycleStack.redo() &&
                     arrowLinePresetFromStyles(
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).headStyle,
                         std::get<ArrowAnnotation>(*cycleDoc.at(0)).strokeStyle) ==
                         ArrowLinePreset::DashedLine,
                 "Redoing 3 transitions restores DashedLine");

    // Verify all 4 presets round-trip through AppSettings INI persistence
    {
        namespace fs = std::filesystem;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path tempRoot =
            fs::temp_directory_path() / ("aidiediepaste_p1_presets_" + std::to_string(stamp));
        fs::create_directories(tempRoot / "app");
        const auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");
        for (const ArrowLinePreset preset : kAllPresets) {
            {
                AppSettings writer(loc);
                writer.setAnnotationArrowLinePreset(preset);
            }
            {
                AppSettings reader(loc);
                ok &= expect(reader.annotationArrowLinePreset() == preset,
                             "All 4 ArrowLinePresets must persist cleanly in settings.ini");
            }
        }
        std::error_code ec;
        fs::remove_all(tempRoot, ec);
    }

    return ok;
}

bool testTextFormatFontSizeAndResizableWidthEditing() {
    bool ok = true;

    // 1. Font size clamping (8..144) and custom numeric input parsing
    ok &= expect(clampAnnotationFontSize(0) == 8, "clampAnnotationFontSize(0) must clamp to 8");
    ok &= expect(clampAnnotationFontSize(8) == 8, "clampAnnotationFontSize(8) == 8");
    ok &= expect(clampAnnotationFontSize(22) == 22, "clampAnnotationFontSize(22) == 22");
    ok &= expect(clampAnnotationFontSize(144) == 144, "clampAnnotationFontSize(144) == 144");
    ok &= expect(clampAnnotationFontSize(999) == 144, "clampAnnotationFontSize(999) must clamp to 144");

    ok &= expect(parseCustomFontSize("22") == 22, "parseCustomFontSize('22') == 22");
    ok &= expect(parseCustomFontSize("  48px  ") == 48, "parseCustomFontSize('  48px  ') == 48");
    ok &= expect(parseCustomFontSize("96PX") == 96, "parseCustomFontSize('96PX') == 96");
    ok &= expect(parseCustomFontSize("4") == 8, "parseCustomFontSize('4') clamps to 8");
    ok &= expect(parseCustomFontSize("250") == 144, "parseCustomFontSize('250') clamps to 144");
    ok &= expect(parseCustomFontSize("999999999999") == 144,
                 "parseCustomFontSize huge integer saturates safely to 144");
    ok &= expect(!parseCustomFontSize("").has_value(), "Empty font size input must be rejected");
    ok &= expect(!parseCustomFontSize("   ").has_value(), "Whitespace input must be rejected");
    ok &= expect(!parseCustomFontSize("0").has_value(), "Zero font size input must be rejected");
    ok &= expect(!parseCustomFontSize("-12").has_value(), "Negative font size must be rejected");
    ok &= expect(!parseCustomFontSize("12.5").has_value(), "Decimal font size must be rejected");
    ok &= expect(!parseCustomFontSize("18pt").has_value(), "Unsupported unit must be rejected");
    ok &= expect(!parseCustomFontSize("abc").has_value(), "Non-numeric input must be rejected");

    // 2. TextAnnotation format flags, wrapWidthPx equality, and handle hit-testing / resize
    AnnotationDocument doc;
    CommandStack stack;
    const TextAnnotation baseText{
        .anchor = {100, 120},
        .utf8Text = "Resizable multiline text sample",
        .color = {239, 68, 68, 255},
        .fontPixelSize = 24,
        .fontFamily = "Segoe UI",
        .measuredSize = {200, 40},
        .wrapWidthPx = 200,
        .bold = false,
        .italic = false,
        .underline = false,
        .strikethrough = false,
    };
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{baseText}));

    // Handle centers & hit-testing when selected (left=100, right=300, midY=140)
    ok &= expect(textHandleCenter(baseText, AnnotationHandle::TextLeft) == PhysicalPoint{100, 140},
                 "TextLeft handle center must sit at (left, midY)");
    ok &= expect(textHandleCenter(baseText, AnnotationHandle::TextRight) == PhysicalPoint{300, 140},
                 "TextRight handle center must sit at (right, midY)");
    ok &= expect(hitTestDocument(doc, {102, 140}, 0, 8, 6).handle == AnnotationHandle::TextLeft,
                 "Selected TextAnnotation must hit TextLeft handle");
    ok &= expect(hitTestDocument(doc, {298, 141}, 0, 8, 6).handle == AnnotationHandle::TextRight,
                 "Selected TextAnnotation must hit TextRight handle");

    // Drag TextRight wider (clamped inside selection [50, 500))
    const PhysicalRect sel{50, 50, 450, 400};
    const TextAnnotation widened =
        resizeTextWidthByHandle(baseText, AnnotationHandle::TextRight, {620, 140}, sel, 48);
    ok &= expect(widened.anchor == PhysicalPoint{100, 120} && widened.wrapWidthPx == 400,
                 "TextRight resize must pin anchor.x and clamp right edge to selection right (500)");

    // Drag TextRight narrower past minWidthPx
    const TextAnnotation narrowed =
        resizeTextWidthByHandle(baseText, AnnotationHandle::TextRight, {110, 140}, sel, 48);
    ok &= expect(narrowed.anchor == PhysicalPoint{100, 120} && narrowed.wrapWidthPx == 48,
                 "TextRight resize must enforce minWidthPx = 48");

    // Drag TextLeft left -> right edge remains pinned at 300, left clamps at selection left (50)
    const TextAnnotation leftExpanded =
        resizeTextWidthByHandle(baseText, AnnotationHandle::TextLeft, {10, 140}, sel, 48);
    ok &= expect(leftExpanded.anchor.x == 50 && leftExpanded.wrapWidthPx == 250 &&
                     (leftExpanded.anchor.x + leftExpanded.wrapWidthPx) == 300,
                 "TextLeft resize must pin right edge at 300 and clamp left edge to 50");

    // Drag TextLeft past minWidthPx -> keeps right edge pinned at 300 and width == 48
    const TextAnnotation leftMin =
        resizeTextWidthByHandle(baseText, AnnotationHandle::TextLeft, {290, 140}, sel, 48);
    ok &= expect(leftMin.anchor.x == 252 && leftMin.wrapWidthPx == 48 &&
                     (leftMin.anchor.x + leftMin.wrapWidthPx) == 300,
                 "TextLeft resize must keep right edge pinned at 300 when hitting minWidthPx");

    // Negative-coordinate secondary monitor TextLeft / TextRight clamping
    const PhysicalRect negSel{-1000, 0, 600, 400}; // [-1000, -400)
    const TextAnnotation negText{
        .anchor = {-800, 100},
        .utf8Text = "Negative monitor text",
        .color = {255, 255, 255, 255},
        .fontPixelSize = 20,
        .fontFamily = "Segoe UI",
        .measuredSize = {150, 30},
        .wrapWidthPx = 150,
    };
    const TextAnnotation negLeft =
        resizeTextWidthByHandle(negText, AnnotationHandle::TextLeft, {-1200, 115}, negSel, 48);
    ok &= expect(negLeft.anchor.x == -1000 && negLeft.wrapWidthPx == 350,
                 "Negative-coordinate TextLeft resize must clamp cleanly to -1000 keeping right=-650");

    // 3. Operator== detects bold/italic/underline/strikethrough/wrapWidthPx & UpdateAnnotationCommand Undo/Redo
    TextAnnotation formatted = baseText;
    formatted.bold = true;
    formatted.underline = true;
    formatted.fontPixelSize = 42;
    formatted.wrapWidthPx = 320;
    ok &= expect(formatted != baseText, "TextAnnotation operator== must detect format & wrapWidthPx changes");

    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 0, AnnotationItem{baseText}, AnnotationItem{formatted}));
    ok &= expect(*doc.at(0) == AnnotationItem{formatted},
                 "UpdateAnnotationCommand applies TextAnnotation format, size, and wrapWidthPx");
    ok &= expect(stack.undo() && *doc.at(0) == AnnotationItem{baseText},
                 "Undo restores original unformatted TextAnnotation");
    ok &= expect(stack.redo() && *doc.at(0) == AnnotationItem{formatted},
                 "Redo re-applies formatted wrapped TextAnnotation");

    // 4. AppSettings INI persistence for custom font sizes (8..144) and all 4 TextFormatStyle flags
    {
        namespace fs = std::filesystem;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path tempRoot =
            fs::temp_directory_path() / ("aidiediepaste_p2_text_cfg_" + std::to_string(stamp));
        fs::create_directories(tempRoot / "app");
        const auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");

        {
            AppSettings writer(loc);
            const TextFormatStyle defFmt = writer.annotationTextFormat();
            ok &= expect(!defFmt.bold && !defFmt.italic && !defFmt.underline && !defFmt.strikethrough,
                         "Fresh AppSettings text format flags must all default to false");

            writer.setAnnotationFontSize(144);
            writer.setAnnotationTextFormat(TextFormatStyle{
                .bold = true,
                .italic = false,
                .underline = true,
                .strikethrough = true,
            });
        }
        {
            AppSettings reader(loc);
            ok &= expect(reader.annotationFontSize() == 144,
                         "Custom font size 144 must persist in settings.ini");
            const TextFormatStyle fmt = reader.annotationTextFormat();
            ok &= expect(fmt.bold && !fmt.italic && fmt.underline && fmt.strikethrough,
                         "All 4 TextFormatStyle flags must round-trip cleanly in settings.ini");

            reader.setAnnotationFontSize(8);
            reader.setAnnotationTextFormat(TextFormatStyle{
                .bold = false,
                .italic = true,
                .underline = false,
                .strikethrough = false,
            });
        }
        {
            AppSettings reader2(loc);
            ok &= expect(reader2.annotationFontSize() == 8,
                         "Minimum custom font size 8 must persist in settings.ini");
            const TextFormatStyle fmt2 = reader2.annotationTextFormat();
            ok &= expect(!fmt2.bold && fmt2.italic && !fmt2.underline && !fmt2.strikethrough,
                         "Updated TextFormatStyle flags must round-trip cleanly in settings.ini");
        }

        std::error_code ec;
        fs::remove_all(tempRoot, ec);
    }

    return ok;
}

bool testBrushAnnotationDecimationBoundsHitTestMoveAndUndoRedo() {
    bool ok = true;

    // 1. Validation: empty or zero-stroke invalid; 1-point dot is valid
    ok &= expect(!isAnnotationValid(BrushAnnotation{.points = {}, .strokeWidthPx = 4}),
                 "Empty BrushAnnotation must be invalid");
    ok &= expect(!isAnnotationValid(BrushAnnotation{.points = {{10, 10}}, .strokeWidthPx = 0}),
                 "Zero-width BrushAnnotation must be invalid");

    BrushAnnotation dot{};
    dot.color = {239, 68, 68, 255};
    dot.strokeWidthPx = 6;
    ok &= expect(appendBrushPointDecimated(dot, {100, 200}), "First brush point must append");
    ok &= expect(isAnnotationValid(dot), "Single-point BrushAnnotation dot must be valid");
    ok &= expect(dot.cachedPointBounds == PhysicalRect{100, 200, 1, 1},
                 "Single-point cachedPointBounds must be {100, 200, 1, 1}");

    const PhysicalRect dotBounds = annotationBounds(dot);
    ok &= expect(dotBounds.left() <= 93 && dotBounds.right() >= 108 &&
                     dotBounds.top() <= 193 && dotBounds.bottom() >= 208,
                 "Single-point BrushAnnotation bounds must pad for stroke radius + AA");

    // 2. Point decimation skips < 2 px jitter and keeps >= 2 px moves
    BrushAnnotation uStroke{};
    uStroke.color = {59, 130, 246, 255};
    uStroke.strokeWidthPx = 4;
    ok &= expect(appendBrushPointDecimated(uStroke, {100, 100}), "P0 appends");
    ok &= expect(!appendBrushPointDecimated(uStroke, {101, 100}), "1px horizontal jitter skipped");
    ok &= expect(!appendBrushPointDecimated(uStroke, {101, 101}), "sqrt(2)px diagonal jitter skipped");
    ok &= expect(appendBrushPointDecimated(uStroke, {102, 100}), "2px move appends");
    ok &= expect(appendBrushPointDecimated(uStroke, {100, 200}), "Vertical leg appends");
    ok &= expect(appendBrushPointDecimated(uStroke, {200, 200}), "Bottom leg appends");
    ok &= expect(appendBrushPointDecimated(uStroke, {200, 100}), "Right leg appends");
    ok &= expect(uStroke.points.size() == 5U, "Decimated U-stroke must contain 5 points");
    ok &= expect(uStroke.cachedPointBounds == PhysicalRect{100, 100, 101, 101},
                 "U-stroke cachedPointBounds must cover [100..200] x [100..200]");

    // Derived cachedPointBounds must not affect logical equality
    BrushAnnotation uncachedCopy{
        .points = uStroke.points,
        .color = uStroke.color,
        .strokeWidthPx = uStroke.strokeWidthPx,
        .cachedPointBounds = {},
    };
    ok &= expect(uStroke == uncachedCopy,
                 "BrushAnnotation operator== must ignore derived cachedPointBounds");

    // 3. Polyline hit-testing (segment proximity + AABB reject + concave interior miss + Mosaic skip)
    AnnotationDocument doc;
    CommandStack stack;
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{dot}));      // index 0
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{uStroke}));  // index 1
    stack.execute(std::make_unique<AddAnnotationCommand>(
        doc,
        AnnotationItem{MosaicAnnotation{
            .shape = MosaicShape::Rect,
            .points = {},
            .rect = {80, 80, 160, 160},
            .brushWidthPx = 28,
            .blockSizePx = 12,
        }})); // index 2 (topmost Mosaic must be skipped!)

    ok &= expect(hitTestAnnotationHandles(AnnotationItem{uStroke}, {100, 100}, 8) ==
                     AnnotationHandle::None,
                 "BrushAnnotation must have no resize handles");
    ok &= expect(hitTestDocument(doc, {150, 202}, std::nullopt, 8, 6).index == 1U &&
                     hitTestDocument(doc, {150, 202}, std::nullopt, 8, 6).handle ==
                         AnnotationHandle::Body,
                 "Point near U-stroke bottom segment underneath Mosaic must hit Brush Body");
    ok &= expect(!hitTestDocument(doc, {150, 140}, std::nullopt, 8, 6).hit(),
                 "Point inside concave U-stroke interior must miss");
    ok &= expect(!hitTestDocument(doc, {400, 400}, std::nullopt, 8, 6).hit(),
                 "Point outside AABB must fast-reject cleanly");
    ok &= expect(hitTestDocument(doc, {103, 201}, std::nullopt, 8, 5).hit(),
                 "Point near single-point Brush dot must hit Body");

    // 4. Shape-preserving clamped move on positive AND negative-X multi-monitor selections
    const PhysicalRect clampPos{50, 50, 300, 300}; // [50..350] x [50..350]
    const AnnotationItem movedPosItem = moveAnnotationClamped(uStroke, 250, -100, clampPos);
    const auto* movedPos = std::get_if<BrushAnnotation>(&movedPosItem);
    ok &= expect(movedPos != nullptr && movedPos->points.size() == uStroke.points.size(),
                 "Moved Brush must retain all points");
    if (movedPos != nullptr) {
        // Original span is 100x100 (100..200); clamped right edge <= 350 -> minX=250 (dx=+150), minY=50 (dy=-50)
        ok &= expect(movedPos->points.front() == PhysicalPoint{250, 50} &&
                         movedPos->points.back() == PhysicalPoint{350, 50},
                     "Clamped Brush move must preserve exact polyline geometry without squashing");
        ok &= expect(movedPos->cachedPointBounds == PhysicalRect{250, 50, 101, 101},
                     "Clamped Brush move must update cachedPointBounds accurately");
    }

    const BrushAnnotation negBrush{
        .points = {{-600, 100}, {-520, 160}},
        .color = {34, 197, 94, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {-600, 100, 81, 61},
    };
    const PhysicalRect negClamp{-800, 0, 500, 300}; // [-800..-300] x [0..300]
    const AnnotationItem movedNegItem = moveAnnotationClamped(negBrush, -400, 300, negClamp);
    const auto* movedNeg = std::get_if<BrushAnnotation>(&movedNegItem);
    ok &= expect(movedNeg != nullptr &&
                     movedNeg->points[0] == PhysicalPoint{-800, 240} &&
                     movedNeg->points[1] == PhysicalPoint{-720, 300},
                 "Negative-X monitor Brush clamped move must preserve exact relative delta");

    // 5. Update, Delete, Undo/Redo, and CaptureHistoryStore round-trip
    BrushAnnotation restyled = uStroke;
    restyled.color = {234, 179, 8, 255};
    restyled.strokeWidthPx = 14;
    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 1, AnnotationItem{uStroke}, AnnotationItem{restyled}));
    ok &= expect(*doc.at(1) == AnnotationItem{restyled}, "Brush style update applied");

    stack.execute(std::make_unique<DeleteAnnotationCommand>(doc, 1, AnnotationItem{restyled}));
    ok &= expect(doc.size() == 2U, "Brush deleted from document");
    ok &= expect(stack.undo() && doc.size() == 3U && *doc.at(1) == AnnotationItem{restyled},
                 "Undo delete restores Brush at exact original Z-order index 1");
    ok &= expect(stack.undo() && *doc.at(1) == AnnotationItem{uStroke},
                 "Undo restyle restores original Brush color and width");
    ok &= expect(stack.redo() && *doc.at(1) == AnnotationItem{restyled},
                 "Redo restyle re-applies updated Brush");

    CaptureHistoryStore histStore;
    const MonitorDescriptor mon{
        .id = "mon0",
        .physicalBounds = {0, 0, 1920, 1080},
        .logicalBounds = {0, 0, 1920, 1080},
        .devicePixelRatio = 1.0,
        .isPrimary = true,
    };
    const auto added = histStore.addPendingEntry(
        0, {mon}, {0, 0, 500, 500}, doc.items(), "entry_dir", {"mon_0.png"});
    ok &= expect(histStore.markEntryReady(added.id), "History entry marked ready");
    const CaptureHistoryEntry* restored = histStore.findById(added.id);
    ok &= expect(restored != nullptr && restored->annotations.size() == 3U &&
                     restored->annotations[1] == AnnotationItem{restyled},
                 "CaptureHistoryStore must snapshot and restore BrushAnnotation intact");

    return ok;
}

bool testWheelSizingSteppingAccumulatorGuardsAndCoalescing() {
    bool ok = true;

    // 1. Reversible stroke width stepping [1..24]: +1 in 1..10, +2 in 10..24
    const std::vector<int> expectedStrokeSeq = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16, 18, 20, 22, 24};
    int cur = 1;
    for (std::size_t i = 1U; i < expectedStrokeSeq.size(); ++i) {
        cur = stepAnnotationStrokeWidth(cur, +1);
        ok &= expect(cur == expectedStrokeSeq[i], "Stroke width up-step must follow 1..10..24");
    }
    ok &= expect(stepAnnotationStrokeWidth(24, +3) == 24, "Stroke width clamps at max 24");
    for (std::size_t i = expectedStrokeSeq.size() - 1U; i > 0U; --i) {
        cur = stepAnnotationStrokeWidth(cur, -1);
        ok &= expect(cur == expectedStrokeSeq[i - 1U],
                     "Stroke width down-step must mirror up-step cleanly");
    }
    ok &= expect(stepAnnotationStrokeWidth(1, -3) == 1, "Stroke width clamps at min 1");
    ok &= expect(stepAnnotationStrokeWidth(11, -1) == 10,
                 "Odd stroke width 11 down-steps cleanly to 10");

    // 2. Mosaic Brush Width [8..64] step 4 & Mosaic Block Size [4..36] step 2
    ok &= expect(stepMosaicBrushWidth(16, +3) == 28, "Mosaic brush 16 + 3 notches == 28");
    ok &= expect(stepMosaicBrushWidth(28, +4) == 44, "Mosaic brush 28 + 4 notches == 44");
    ok &= expect(stepMosaicBrushWidth(60, +5) == 64, "Mosaic brush clamps at max 64");
    ok &= expect(stepMosaicBrushWidth(12, -5) == 8, "Mosaic brush clamps at min 8");

    ok &= expect(stepMosaicBlockSize(8, +2) == 12, "Mosaic block 8 + 2 notches == 12");
    ok &= expect(stepMosaicBlockSize(12, +3) == 18, "Mosaic block 12 + 3 notches == 18");
    ok &= expect(stepMosaicBlockSize(34, +5) == 36, "Mosaic block clamps at max 36");
    ok &= expect(stepMosaicBlockSize(6, -5) == 4, "Mosaic block clamps at min 4");

    // 3. Text Font Size [8..144]: +/-2 below 36, +/-4 above 36
    ok &= expect(stepAnnotationFontSize(32, +1) == 34, "Font 32 -> 34");
    ok &= expect(stepAnnotationFontSize(34, +1) == 36, "Font 34 -> 36");
    ok &= expect(stepAnnotationFontSize(36, +1) == 40, "Font 36 -> 40");
    ok &= expect(stepAnnotationFontSize(40, +1) == 44, "Font 40 -> 44");
    ok &= expect(stepAnnotationFontSize(44, -1) == 40, "Font 44 -> 40");
    ok &= expect(stepAnnotationFontSize(40, -1) == 36, "Font 40 -> 36");
    ok &= expect(stepAnnotationFontSize(36, -1) == 34, "Font 36 -> 34");
    ok &= expect(stepAnnotationFontSize(140, +5) == 144, "Font clamps at max 144");
    ok &= expect(stepAnnotationFontSize(10, -5) == 8, "Font clamps at min 8");

    // 4. Precision-touchpad WheelNotchAccumulator
    WheelNotchAccumulator acc;
    ok &= expect(acc.addDelta(30) == 0 && acc.remainder() == 30, "Sub-120 delta accumulates");
    ok &= expect(acc.addDelta(30) == 0 && acc.remainder() == 60, "60/120 accumulated");
    ok &= expect(acc.addDelta(30) == 0 && acc.remainder() == 90, "90/120 accumulated");
    ok &= expect(acc.addDelta(30) == 1 && acc.remainder() == 0, "120/120 emits exactly +1 notch");
    ok &= expect(acc.addDelta(90) == 0 && acc.remainder() == 90, "Residue stored");
    ok &= expect(acc.addDelta(-60) == 0 && acc.remainder() == -60,
                 "Direction reversal clears opposite-sign residue immediately");
    ok &= expect(acc.addDelta(-60) == -1 && acc.remainder() == 0,
                 "Reversed deltas emit -1 notch cleanly");
    ok &= expect(acc.addDelta(360) == 3 && acc.remainder() == 0, "Multi-detent emits +3 notches");

    // 5. Non-interference wheel guard matrix
    const AnnotationWheelGuardInput validBase{
        .isAdjustingWithSelection = true,
        .isDraggingSelection = false,
        .isDrawingAnnotation = false,
        .isEditingAnnotation = false,
        .hasActiveInlineText = false,
        .hasOpenStyleBarPopup = false,
        .hasOpenStyleBarNumericInput = false,
        .cursorOverFloatingUi = false,
        .effectiveTool = AnnotationTool::Brush,
    };
    ok &= expect(shouldHandleAnnotationWheel(validBase),
                 "Eligible Adjusting + Brush canvas wheel must be handled");
    {
        auto g = validBase;
        g.effectiveTool = AnnotationTool::None;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Tool::None with no selection must reject");
    }
    {
        auto g = validBase;
        g.hasActiveInlineText = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Active InlineTextEditor must block wheel");
    }
    {
        auto g = validBase;
        g.hasOpenStyleBarPopup = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Open StyleBar popup must block wheel");
    }
    {
        auto g = validBase;
        g.hasOpenStyleBarNumericInput = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Open numeric font input must block wheel");
    }
    {
        auto g = validBase;
        g.cursorOverFloatingUi = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Cursor over OCR/toolbars must block wheel");
    }
    {
        auto g = validBase;
        g.isDrawingAnnotation = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Active drawing stroke must block wheel");
    }
    {
        auto g = validBase;
        g.isEditingAnnotation = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Active drag-edit must block wheel");
    }
    {
        auto g = validBase;
        g.isDraggingSelection = true;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Active selection drag must block wheel");
    }
    {
        auto g = validBase;
        g.isAdjustingWithSelection = false;
        ok &= expect(!shouldHandleAnnotationWheel(g), "Non-Adjusting state must block wheel");
    }

    // 6. CommandStack Undo/Redo coalescing for consecutive wheel-size ticks
    AnnotationDocument doc;
    CommandStack stack;
    BoxAnnotation box0{.bounds = {10, 10, 80, 60}, .strokeWidthPx = 4};
    BoxAnnotation box1{.bounds = {120, 10, 80, 60}, .strokeWidthPx = 4};
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{box0}));
    stack.execute(std::make_unique<AddAnnotationCommand>(doc, AnnotationItem{box1}));

    // 4 consecutive wheel ticks on box0 with coalesceKey=101 -> must merge into 1 Undo step!
    BoxAnnotation prev = box0;
    for (const int nextW : {5, 6, 7, 10}) {
        BoxAnnotation next = prev;
        next.strokeWidthPx = nextW;
        stack.execute(std::make_unique<UpdateAnnotationCommand>(
            doc, 0, AnnotationItem{prev}, AnnotationItem{next}, /*coalesceKey=*/101));
        prev = next;
    }
    ok &= expect(stack.undoCount() == 3U,
                 "4 coalesced wheel updates must occupy only 1 Undo entry (total 3 with 2 adds)");
    ok &= expect(std::get<BoxAnnotation>(*doc.at(0)).strokeWidthPx == 10,
                 "Coalesced updates leave latest strokeWidthPx == 10");

    // Different coalesceKey=102 starts a distinct Undo step
    BoxAnnotation afterKey2 = prev;
    afterKey2.strokeWidthPx = 14;
    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 0, AnnotationItem{prev}, AnnotationItem{afterKey2}, /*coalesceKey=*/102));
    ok &= expect(stack.undoCount() == 4U, "Different coalesceKey must not merge");

    // coalesceKey=0 never merges
    BoxAnnotation afterZero = afterKey2;
    afterZero.strokeWidthPx = 16;
    stack.execute(std::make_unique<UpdateAnnotationCommand>(
        doc, 0, AnnotationItem{afterKey2}, AnnotationItem{afterZero}, /*coalesceKey=*/0));
    ok &= expect(stack.undoCount() == 5U, "coalesceKey=0 must never merge");

    // Undo back: 16 -> 14 -> 10 -> 4 (single undo reverts entire 4->5->6->7->10 gesture!)
    ok &= expect(stack.undo() && std::get<BoxAnnotation>(*doc.at(0)).strokeWidthPx == 14,
                 "Undo 1 reverts non-coalesced 16 -> 14");
    ok &= expect(stack.undo() && std::get<BoxAnnotation>(*doc.at(0)).strokeWidthPx == 10,
                 "Undo 2 reverts key 102 (14 -> 10)");
    ok &= expect(stack.undo() && std::get<BoxAnnotation>(*doc.at(0)).strokeWidthPx == 4,
                 "Undo 3 reverts entire coalesced key 101 gesture (10 -> 4) in one step");
    ok &= expect(stack.redo() && std::get<BoxAnnotation>(*doc.at(0)).strokeWidthPx == 10,
                 "Redo restores coalesced key 101 gesture (4 -> 10) in one step");

    return ok;
}

bool testWidenedAnnotationStyleSettingsPersistence() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tempRoot =
        fs::temp_directory_path() / ("aidiediepaste_p2_wheel_cfg_" + std::to_string(stamp));
    fs::create_directories(tempRoot / "app");
    const auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");

    bool ok = true;
    {
        AppSettings writer(loc);
        writer.setAnnotationStrokeWidth(24);
        writer.setAnnotationMosaicBrushWidth(64);
        writer.setAnnotationMosaicBlockSize(36);
    }
    {
        AppSettings reader(loc);
        ok &= expect(reader.annotationStrokeWidth() == 24,
                     "Widened max stroke width 24 must persist in settings.ini");
        ok &= expect(reader.annotationMosaicBrushWidth() == 64,
                     "Max mosaic brush width 64 must persist in settings.ini");
        ok &= expect(reader.annotationMosaicBlockSize() == 36,
                     "Max mosaic block size 36 must persist in settings.ini");

        reader.setAnnotationStrokeWidth(99);
        reader.setAnnotationMosaicBrushWidth(120);
        reader.setAnnotationMosaicBlockSize(80);
    }
    {
        AppSettings readerMax(loc);
        ok &= expect(readerMax.annotationStrokeWidth() == 24, "Stroke > 24 clamps to 24");
        ok &= expect(readerMax.annotationMosaicBrushWidth() == 64, "Mosaic brush > 64 clamps to 64");
        ok &= expect(readerMax.annotationMosaicBlockSize() == 36, "Mosaic block > 36 clamps to 36");

        readerMax.setAnnotationStrokeWidth(0);
        readerMax.setAnnotationMosaicBrushWidth(2);
        readerMax.setAnnotationMosaicBlockSize(1);
    }
    {
        AppSettings readerMin(loc);
        ok &= expect(readerMin.annotationStrokeWidth() == 1, "Stroke < 1 clamps to 1");
        ok &= expect(readerMin.annotationMosaicBrushWidth() == 8, "Mosaic brush < 8 clamps to 8");
        ok &= expect(readerMin.annotationMosaicBlockSize() == 4, "Mosaic block < 4 clamps to 4");
    }

    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    return ok;
}

bool testEraserPartialSplitBrushAndMosaicBrush() {
    bool ok = true;

    // 1. Splitting a sparse 2-point 400 px BrushAnnotation through its middle into 2 clean pieces
    //    sandwiched between a Box (index 0) and Text (index 2) to verify exact Z-order preservation.
    const BoxAnnotation bottomBox{
        .bounds = {10, 10, 50, 50},
        .color = {59, 130, 246, 255},
        .strokeWidthPx = 4,
    };
    const BrushAnnotation longBrush{
        .points = {{0, 100}, {400, 100}},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {0, 100, 401, 1},
    };
    const TextAnnotation topText{
        .anchor = {10, 200},
        .utf8Text = "Top label",
        .color = {255, 255, 255, 255},
        .fontPixelSize = 20,
        .measuredSize = {90, 26},
    };

    const std::vector<AnnotationItem> initialItems = {bottomBox, longBrush, topText};
    // Vertical capsule crossing x = 200 with radius = 10 -> effective radius = 10 + 4/2 = 12 px.
    const EraseSweepResult splitRes =
        eraseWithCapsule(initialItems, EraserCapsule{{200, 80}, {200, 120}, 10.0});

    ok &= expect(splitRes.modified, "Middle sweep across 400px BrushAnnotation must modify document");
    ok &= expect(splitRes.updatedItems.size() == 4U,
                 "Split 400px BrushAnnotation must yield 4 total items (Box, Left, Right, Text)");
    ok &= expect(!splitRes.dirtyBounds.isEmpty() &&
                     splitRes.dirtyBounds.contains({200, 100}),
                 "Erase dirtyBounds must cover the split stroke region");

    if (splitRes.updatedItems.size() == 4U) {
        ok &= expect(splitRes.updatedItems[0] == AnnotationItem{bottomBox},
                     "Index 0 bottom Box must remain untouched at original Z-order");
        ok &= expect(splitRes.updatedItems[3] == AnnotationItem{topText},
                     "Top Text must remain above split Brush pieces at original Z-order");

        const auto* leftPiece = std::get_if<BrushAnnotation>(&splitRes.updatedItems[1]);
        const auto* rightPiece = std::get_if<BrushAnnotation>(&splitRes.updatedItems[2]);
        ok &= expect(leftPiece != nullptr && rightPiece != nullptr,
                     "Both replacement pieces must be BrushAnnotations");
        if (leftPiece != nullptr && rightPiece != nullptr) {
            ok &= expect(isAnnotationValid(splitRes.updatedItems[1]) &&
                             isAnnotationValid(splitRes.updatedItems[2]),
                         "Both split Brush pieces must satisfy isAnnotationValid");
            ok &= expect(leftPiece->color == longBrush.color &&
                             leftPiece->strokeWidthPx == longBrush.strokeWidthPx &&
                             rightPiece->color == longBrush.color &&
                             rightPiece->strokeWidthPx == longBrush.strokeWidthPx,
                         "Split Brush pieces must preserve exact color and strokeWidthPx");
            ok &= expect(leftPiece->points.size() == 2U &&
                             leftPiece->points[0] == PhysicalPoint{0, 100} &&
                             leftPiece->points[1] == PhysicalPoint{188, 100},
                         "Left split Brush piece must span (0,100) -> (188,100)");
            ok &= expect(rightPiece->points.size() == 2U &&
                             rightPiece->points[0] == PhysicalPoint{212, 100} &&
                             rightPiece->points[1] == PhysicalPoint{400, 100},
                         "Right split Brush piece must span (212,100) -> (400,100)");
            ok &= expect(leftPiece->cachedPointBounds == PhysicalRect{0, 100, 189, 1} &&
                             rightPiece->cachedPointBounds == PhysicalRect{212, 100, 189, 1},
                         "Split Brush pieces must have exact updated cachedPointBounds");
        }
    }

    // 2. U-shaped multi-segment BrushAnnotation split across both vertical legs -> 3 valid pieces
    const BrushAnnotation uBrush{
        .points = {{100, 100}, {100, 300}, {200, 300}, {200, 100}},
        .color = {34, 197, 94, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {100, 100, 101, 201},
    };
    const std::vector<AnnotationItem> uItems = {uBrush};
    const EraseSweepResult uSplit =
        eraseWithCapsule(uItems, EraserCapsule{{50, 200}, {250, 200}, 10.0});
    ok &= expect(uSplit.modified && uSplit.updatedItems.size() == 3U,
                 "Horizontal sweep across U-shaped Brush must split into 3 clean pieces");
    for (const auto& piece : uSplit.updatedItems) {
        ok &= expect(isAnnotationValid(piece), "Every U-split piece must satisfy isAnnotationValid");
    }

    // 3. Single-point Brush dot: miss vs hit, plus complete wipe of short multi-point stroke (0 dust)
    const BrushAnnotation singleDot{
        .points = {{100, 100}},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 6,
        .cachedPointBounds = {100, 100, 1, 1},
    };
    const std::vector<AnnotationItem> dotItems = {singleDot};
    ok &= expect(!eraseWithCapsule(dotItems, EraserCapsule{{130, 100}, {130, 100}, 10.0}).modified,
                 "Eraser outside single-point Brush dot must not modify");
    const EraseSweepResult dotHit =
        eraseWithCapsule(dotItems, EraserCapsule{{110, 100}, {110, 100}, 10.0});
    ok &= expect(dotHit.modified && dotHit.updatedItems.empty(),
                 "Eraser touching single-point Brush dot must remove it cleanly");

    const BrushAnnotation shortStroke{
        .points = {{100, 100}, {110, 100}},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {100, 100, 11, 1},
    };
    const std::vector<AnnotationItem> shortItems = {shortStroke};
    const EraseSweepResult wipedShort =
        eraseWithCapsule(shortItems, EraserCapsule{{105, 100}, {105, 100}, 20.0});
    ok &= expect(wipedShort.modified && wipedShort.updatedItems.empty(),
                 "Completely covered multi-point Brush stroke must emit 0 pieces (zero dust)");

    // 4. Negative-X secondary monitor Brush splitting
    const BrushAnnotation negBrush{
        .points = {{-800, 100}, {-400, 100}},
        .color = {245, 158, 11, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {-800, 100, 401, 1},
    };
    const std::vector<AnnotationItem> negItems = {negBrush};
    const EraseSweepResult negSplit =
        eraseWithCapsule(negItems, EraserCapsule{{-600, 100}, {-600, 100}, 10.0});
    ok &= expect(negSplit.modified && negSplit.updatedItems.size() == 2U,
                 "Negative-X secondary monitor Brush must split into 2 pieces cleanly");
    if (negSplit.updatedItems.size() == 2U) {
        const auto& negL = std::get<BrushAnnotation>(negSplit.updatedItems[0]);
        const auto& negR = std::get<BrushAnnotation>(negSplit.updatedItems[1]);
        ok &= expect(negL.points.back() == PhysicalPoint{-612, 100} &&
                         negR.points.front() == PhysicalPoint{-588, 100},
                     "Negative-X Brush split coordinates must be exact");
    }

    // 5. Partial vector-split of MosaicAnnotation (MosaicShape::Brush) + whole-erase of Mosaic Rect
    const MosaicAnnotation mosaicBrush{
        .shape = MosaicShape::Brush,
        .points = {{0, 300}, {400, 300}},
        .rect = {},
        .brushWidthPx = 28,
        .blockSizePx = 12,
    };
    const MosaicAnnotation mosaicRect{
        .shape = MosaicShape::Rect,
        .points = {},
        .rect = {500, 260, 120, 80},
        .brushWidthPx = 28,
        .blockSizePx = 16,
    };
    const std::vector<AnnotationItem> mosaicItems = {mosaicBrush, mosaicRect};
    // Radius 10 + mosaic brush half-width 14 = 24 px -> cut [176, 224]
    const EraseSweepResult mosaicBrushSplit =
        eraseWithCapsule(mosaicItems, EraserCapsule{{200, 290}, {200, 310}, 10.0});
    ok &= expect(mosaicBrushSplit.modified && mosaicBrushSplit.updatedItems.size() == 3U,
                 "Mosaic Brush split must yield 2 Mosaic Brush pieces + untouched Mosaic Rect");
    if (mosaicBrushSplit.updatedItems.size() == 3U) {
        const auto* mL = std::get_if<MosaicAnnotation>(&mosaicBrushSplit.updatedItems[0]);
        const auto* mR = std::get_if<MosaicAnnotation>(&mosaicBrushSplit.updatedItems[1]);
        ok &= expect(mL != nullptr && mR != nullptr &&
                         mL->shape == MosaicShape::Brush && mR->shape == MosaicShape::Brush &&
                         mL->brushWidthPx == 28 && mL->blockSizePx == 12 &&
                         mR->brushWidthPx == 28 && mR->blockSizePx == 12 &&
                         isAnnotationValid(mosaicBrushSplit.updatedItems[0]) &&
                         isAnnotationValid(mosaicBrushSplit.updatedItems[1]),
                     "Split Mosaic Brush pieces must be valid and preserve brushWidthPx & blockSizePx");
        ok &= expect(mL != nullptr && mL->points.back() == PhysicalPoint{176, 300} &&
                         mR != nullptr && mR->points.front() == PhysicalPoint{224, 300},
                     "Split Mosaic Brush endpoints must compensate for RoundCap half-width");
        ok &= expect(mosaicBrushSplit.updatedItems[2] == AnnotationItem{mosaicRect},
                     "Untouched Mosaic Rect must remain intact at original Z-order");
    }

    // Whole-erase Mosaic Rect
    const EraseSweepResult mosaicRectErase =
        eraseWithCapsule(mosaicItems, EraserCapsule{{560, 300}, {560, 300}, 10.0});
    ok &= expect(mosaicRectErase.modified && mosaicRectErase.updatedItems.size() == 1U &&
                     mosaicRectErase.updatedItems[0] == AnnotationItem{mosaicBrush},
                 "Touching Mosaic Rect must whole-erase it while leaving Mosaic Brush intact");

    return ok;
}

bool testEraserWholeObjectRulesAndHoverPreview() {
    bool ok = true;

    AnnotationDocument doc;
    const BoxAnnotation hollowBox{
        .bounds = {100, 100, 300, 200},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
    };
    const BrushAnnotation innerDoodle{
        .points = {{180, 200}, {320, 200}},
        .color = {59, 130, 246, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {180, 200, 141, 1},
    };
    const ArrowAnnotation solidArrow{
        .start = {500, 100},
        .end = {700, 100},
        .color = {34, 197, 94, 255},
        .strokeWidthPx = 6,
        .headStyle = LineHeadStyle::Arrow,
        .strokeStyle = LineStrokeStyle::Solid,
    };
    const ArrowAnnotation plainLine{
        .start = {500, 200},
        .end = {700, 200},
        .color = {34, 197, 94, 255},
        .strokeWidthPx = 6,
        .headStyle = LineHeadStyle::None,
        .strokeStyle = LineStrokeStyle::Dashed,
    };
    const TextAnnotation labelText{
        .anchor = {500, 300},
        .utf8Text = "Erase target",
        .color = {255, 255, 255, 255},
        .fontPixelSize = 24,
        .measuredSize = {140, 32},
    };
    const MosaicAnnotation rectMosaic{
        .shape = MosaicShape::Rect,
        .points = {},
        .rect = {500, 380, 120, 60},
        .brushWidthPx = 28,
        .blockSizePx = 12,
    };

    doc.addItem(hollowBox);   // 0
    doc.addItem(innerDoodle); // 1
    doc.addItem(solidArrow);  // 2
    doc.addItem(plainLine);   // 3
    doc.addItem(labelText);   // 4
    doc.addItem(rectMosaic);  // 5

    // 1. Hollow Box interior MUST NOT highlight or erase the Box, while inner Brush splits cleanly!
    const auto interiorHover = findWholeObjectsHitByEraser(doc, {250, 200}, 12.0);
    ok &= expect(interiorHover.empty(),
                 "Hovering Eraser over Brush inside hollow Box must NOT highlight Box or Brush");

    const EraseSweepResult interiorErase =
        eraseWithCapsule(doc.items(), EraserCapsule{{250, 185}, {250, 215}, 12.0});
    ok &= expect(interiorErase.modified && interiorErase.updatedItems.size() == 7U,
                 "Erasing Brush inside hollow Box must split Brush into 2 pieces and keep Box intact");
    ok &= expect(interiorErase.updatedItems[0] == AnnotationItem{hollowBox},
                 "Hollow Box must survive erasing inside its interior");

    // 2. Touching Box border highlights & erases the Box
    const auto boxBorderHover = findWholeObjectsHitByEraser(doc, {250, 100}, 10.0);
    ok &= expect(boxBorderHover.size() == 1U && boxBorderHover[0] == 0U,
                 "Hovering Box border must report Box index 0");
    const EraseSweepResult boxBorderErase =
        eraseWithCapsule(doc.items(), EraserCapsule{{250, 95}, {250, 105}, 10.0});
    ok &= expect(boxBorderErase.modified && boxBorderErase.updatedItems.size() == 5U &&
                     std::holds_alternative<BrushAnnotation>(boxBorderErase.updatedItems[0]),
                 "Touching Box border must whole-erase Box without deleting inner Brush");

    // 3. Arrow shaft + arrowhead wing vs Plain Line (no phantom arrowhead)
    ok &= expect(findWholeObjectsHitByEraser(doc, {600, 140}, 8.0).empty(),
                 "Far point between Arrow and Plain Line must miss both");
    const auto arrowWingHover = findWholeObjectsHitByEraser(doc, {682, 112}, 4.0);
    ok &= expect(arrowWingHover.size() == 1U && arrowWingHover[0] == 2U,
                 "Touching SolidArrow arrowhead wing must highlight index 2");
    ok &= expect(findWholeObjectsHitByEraser(doc, {682, 212}, 4.0).empty(),
                 "Plain Line without arrowhead must miss phantom wing point");
    const auto lineShaftHover = findWholeObjectsHitByEraser(doc, {600, 202}, 8.0);
    ok &= expect(lineShaftHover.size() == 1U && lineShaftHover[0] == 3U,
                 "Touching Plain Line shaft must highlight index 3");

    // 4. TextAnnotation effective bounds + radiusPx
    ok &= expect(findWholeObjectsHitByEraser(doc, {480, 316}, 8.0).empty(),
                 "Point 20px outside Text bounds with radius 8 must miss");
    const auto textHover = findWholeObjectsHitByEraser(doc, {494, 316}, 8.0);
    ok &= expect(textHover.size() == 1U && textHover[0] == 4U,
                 "Point within radiusPx of Text bounds must highlight Text index 4");
    const EraseSweepResult textErase =
        eraseWithCapsule(doc.items(), EraserCapsule{{494, 316}, {494, 316}, 8.0});
    ok &= expect(textErase.modified && textErase.updatedItems.size() == 5U,
                 "Touching Text with Eraser must whole-erase Text");

    // 5. MosaicAnnotation (Rect) hit / miss
    ok &= expect(findWholeObjectsHitByEraser(doc, {480, 410}, 8.0).empty(),
                 "Point outside Mosaic Rect + radius must miss");
    const auto mosaicHover = findWholeObjectsHitByEraser(doc, {560, 410}, 8.0);
    ok &= expect(mosaicHover.size() == 1U && mosaicHover[0] == 5U,
                 "Point inside Mosaic Rect must highlight index 5");

    return ok;
}

bool testEraserFastSweepCapsuleNoTunneling() {
    bool ok = true;

    const BrushAnnotation verticalBrush{
        .points = {{200, 0}, {200, 400}},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 2,
        .cachedPointBounds = {200, 0, 1, 401},
    };
    const ArrowAnnotation verticalArrow{
        .start = {300, 0},
        .end = {300, 400},
        .color = {59, 130, 246, 255},
        .strokeWidthPx = 2,
    };

    const std::vector<AnnotationItem> items = {verticalBrush, verticalArrow};

    // Fast 400 px mouse jump from x=50 directly to x=450 (both endpoints >= 150 px away!)
    const EraseSweepResult fastRes =
        eraseWithCapsule(items, EraserCapsule{{50, 200}, {450, 200}, 8.0});

    ok &= expect(fastRes.modified, "Fast 400px capsule sweep must never tunnel past vertical strokes");
    ok &= expect(fastRes.updatedItems.size() == 2U,
                 "Fast sweep must split vertical Brush into 2 pieces and delete vertical Arrow");
    if (fastRes.updatedItems.size() == 2U) {
        const auto* topHalf = std::get_if<BrushAnnotation>(&fastRes.updatedItems[0]);
        const auto* bottomHalf = std::get_if<BrushAnnotation>(&fastRes.updatedItems[1]);
        ok &= expect(topHalf != nullptr && bottomHalf != nullptr,
                     "Both surviving items after fast sweep must be split Brush halves");
        if (topHalf != nullptr && bottomHalf != nullptr) {
            // Effective radius = 8 + 2/2 = 9 px around y = 200 -> [0..191] and [209..400]
            ok &= expect(topHalf->points.front() == PhysicalPoint{200, 0} &&
                             topHalf->points.back() == PhysicalPoint{200, 191},
                         "Top split half must span (200,0) -> (200,191)");
            ok &= expect(bottomHalf->points.front() == PhysicalPoint{200, 209} &&
                             bottomHalf->points.back() == PhysicalPoint{200, 400},
                         "Bottom split half must span (200,209) -> (200,400)");
        }
    }

    return ok;
}

bool testReplaceAnnotationsCommandUndoRedoAndEraserSettings() {
    bool ok = true;

    // 1. Single-gesture ReplaceAnnotationsCommand Undo/Redo restoring exact Z-order & geometry
    AnnotationDocument doc;
    CommandStack stack;

    const BoxAnnotation item0{.bounds = {10, 10, 60, 60}, .strokeWidthPx = 4};
    const BrushAnnotation item1{
        .points = {{100, 100}, {300, 100}},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
        .cachedPointBounds = {100, 100, 201, 1},
    };
    const MosaicAnnotation item2{
        .shape = MosaicShape::Rect,
        .points = {},
        .rect = {340, 80, 60, 40},
        .brushWidthPx = 28,
        .blockSizePx = 12,
    };
    const TextAnnotation item3{
        .anchor = {10, 200},
        .utf8Text = "Keep Z-order",
        .fontPixelSize = 20,
        .measuredSize = {110, 26},
    };

    doc.addItem(item0);
    doc.addItem(item1);
    doc.addItem(item2);
    doc.addItem(item3);

    const std::vector<AnnotationItem> beforeSnapshot = doc.items();
    const std::uint64_t revBeforeGesture = doc.revision();

    // Simulate multi-move live drag: move 1 splits Brush, move 2 deletes Mosaic Rect
    EraseSweepResult step1 = eraseWithCapsule(doc.items(), EraserCapsule{{200, 80}, {200, 120}, 10.0});
    ok &= expect(step1.modified, "Live step 1 splits Brush");
    doc.replaceAll(std::move(step1.updatedItems));

    EraseSweepResult step2 = eraseWithCapsule(doc.items(), EraserCapsule{{360, 100}, {380, 100}, 10.0});
    ok &= expect(step2.modified, "Live step 2 deletes Mosaic Rect");
    doc.replaceAll(std::move(step2.updatedItems));

    const std::vector<AnnotationItem> afterSnapshot = doc.items();
    ok &= expect(afterSnapshot.size() == 4U && doc.revision() > revBeforeGesture,
                 "After 2 live steps: Box, BrushL, BrushR, Text (rev bumped)");

    // Commit ONE ReplaceAnnotationsCommand on mouse release
    stack.execute(
        std::make_unique<ReplaceAnnotationsCommand>(doc, beforeSnapshot, afterSnapshot));
    ok &= expect(stack.undoCount() == 1U, "Entire multi-move erase drag must be 1 Undo command");

    // No-op sweep over empty space must report modified == false and push nothing onto Undo
    const EraseSweepResult noopSweep =
        eraseWithCapsule(doc.items(), EraserCapsule{{900, 900}, {950, 950}, 10.0});
    ok &= expect(!noopSweep.modified && noopSweep.updatedItems.empty() && stack.undoCount() == 1U,
                 "No-op erase sweep must not modify document or push Undo entry");

    // Single Undo restores all 4 original items in exact Z-order and un-split Brush geometry
    const std::uint64_t revBeforeUndo = doc.revision();
    ok &= expect(stack.undo(), "Single Undo reverts entire erase gesture");
    ok &= expect(doc.revision() > revBeforeUndo, "Undo ReplaceAnnotationsCommand must bump revision");
    ok &= expect(doc.items() == beforeSnapshot,
                 "Single Undo must restore exact original Z-order and un-split geometry");

    // Single Redo re-applies the split + delete
    ok &= expect(stack.redo(), "Single Redo re-applies entire erase gesture");
    ok &= expect(doc.items() == afterSnapshot,
                 "Single Redo must re-apply exact post-erase snapshot");

    // 2. stepEraserDiameter clamping [8, 64] & hitting 12 / 20 / 36 presets + wheel guard
    ok &= expect(clampEraserDiameter(0) == 8 && clampEraserDiameter(200) == 64,
                 "clampEraserDiameter must enforce [8, 64]");
    ok &= expect(stepEraserDiameter(20, -2) == 12, "Eraser 20 - 2 notches == 12 (S preset)");
    ok &= expect(stepEraserDiameter(12, +2) == 20, "Eraser 12 + 2 notches == 20 (M preset)");
    ok &= expect(stepEraserDiameter(20, +4) == 36, "Eraser 20 + 4 notches == 36 (L preset)");
    ok &= expect(stepEraserDiameter(8, -4) == 8, "Eraser clamps at min 8");
    ok &= expect(stepEraserDiameter(64, +4) == 64, "Eraser clamps at max 64");

    AnnotationWheelGuardInput eraserGuard{
        .isAdjustingWithSelection = true,
        .effectiveTool = AnnotationTool::Eraser,
    };
    ok &= expect(shouldHandleAnnotationWheel(eraserGuard),
                 "Wheel resizing must be allowed while Eraser tool is active");
    eraserGuard.isErasing = true;
    ok &= expect(!shouldHandleAnnotationWheel(eraserGuard),
                 "Wheel resizing must be blocked while actively erasing mid-drag");

    // 3. AppSettings [Annotation]/eraser_width persistence, clamping, and non-numeric fallback
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tempRoot =
        fs::temp_directory_path() / ("aidiediepaste_p2_eraser_cfg_" + std::to_string(stamp));
    fs::create_directories(tempRoot / "app");
    const auto loc = resolveConfigLocation(tempRoot / "app", tempRoot / "fallback");

    {
        AppSettings fresh(loc);
        ok &= expect(fresh.annotationEraserWidth() == kDefaultEraserDiameterPx,
                     "Fresh AppSettings eraser_width must default to 20");
        fresh.setAnnotationEraserWidth(36);
    }
    {
        AppSettings reader(loc);
        ok &= expect(reader.annotationEraserWidth() == 36,
                     "Persisted eraser_width=36 must round-trip in settings.ini");
        reader.setAnnotationEraserWidth(2);
    }
    {
        AppSettings readerMin(loc);
        ok &= expect(readerMin.annotationEraserWidth() == 8,
                     "Out-of-range eraser_width < 8 must clamp to 8");
        readerMin.setAnnotationEraserWidth(120);
    }
    {
        AppSettings readerMax(loc);
        ok &= expect(readerMax.annotationEraserWidth() == 64,
                     "Out-of-range eraser_width > 64 must clamp to 64");
        readerMax.setValue(QStringLiteral("Annotation/eraser_width"), QStringLiteral("invalid"));
        readerMax.sync();
    }
    {
        AppSettings readerGarbage(loc);
        ok &= expect(readerGarbage.annotationEraserWidth() == kDefaultEraserDiameterPx,
                     "Non-numeric hand-edited eraser_width must fall back cleanly to default 20");
    }

    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    return ok;
}

bool testOcrRedactionRenderFilter() {
    bool ok = true;

    const AnnotationItem boxItem = BoxAnnotation{
        .bounds = {10, 10, 100, 50},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
    };
    const AnnotationItem arrowItem = ArrowAnnotation{
        .start = {10, 10},
        .end = {120, 60},
        .color = {239, 68, 68, 255},
        .strokeWidthPx = 4,
    };
    const AnnotationItem textItem = TextAnnotation{
        .anchor = {20, 20},
        .utf8Text = "Callout",
        .color = {239, 68, 68, 255},
        .fontPixelSize = 24,
    };
    const AnnotationItem brushItem = BrushAnnotation{
        .points = {{10, 10}, {80, 10}},
        .color = {0, 0, 0, 255},
        .strokeWidthPx = 24,
    };
    const AnnotationItem mosaicRectItem = MosaicAnnotation{
        .shape = MosaicShape::Rect,
        .rect = {10, 10, 120, 40},
        .blockSizePx = 12,
    };
    const AnnotationItem mosaicBrushItem = MosaicAnnotation{
        .shape = MosaicShape::Brush,
        .points = {{10, 20}, {120, 20}},
        .brushWidthPx = 32,
        .blockSizePx = 12,
    };

    // Only Mosaic (Rect & Brush) and Brush count as OCR-redacting annotations.
    ok &= expect(!isOcrRedactingAnnotation(boxItem),
                 "BoxAnnotation must NOT be classified as OCR-redacting");
    ok &= expect(!isOcrRedactingAnnotation(arrowItem),
                 "ArrowAnnotation must NOT be classified as OCR-redacting");
    ok &= expect(!isOcrRedactingAnnotation(textItem),
                 "TextAnnotation must NOT be classified as OCR-redacting");
    ok &= expect(isOcrRedactingAnnotation(brushItem),
                 "BrushAnnotation MUST be classified as OCR-redacting");
    ok &= expect(isOcrRedactingAnnotation(mosaicRectItem),
                 "MosaicAnnotation (Rect) MUST be classified as OCR-redacting");
    ok &= expect(isOcrRedactingAnnotation(mosaicBrushItem),
                 "MosaicAnnotation (Brush) MUST be classified as OCR-redacting");

    for (const AnnotationItem& item :
         {boxItem, arrowItem, textItem, brushItem, mosaicRectItem, mosaicBrushItem}) {
        ok &= expect(matchesAnnotationRenderFilter(item, AnnotationRenderFilter::All),
                     "AnnotationRenderFilter::All must include every annotation type");
    }

    ok &= expect(!matchesAnnotationRenderFilter(boxItem, AnnotationRenderFilter::RedactionsOnly),
                 "RedactionsOnly must exclude BoxAnnotation");
    ok &= expect(!matchesAnnotationRenderFilter(arrowItem, AnnotationRenderFilter::RedactionsOnly),
                 "RedactionsOnly must exclude ArrowAnnotation");
    ok &= expect(!matchesAnnotationRenderFilter(textItem, AnnotationRenderFilter::RedactionsOnly),
                 "RedactionsOnly must exclude TextAnnotation");
    ok &= expect(matchesAnnotationRenderFilter(brushItem, AnnotationRenderFilter::RedactionsOnly),
                 "RedactionsOnly must include BrushAnnotation");
    ok &= expect(
        matchesAnnotationRenderFilter(mosaicRectItem, AnnotationRenderFilter::RedactionsOnly),
        "RedactionsOnly must include MosaicAnnotation (Rect)");
    ok &= expect(
        matchesAnnotationRenderFilter(mosaicBrushItem, AnnotationRenderFilter::RedactionsOnly),
        "RedactionsOnly must include MosaicAnnotation (Brush)");

    return ok;
}

bool testColorUtilsHsvHexRgbAndRecentCustomColors() {
    bool ok = true;

    // 1. Primary & boundary RGB <-> HSV conversions
    const auto nearHsv = [](const HsvColor& a, double h, double s, double v) {
        return std::abs(a.hue - h) <= 0.5 && std::abs(a.saturation - s) <= 1e-3 &&
               std::abs(a.value - v) <= 1e-3;
    };
    ok &= expect(nearHsv(rgbToHsv({255, 0, 0, 255}), 0.0, 1.0, 1.0), "Red HSV");
    ok &= expect(nearHsv(rgbToHsv({255, 255, 0, 255}), 60.0, 1.0, 1.0), "Yellow HSV");
    ok &= expect(nearHsv(rgbToHsv({0, 255, 0, 255}), 120.0, 1.0, 1.0), "Green HSV");
    ok &= expect(nearHsv(rgbToHsv({0, 255, 255, 255}), 180.0, 1.0, 1.0), "Cyan HSV");
    ok &= expect(nearHsv(rgbToHsv({0, 0, 255, 255}), 240.0, 1.0, 1.0), "Blue HSV");
    ok &= expect(nearHsv(rgbToHsv({255, 0, 255, 255}), 300.0, 1.0, 1.0), "Magenta HSV");
    ok &= expect(nearHsv(rgbToHsv({255, 255, 255, 255}), 0.0, 0.0, 1.0), "White HSV");
    ok &= expect(nearHsv(rgbToHsv({0, 0, 0, 255}), 0.0, 0.0, 0.0), "Black HSV");

    // Achromatic hue preservation helper keeps existing hue on white/gray/black
    ok &= expect(std::abs(rgbToHsvPreservingHue({255, 255, 255, 255}, 215.0).hue - 215.0) <= 1e-6,
                 "rgbToHsvPreservingHue must preserve fallback hue on white");
    ok &= expect(std::abs(rgbToHsvPreservingHue({0, 0, 0, 255}, 215.0).hue - 215.0) <= 1e-6,
                 "rgbToHsvPreservingHue must preserve fallback hue on black");
    ok &= expect(std::abs(rgbToHsvPreservingHue({128, 128, 128, 255}, 215.0).hue - 215.0) <= 1e-6,
                 "rgbToHsvPreservingHue must preserve fallback hue on gray");

    // Dense RGB grid round-trip fidelity (exact channel match across 7^3 = 343 colors)
    constexpr std::array<std::uint8_t, 7> kGrid = {0, 17, 64, 128, 192, 238, 255};
    for (const std::uint8_t r : kGrid) {
        for (const std::uint8_t g : kGrid) {
            for (const std::uint8_t b : kGrid) {
                const RgbaColor orig{r, g, b, 255};
                const RgbaColor rt = hsvToRgb(rgbToHsv(orig));
                if (rt != orig) {
                    ok &= expect(false, "rgbToHsv -> hsvToRgb round-trip must be exact");
                    break;
                }
            }
        }
    }

    // Hue wraparound / clamping / NaN safety
    ok &= expect(hsvToRgb({-60.0, 1.0, 1.0}) == RgbaColor{255, 0, 255, 255},
                 "Negative hue -60 must wrap cleanly to Magenta");
    ok &= expect(hsvToRgb({420.0, 1.0, 1.0}) == RgbaColor{255, 255, 0, 255},
                 "Hue 420 must wrap cleanly to Yellow");
    ok &= expect(hsvToRgb({std::nan(""), 1.5, -0.5}) == RgbaColor{0, 0, 0, 255},
                 "NaN/out-of-range HSV must clamp safely to opaque RGB");

    // 2. formatHexColor / parseHexColor / formatRgbColor
    ok &= expect(formatHexColor({0x10, 0xB9, 0x81, 120}) == "#10B981",
                 "formatHexColor must produce canonical uppercase #RRGGBB");
    ok &= expect(formatRgbColor({239, 68, 68, 255}) == "239, 68, 68",
                 "formatRgbColor must format 'R, G, B'");

    ok &= expect(parseHexColor("#10b981") == RgbaColor{0x10, 0xB9, 0x81, 255},
                 "parseHexColor must accept lowercase #RRGGBB");
    ok &= expect(parseHexColor("  10B981\t\n") == RgbaColor{0x10, 0xB9, 0x81, 255},
                 "parseHexColor must accept trimmed RRGGBB without '#'");
    ok &= expect(parseHexColor("#0aF") == RgbaColor{0x00, 0xAA, 0xFF, 255},
                 "parseHexColor must expand #RGB shorthand");
    ok &= expect(parseHexColor("f08") == RgbaColor{0xFF, 0x00, 0x88, 255},
                 "parseHexColor must expand bare RGB shorthand");
    for (const char* invalid :
         {"", "   ", "#", "#1", "#12", "#1234", "#12345", "#1234567", "##112233", "#GGGGGG", "#12Z"}) {
        ok &= expect(!parseHexColor(invalid).has_value(),
                     "Malformed hex string must be rejected cleanly");
    }

    // 3. Recent custom colors MRU, preset exclusion, deduplication, max-6 cap & serialization
    std::vector<RgbaColor> recent;
    ok &= expect(!recordRecentCustomColor(recent, kAnnotationPresetColors[0]),
                 "Built-in preset Red must NOT be recorded in recent custom colors");
    ok &= expect(!recordRecentCustomColor(recent, kAnnotationPresetColors[5]),
                 "Built-in preset White must NOT be recorded in recent custom colors");
    ok &= expect(recent.empty(), "Recent list must stay empty after preset attempts");

    const std::array<RgbaColor, 7> kCustom = {{
        {0x11, 0x22, 0x33, 255},
        {0x22, 0x33, 0x44, 255},
        {0x33, 0x44, 0x55, 255},
        {0x44, 0x55, 0x66, 255},
        {0x55, 0x66, 0x77, 255},
        {0x66, 0x77, 0x88, 255},
        {0x77, 0x88, 0x99, 255},
    }};
    for (std::size_t i = 0; i < 6U; ++i) {
        ok &= expect(recordRecentCustomColor(recent, kCustom[i]),
                     "Distinct custom color must modify recent list");
    }
    ok &= expect(recent.size() == kMaxRecentCustomColors && sameRgb(recent.front(), kCustom[5]) &&
                     sameRgb(recent.back(), kCustom[0]),
                 "Recent list must hold 6 items in MRU order");

    // Re-recording already-most-recent returns false (no redundant INI write)
    ok &= expect(!recordRecentCustomColor(recent, kCustom[5]),
                 "Re-recording current front color must return false");

    // Re-recording an older item promotes it to front without duplicating
    ok &= expect(recordRecentCustomColor(recent, kCustom[2]),
                 "Re-recording older custom color must promote it to front");
    ok &= expect(recent.size() == kMaxRecentCustomColors && sameRgb(recent.front(), kCustom[2]),
                 "Promoted color must sit at front while preserving cap of 6");

    // Adding a 7th distinct color evicts the oldest (kCustom[0])
    ok &= expect(recordRecentCustomColor(recent, kCustom[6]),
                 "Adding 7th custom color must evict oldest");
    ok &= expect(recent.size() == kMaxRecentCustomColors && sameRgb(recent.front(), kCustom[6]),
                 "Recent list must remain capped at 6 with newest first");
    for (const RgbaColor& c : recent) {
        ok &= expect(!sameRgb(c, kCustom[0]), "Oldest color must be evicted past cap of 6");
    }

    const std::string encoded = serializeRecentCustomColors(recent);
    ok &= expect(encoded.find(',') == std::string::npos && encoded.find(';') != std::string::npos,
                 "Serialized recent colors must use ';' delimiter and never ','");
    const std::vector<RgbaColor> parsed =
        parseRecentCustomColors(encoded + ";invalid;#EF4444;#778899", kAnnotationPresetColors);
    ok &= expect(parsed == recent,
                 "parseRecentCustomColors must round-trip cleanly while ignoring invalid/preset/dup");

    // 4. Single-Undo coalescing for continuous color dragging via UpdateAnnotationCommand
    {
        AnnotationDocument doc;
        CommandStack stack;
        const BoxAnnotation initial{
            .bounds = {10, 20, 120, 80},
            .color = {0xEF, 0x44, 0x44, 255},
            .strokeWidthPx = 4,
        };
        doc.addItem(initial);

        constexpr std::uint64_t kDragKey = 42U;
        for (int step = 1; step <= 10; ++step) {
            const AnnotationItem before = *doc.at(0);
            BoxAnnotation next = std::get<BoxAnnotation>(before);
            next.color = hsvToRgb({static_cast<double>(step * 30), 0.85, 0.9});
            stack.execute(
                std::make_unique<UpdateAnnotationCommand>(doc, 0U, before, next, kDragKey));
        }

        const RgbaColor expectedFinal = hsvToRgb({300.0, 0.85, 0.9});
        ok &= expect(stack.undoCount() == 1U,
                     "Continuous color drag with shared coalesceKey must produce exactly 1 Undo step");
        ok &= expect(std::get<BoxAnnotation>(*doc.at(0)).color == expectedFinal,
                     "Final color after coalesced drag must match last drag sample");

        ok &= expect(stack.undo(), "Single Undo must succeed");
        ok &= expect(std::get<BoxAnnotation>(*doc.at(0)).color == initial.color,
                     "Single Undo must restore original pre-drag color");

        ok &= expect(stack.redo(), "Single Redo must succeed");
        ok &= expect(std::get<BoxAnnotation>(*doc.at(0)).color == expectedFinal,
                     "Single Redo must restore final dragged color");
    }

    return ok;
}

bool testColorPickerCopyFormatHelpers() {
    bool ok = true;

    ok &= expect(toggleColorCopyFormat(ColorCopyFormat::Hex) == ColorCopyFormat::Rgb,
                 "toggleColorCopyFormat(Hex) must return Rgb");
    ok &= expect(toggleColorCopyFormat(ColorCopyFormat::Rgb) == ColorCopyFormat::Hex,
                 "toggleColorCopyFormat(Rgb) must return Hex");

    const RgbaColor black{0x00, 0x00, 0x00, 255};
    const RgbaColor white{0xFF, 0xFF, 0xFF, 255};
    const RgbaColor blue{0x25, 0x63, 0xEB, 255};

    ok &= expect(formatColorForCopy(black, ColorCopyFormat::Hex) == "#000000" &&
                     formatColorForCopy(black, ColorCopyFormat::Rgb) == "0, 0, 0",
                 "Black must format identically in Hex and Rgb copy modes");
    ok &= expect(formatColorForCopy(white, ColorCopyFormat::Hex) == "#FFFFFF" &&
                     formatColorForCopy(white, ColorCopyFormat::Rgb) == "255, 255, 255",
                 "White must format identically in Hex and Rgb copy modes");
    ok &= expect(formatColorForCopy(blue, ColorCopyFormat::Hex) == "#2563EB" &&
                     formatColorForCopy(blue, ColorCopyFormat::Rgb) == "37, 99, 235",
                 "Accent blue must format as #2563EB and '37, 99, 235'");

    ok &= expect(colorCopyFormatToKey(ColorCopyFormat::Hex) == "hex" &&
                     colorCopyFormatToKey(ColorCopyFormat::Rgb) == "rgb",
                 "colorCopyFormatToKey must return lowercase 'hex' / 'rgb'");

    ok &= expect(colorCopyFormatFromKey("rgb") == ColorCopyFormat::Rgb &&
                     colorCopyFormatFromKey("RGB") == ColorCopyFormat::Rgb &&
                     colorCopyFormatFromKey("  Rgb \t") == ColorCopyFormat::Rgb,
                 "colorCopyFormatFromKey must parse trimmed case-insensitive 'rgb'");
    for (const char* hexOrInvalid : {"hex", "HEX", " Hex ", "", "   ", "hsv", "rgba"}) {
        ok &= expect(colorCopyFormatFromKey(hexOrInvalid) == ColorCopyFormat::Hex,
                     "colorCopyFormatFromKey must default hex/empty/invalid keys safely to Hex");
    }

    return ok;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);

    bool allPassed = true;
    allPassed &= testDocumentAndCommandStackUndoRedo();
    allPassed &= testValidationAndBoundsPadding();
    allPassed &= testFloorDivAndNegativeCoordinateTranslation();
    allPassed &= testAnnotationStyleSettingsPersistence();
    allPassed &= testHollowBoxHitTestResizeAndClampedMove();
    allPassed &= testArrowHitTestEndpointDragAndVectorMove();
    allPassed &= testTextHitTestNegativeMoveZOrderAndMosaicExclusion();
    allPassed &= testUpdateAndDeleteCommandsPreserveZOrder();
    allPassed &= testArrowLinePresetsPlainLineHitTestAndUndoRedo();
    allPassed &= testTextFormatFontSizeAndResizableWidthEditing();
    allPassed &= testBrushAnnotationDecimationBoundsHitTestMoveAndUndoRedo();
    allPassed &= testWheelSizingSteppingAccumulatorGuardsAndCoalescing();
    allPassed &= testWidenedAnnotationStyleSettingsPersistence();
    allPassed &= testEraserPartialSplitBrushAndMosaicBrush();
    allPassed &= testEraserWholeObjectRulesAndHoverPreview();
    allPassed &= testEraserFastSweepCapsuleNoTunneling();
    allPassed &= testReplaceAnnotationsCommandUndoRedoAndEraserSettings();
    allPassed &= testOcrRedactionRenderFilter();
    allPassed &= testColorUtilsHsvHexRgbAndRecentCustomColors();
    allPassed &= testColorPickerCopyFormatHelpers();

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All Milestone 3 + V0.8.0 P2 + V0.9.0 P2 Eraser annotation tests passed.\n";
    return EXIT_SUCCESS;
}
