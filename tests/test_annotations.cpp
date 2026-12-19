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

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All Milestone 3 annotation tests passed.\n";
    return EXIT_SUCCESS;
}
