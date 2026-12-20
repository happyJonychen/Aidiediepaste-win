#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationEditing.h"
#include "core/annotation/AnnotationTypes.h"
#include "core/annotation/CommandStack.h"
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

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All Milestone 3 annotation tests passed.\n";
    return EXIT_SUCCESS;
}
