#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace aidiediepaste::core {

class IAnnotationCommand {
public:
    virtual ~IAnnotationCommand() = default;
    virtual void execute() = 0;
    virtual void undo() = 0;

    // Optional in-place merge for continuous edits (e.g. consecutive wheel thickness ticks
    // on the same selected annotation). Called after `next.execute()`.
    virtual bool tryMergeFrom(const IAnnotationCommand& /*next*/) { return false; }
};

class AddAnnotationCommand final : public IAnnotationCommand {
public:
    AddAnnotationCommand(AnnotationDocument& document, AnnotationItem item);

    void execute() override;
    void undo() override;

private:
    AnnotationDocument& document_;
    AnnotationItem item_;
};

class UpdateAnnotationCommand final : public IAnnotationCommand {
public:
    UpdateAnnotationCommand(AnnotationDocument& document,
                            std::size_t index,
                            AnnotationItem beforeItem,
                            AnnotationItem afterItem,
                            std::uint64_t coalesceKey = 0);

    void execute() override;
    void undo() override;
    bool tryMergeFrom(const IAnnotationCommand& next) override;

private:
    AnnotationDocument& document_;
    std::size_t index_ = 0;
    AnnotationItem beforeItem_;
    AnnotationItem afterItem_;
    std::uint64_t coalesceKey_ = 0;
};

class DeleteAnnotationCommand final : public IAnnotationCommand {
public:
    DeleteAnnotationCommand(AnnotationDocument& document,
                            std::size_t index,
                            AnnotationItem removedItem);

    void execute() override;
    void undo() override;

private:
    AnnotationDocument& document_;
    std::size_t index_ = 0;
    AnnotationItem removedItem_;
};

// Whole-document snapshot command for single-step undo/redo of multi-item vector edits
// (e.g. a complete Smart Eraser drag gesture that splits strokes and/or deletes objects).
class ReplaceAnnotationsCommand final : public IAnnotationCommand {
public:
    ReplaceAnnotationsCommand(AnnotationDocument& document,
                              std::vector<AnnotationItem> beforeItems,
                              std::vector<AnnotationItem> afterItems);

    void execute() override;
    void undo() override;

private:
    AnnotationDocument& document_;
    std::vector<AnnotationItem> beforeItems_;
    std::vector<AnnotationItem> afterItems_;
};

// Command-pattern Undo/Redo stack. Executing a new command truncates any redo branch.
class CommandStack {
public:
    void execute(std::unique_ptr<IAnnotationCommand> command);
    bool undo();
    bool redo();
    void clear() noexcept;

    [[nodiscard]] bool canUndo() const noexcept { return !undoStack_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redoStack_.empty(); }
    [[nodiscard]] std::size_t undoCount() const noexcept { return undoStack_.size(); }
    [[nodiscard]] std::size_t redoCount() const noexcept { return redoStack_.size(); }

private:
    std::vector<std::unique_ptr<IAnnotationCommand>> undoStack_;
    std::vector<std::unique_ptr<IAnnotationCommand>> redoStack_;
};

} // namespace aidiediepaste::core
