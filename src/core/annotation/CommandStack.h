#pragma once

#include "core/annotation/AnnotationDocument.h"
#include "core/annotation/AnnotationTypes.h"

#include <cstddef>
#include <memory>
#include <vector>

namespace aidiediepaste::core {

class IAnnotationCommand {
public:
    virtual ~IAnnotationCommand() = default;
    virtual void execute() = 0;
    virtual void undo() = 0;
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
                            AnnotationItem afterItem);

    void execute() override;
    void undo() override;

private:
    AnnotationDocument& document_;
    std::size_t index_ = 0;
    AnnotationItem beforeItem_;
    AnnotationItem afterItem_;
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
