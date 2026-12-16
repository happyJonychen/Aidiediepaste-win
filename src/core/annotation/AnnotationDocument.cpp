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

void AnnotationDocument::clear() noexcept {
    if (!items_.empty()) {
        items_.clear();
        items_.shrink_to_fit();
        ++revision_;
    }
}

} // namespace aidiediepaste::core
