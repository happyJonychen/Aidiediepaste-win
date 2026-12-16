#include "core/annotation/AnnotationDocument.h"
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

        settings.setAnnotationColor(QStringLiteral("#22C55E"));
        settings.setAnnotationStrokeWidth(7);
        settings.setAnnotationFontSize(34);
        settings.setAnnotationMosaicBlockSize(18);
        settings.setAnnotationMosaicBrushWidth(44);
        settings.setAnnotationMosaicShape(QStringLiteral("rect"));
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
    }

    std::error_code ec;
    fs::remove_all(tempRoot, ec);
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

    if (!allPassed) {
        return EXIT_FAILURE;
    }

    std::cout << "All Milestone 3 annotation tests passed.\n";
    return EXIT_SUCCESS;
}
