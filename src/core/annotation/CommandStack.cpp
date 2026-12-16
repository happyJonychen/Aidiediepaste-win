#include "core/annotation/CommandStack.h"

namespace aidiediepaste::core {

AddAnnotationCommand::AddAnnotationCommand(AnnotationDocument& document, AnnotationItem item)
    : document_(document),
      item_(std::move(item)) {}

void AddAnnotationCommand::execute() {
    document_.addItem(item_);
}

void AddAnnotationCommand::undo() {
    (void)document_.popBack();
}

void CommandStack::execute(std::unique_ptr<IAnnotationCommand> command) {
    if (!command) {
        return;
    }
    command->execute();
    undoStack_.push_back(std::move(command));
    redoStack_.clear();
}

bool CommandStack::undo() {
    if (undoStack_.empty()) {
        return false;
    }
    auto cmd = std::move(undoStack_.back());
    undoStack_.pop_back();
    cmd->undo();
    redoStack_.push_back(std::move(cmd));
    return true;
}

bool CommandStack::redo() {
    if (redoStack_.empty()) {
        return false;
    }
    auto cmd = std::move(redoStack_.back());
    redoStack_.pop_back();
    cmd->execute();
    undoStack_.push_back(std::move(cmd));
    return true;
}

void CommandStack::clear() noexcept {
    undoStack_.clear();
    undoStack_.shrink_to_fit();
    redoStack_.clear();
    redoStack_.shrink_to_fit();
}

} // namespace aidiediepaste::core
