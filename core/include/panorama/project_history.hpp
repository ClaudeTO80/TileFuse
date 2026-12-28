#pragma once
#include "panorama/types.hpp"
#include <cstddef>
#include <utility>
#include <vector>

namespace pf {

// Snapshot-based history: intentionally independent from UI and rendering.
class ProjectHistory {
public:
    explicit ProjectHistory(std::size_t capacity = 100) : capacity_(capacity ? capacity : 1) {}

    void reset(const PanoramaProject& project) {
        undo_.clear(); redo_.clear(); current_ = project; initialized_ = true;
    }
    bool initialized() const noexcept { return initialized_; }
    const PanoramaProject& current() const noexcept { return current_; }
    bool canUndo() const noexcept { return !undo_.empty(); }
    bool canRedo() const noexcept { return !redo_.empty(); }

    void commit(const PanoramaProject& project) {
        if (!initialized_) { reset(project); return; }
        if (equivalent(current_, project)) return;
        undo_.push_back(current_);
        if (undo_.size() > capacity_) undo_.erase(undo_.begin());
        current_ = project;
        redo_.clear();
    }
    bool undo() {
        if (!canUndo()) return false;
        redo_.push_back(current_);
        current_ = std::move(undo_.back()); undo_.pop_back();
        return true;
    }
    bool redo() {
        if (!canRedo()) return false;
        undo_.push_back(current_);
        if (undo_.size() > capacity_) undo_.erase(undo_.begin());
        current_ = std::move(redo_.back()); redo_.pop_back();
        return true;
    }
private:
    static bool equivalent(const PanoramaProject& a, const PanoramaProject& b) {
        // History commits are explicit user actions; address equality is not useful.
        // Avoid suppressing valid edits based on an incomplete comparison.
        return a.id == b.id && a.schemaVersion == b.schemaVersion &&
               a.layout == b.layout && a.images.size() == b.images.size() &&
               a.finalCrop.x == b.finalCrop.x && a.finalCrop.y == b.finalCrop.y &&
               a.finalCrop.width == b.finalCrop.width && a.finalCrop.height == b.finalCrop.height &&
               a.autoCrop == b.autoCrop && a.preferredProjection == b.preferredProjection &&
               [&] { for (std::size_t i=0;i<a.images.size();++i) {
                   const auto& x=a.images[i]; const auto& y=b.images[i];
                   if (x.id!=y.id || x.sourceUri!=y.sourceUri || x.sourceSize.width!=y.sourceSize.width ||
                       x.sourceSize.height!=y.sourceSize.height || x.transform.offsetX!=y.transform.offsetX ||
                       x.transform.offsetY!=y.transform.offsetY || x.transform.scaleX!=y.transform.scaleX ||
                       x.transform.scaleY!=y.transform.scaleY || x.transform.rotationDegrees!=y.transform.rotationDegrees ||
                       x.crop.left!=y.crop.left || x.crop.top!=y.crop.top || x.crop.right!=y.crop.right ||
                       x.crop.bottom!=y.crop.bottom || x.zOrder!=y.zOrder || x.opacity!=y.opacity || x.visible!=y.visible)
                       return false;
                   if (x.transform.registration.v != y.transform.registration.v) return false;
               } return true; }();
    }
    std::size_t capacity_;
    bool initialized_{false};
    PanoramaProject current_{};
    std::vector<PanoramaProject> undo_, redo_;
};

} // namespace pf
