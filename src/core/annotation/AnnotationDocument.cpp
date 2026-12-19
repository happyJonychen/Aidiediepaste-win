#include "core/annotation/AnnotationDocument.h"

namespace aidiediepaste::core {

void AnnotationDocument::addItem(AnnotationItem item) {
    items_.push_back(std::move(item));
    ++revision_;
}

std::optional<AnnotationItem> AnnotationDocument::popBack() {
    if (items_.empty()) {
        return std::nullopt;
    }
    AnnotationItem removed = std::move(items_.back());
    items_.pop_back();
    ++revision_;
    return removed;
}

const AnnotationItem* AnnotationDocument::at(std::size_t index) const noexcept {
    if (index >= items_.size()) {
        return nullptr;
    }
    return &items_[index];
}

bool AnnotationDocument::replaceAt(std::size_t index, AnnotationItem item) {
    if (index >= items_.size()) {
        return false;
    }
    items_[index] = std::move(item);
    ++revision_;
    return true;
}

bool AnnotationDocument::insertAt(std::size_t index, AnnotationItem item) {
    if (index > items_.size()) {
        return false;
    }
    items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(index), std::move(item));
    ++revision_;
    return true;
}

std::optional<AnnotationItem> AnnotationDocument::removeAt(std::size_t index) {
    if (index >= items_.size()) {
        return std::nullopt;
    }
    AnnotationItem removed = std::move(items_[index]);
    items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(index));
    ++revision_;
    return removed;
}

void AnnotationDocument::replaceAll(std::vector<AnnotationItem> items) {
    items_ = std::move(items);
    ++revision_;
}

void AnnotationDocument::clear() noexcept {
    if (!items_.empty()) {
        items_.clear();
        items_.shrink_to_fit();
        ++revision_;
    }
}

} // namespace aidiediepaste::core
