#pragma once

#include "core/annotation/AnnotationTypes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace aidiediepaste::core {

// Non-destructive vector scene graph for a capture session.
// Monotonic revision() allows render layer caches to detect changes cleanly.
class AnnotationDocument {
public:
    void addItem(AnnotationItem item);
    [[nodiscard]] std::optional<AnnotationItem> popBack();
    [[nodiscard]] const AnnotationItem* at(std::size_t index) const noexcept;
    bool replaceAt(std::size_t index, AnnotationItem item);
    bool insertAt(std::size_t index, AnnotationItem item);
    [[nodiscard]] std::optional<AnnotationItem> removeAt(std::size_t index);
    void replaceAll(std::vector<AnnotationItem> items);
    void clear() noexcept;

    [[nodiscard]] const std::vector<AnnotationItem>& items() const noexcept { return items_; }
    [[nodiscard]] std::size_t size() const noexcept { return items_.size(); }
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }

private:
    std::vector<AnnotationItem> items_;
    std::uint64_t revision_ = 0;
};

} // namespace aidiediepaste::core
