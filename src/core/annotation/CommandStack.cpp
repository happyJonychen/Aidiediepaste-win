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

UpdateAnnotationCommand::UpdateAnnotationCommand(AnnotationDocument& document,
                                                 std::size_t index,
                                                 AnnotationItem beforeItem,
                                                 AnnotationItem afterItem,
                                                 std::uint64_t coalesceKey)
    : document_(document),
      index_(index),
      beforeItem_(std::move(beforeItem)),
      afterItem_(std::move(afterItem)),
      coalesceKey_(coalesceKey) {}

void UpdateAnnotationCommand::execute() {
    (void)document_.replaceAt(index_, afterItem_);
}

void UpdateAnnotationCommand::undo() {
    (void)document_.replaceAt(index_, beforeItem_);
}

bool UpdateAnnotationCommand::tryMergeFrom(const IAnnotationCommand& next) {
    if (coalesceKey_ == 0) {
        return false;
    }
    const auto* other = dynamic_cast<const UpdateAnnotationCommand*>(&next);
    if (other == nullptr || other->coalesceKey_ != coalesceKey_ || other->index_ != index_ ||
        &other->document_ != &document_) {
        return false;
    }
    afterItem_ = other->afterItem_;
    return true;
}

DeleteAnnotationCommand::DeleteAnnotationCommand(AnnotationDocument& document,
                                                 std::size_t index,
                                                 AnnotationItem removedItem)
    : document_(document),
      index_(index),
      removedItem_(std::move(removedItem)) {}

void DeleteAnnotationCommand::execute() {
    (void)document_.removeAt(index_);
}

void DeleteAnnotationCommand::undo() {
    (void)document_.insertAt(index_, removedItem_);
}

ReplaceAnnotationsCommand::ReplaceAnnotationsCommand(AnnotationDocument& document,
                                                     std::vector<AnnotationItem> beforeItems,
                                                     std::vector<AnnotationItem> afterItems)
    : document_(document),
      beforeItems_(std::move(beforeItems)),
      afterItems_(std::move(afterItems)) {}

void ReplaceAnnotationsCommand::execute() {
    document_.replaceAll(afterItems_);
}

void ReplaceAnnotationsCommand::undo() {
    document_.replaceAll(beforeItems_);
}

void CommandStack::execute(std::unique_ptr<IAnnotationCommand> command) {
    if (!command) {
        return;
    }
    command->execute();
    redoStack_.clear();
    if (!undoStack_.empty() && undoStack_.back()->tryMergeFrom(*command)) {
        return;
    }
    undoStack_.push_back(std::move(command));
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
