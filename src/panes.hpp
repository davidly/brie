#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace brie {
enum class PaneDirection { Up, Down, Left, Right };
struct PaneRect { int left = 0, top = 0, width = 0, height = 0; };
// A binary split tree preserves nested left/right and above/below layouts across
// terminal resizes. Leaf IDs correspond to the editor's view vector.
class PaneLayout {
    struct Node {
        size_t id;
        bool columns = false;
        std::unique_ptr<Node> first, second;
        explicit Node(size_t value) : id(value) {}
        bool leaf() const { return !first; }
    };
    std::unique_ptr<Node> root_ = std::make_unique<Node>(0);
    size_t count_ = 1;
    static Node* find(Node* n, size_t id) {
        if (n->leaf()) return n->id == id ? n : nullptr;
        if (auto result = find(n->first.get(), id)) return result;
        return find(n->second.get(), id);
    }
    static void place(const Node& node, PaneRect rect, std::vector<PaneRect>& out) {
        if (node.leaf()) { out[node.id] = rect; return; }
        auto first = rect, second = rect;
        if (node.columns) {
            first.width = rect.width / 2;
            second.left += first.width; second.width -= first.width;
        } else {
            first.height = rect.height / 2;
            second.top += first.height; second.height -= first.height;
        }
        place(*node.first, first, out); place(*node.second, second, out);
    }
    static size_t first_leaf(const Node& node) { return node.leaf() ? node.id : first_leaf(*node.first); }
    static std::optional<size_t> remove(std::unique_ptr<Node>& node, size_t id) {
        if (node->leaf()) return {};
        bool first = node->first->leaf() && node->first->id == id;
        bool second = node->second->leaf() && node->second->id == id;
        if (first || second) {
            auto survivor = std::move(first ? node->second : node->first);
            auto focus = first_leaf(*survivor);
            node = std::move(survivor);
            return focus;
        }
        if (auto result = remove(node->first, id)) return result;
        return remove(node->second, id);
    }
    static void renumber(Node& node, size_t removed) {
        if (node.leaf()) { if (node.id > removed) --node.id; }
        else { renumber(*node.first, removed); renumber(*node.second, removed); }
    }
public:
    static constexpr int min_width = 16, min_height = 4;
    size_t count() const { return count_; }
    std::vector<PaneRect> rectangles(int width, int height) const {
        std::vector<PaneRect> result(count_);
        place(*root_, {0, 0, std::max(0, width), std::max(0, height)}, result);
        return result;
    }
    bool split(size_t id, PaneDirection direction, int width, int height) {
        if (id >= count_) return false;
        auto rect = rectangles(width, height)[id];
        bool columns = direction == PaneDirection::Left || direction == PaneDirection::Right;
        if (rect.width < min_width * (columns ? 2 : 1) || rect.height < min_height * (columns ? 1 : 2)) return false;
        auto old = std::make_unique<Node>(id), added = std::make_unique<Node>(count_);
        auto leaf = find(root_.get(), id);
        bool before = direction == PaneDirection::Left || direction == PaneDirection::Up;
        leaf->columns = columns;
        leaf->first = before ? std::move(added) : std::move(old);
        leaf->second = before ? std::move(old) : std::move(added);
        ++count_;
        return true;
    }
    size_t close(size_t id) {
        if (count_ == 1) return 0;
        auto focus = remove(root_, id);
        if (!focus) return id;
        --count_; renumber(*root_, id);
        return *focus > id ? *focus - 1 : *focus;
    }
    size_t neighbor(size_t id, PaneDirection direction, int width, int height, std::optional<int> focus = {}, bool wrap = true) const {
        if (count_ < 2 || id >= count_) return id;
        auto rects = rectangles(width, height);
        auto from = rects[id];
        bool columns = direction == PaneDirection::Left || direction == PaneDirection::Right;
        bool forward = direction == PaneDirection::Right || direction == PaneDirection::Down;
        auto axis = [&](PaneRect r) { return columns ? r.left : r.top; };
        auto extent = [&](PaneRect r) { return columns ? r.width : r.height; };
        auto cross = [&](PaneRect r) { return columns ? r.top : r.left; };
        auto breadth = [&](PaneRect r) { return columns ? r.height : r.width; };
        int point = focus.value_or(cross(from) + breadth(from) / 2);
        auto choose = [&](bool wrap) -> std::optional<size_t> {
            std::optional<size_t> best;
            int best_gap = std::numeric_limits<int>::max(), best_overlap = -1;
            int best_alignment = std::numeric_limits<int>::max();
            int64_t best_center = std::numeric_limits<int64_t>::max();
            for (size_t i = 0; i < count_; ++i) {
                if (i == id) continue;
                auto candidate = rects[i];
                int overlap = std::min(cross(from) + breadth(from), cross(candidate) + breadth(candidate)) - std::max(cross(from), cross(candidate));
                if (overlap <= 0) continue;
                int gap = forward ? axis(candidate) - axis(from) - extent(from) : axis(from) - axis(candidate) - extent(candidate);
                if (wrap) {
                    if (forward ? axis(candidate) >= axis(from) : axis(candidate) <= axis(from)) continue;
                    gap = forward ? axis(candidate) : -(axis(candidate) + extent(candidate));
                } else if (gap < 0) continue;
                int alignment = point < cross(candidate) ? cross(candidate) - point : point >= cross(candidate) + breadth(candidate) ? point - cross(candidate) - breadth(candidate) + 1 : 0;
                int64_t distance = int64_t(point) * 2 - int64_t(cross(candidate)) * 2 - breadth(candidate);
                if (distance < 0) distance = -distance;
                if (!best || gap < best_gap || (gap == best_gap && (alignment < best_alignment || (alignment == best_alignment && (distance < best_center || (distance == best_center && overlap > best_overlap)))))) {
                    best = i; best_gap = gap; best_alignment = alignment; best_overlap = overlap; best_center = distance;
                }
            }
            return best;
        };
        if (auto result = choose(false)) return *result;
        if (!wrap) return id;
        if (auto result = choose(true)) return *result;
        // Retain the old previous/next behavior along an axis with no neighbors
        // (for example Left/Right when every pane is stacked vertically).
        return (id + (forward ? 1 : count_ - 1)) % count_;
    }
};
} // namespace brie
