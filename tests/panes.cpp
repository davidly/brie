#include "../src/panes.hpp"
#include <iostream>
#include <random>
#include <stdexcept>
using namespace brie;
void check(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
void rect(PaneRect r, int x, int y, int w, int h) {
    check(r.left == x && r.top == y && r.width == w && r.height == h, "pane rectangle mismatch");
}
void partition(const PaneLayout& layout, int w, int h) {
    std::vector<int> coverage(static_cast<size_t>(w * h));
    for (auto r : layout.rectangles(w, h)) {
        check(r.left >= 0 && r.top >= 0 && r.width >= 0 && r.height >= 0 && r.left + r.width <= w && r.top + r.height <= h, "pane outside terminal");
        for (int y = r.top; y < r.top + r.height; ++y)
            for (int x = r.left; x < r.left + r.width; ++x) ++coverage[static_cast<size_t>(y * w + x)];
    }
    for (auto covered : coverage) check(covered == 1, "panes must cover terminal exactly without overlap");
}
int main() {
    try {
        PaneLayout panes;
        check(panes.split(0, PaneDirection::Right, 100, 29), "right split");
        auto r = panes.rectangles(100, 29); rect(r[0], 0, 0, 50, 29); rect(r[1], 50, 0, 50, 29);
        check(panes.split(1, PaneDirection::Down, 100, 29), "nested down split");
        check(panes.neighbor(0, PaneDirection::Right, 100, 29, 1) == 1, "cursor at top of a tall pane selects upper neighbor");
        check(panes.neighbor(0, PaneDirection::Right, 100, 29, 25) == 2, "cursor at bottom of a tall pane selects lower neighbor");
        check(panes.split(0, PaneDirection::Up, 100, 29), "up split");
        r = panes.rectangles(100, 29);
        rect(r[3], 0, 0, 50, 14); rect(r[0], 0, 14, 50, 15);
        rect(r[1], 50, 0, 50, 14); rect(r[2], 50, 14, 50, 15);
        check(panes.neighbor(0, PaneDirection::Right, 100, 29) == 2, "right chooses aligned bottom neighbor");
        check(panes.neighbor(0, PaneDirection::Up, 100, 29) == 3, "up chooses aligned top neighbor");
        check(panes.neighbor(3, PaneDirection::Right, 100, 29) == 1, "top row right neighbor");
        check(panes.neighbor(2, PaneDirection::Right, 100, 29) == 0, "wrap horizontally to opposite edge");
        check(panes.neighbor(2, PaneDirection::Right, 100, 29, {}, false) == 2, "directional close must not wrap");
        check(panes.neighbor(2, PaneDirection::Left, 100, 29, {}, false) == 0, "directional close finds aligned neighbor");
        check(panes.neighbor(1, PaneDirection::Up, 100, 29) == 2, "wrap vertically to opposite edge");
        check(panes.close(2) == 1, "close focuses surviving sibling");
        r = panes.rectangles(100, 29); rect(r[1], 50, 0, 50, 29); rect(r[0], 0, 14, 50, 15); rect(r[2], 0, 0, 50, 14);
        for (auto size : {std::pair<int,int>{137, 48}, {80, 23}, {3, 2}, {0, 0}}) partition(panes, size.first, size.second);
        check(panes.close(2) == 0, "close nested top pane");
        r = panes.rectangles(100, 29); rect(r[0], 0, 0, 50, 29);
        check(panes.close(0) == 0 && panes.count() == 1, "renumber after closing first view");
        rect(panes.rectangles(100, 29)[0], 0, 0, 100, 29);
        check(panes.split(0, PaneDirection::Left, 80, 23), "left split");
        r = panes.rectangles(80, 23); rect(r[1], 0, 0, 40, 23); rect(r[0], 40, 0, 40, 23);
        check(panes.neighbor(0, PaneDirection::Left, 80, 23) == 1, "left chooses physically left pane despite view order");
        PaneLayout tiny;
        check(!tiny.split(0, PaneDirection::Right, 31, 23) && tiny.count() == 1, "reject too-narrow split without changing layout");
        check(!tiny.split(0, PaneDirection::Down, 80, 7) && tiny.count() == 1, "reject too-short split");
        check(tiny.split(0, PaneDirection::Down, 80, 23), "vertical stack");
        check(tiny.neighbor(0, PaneDirection::Left, 80, 23) == 1, "legacy cross-axis switching fallback");
        check(tiny.neighbor(0, PaneDirection::Left, 80, 23, {}, false) == 0, "directional close must not use cross-axis fallback");
        std::mt19937 random(1234);
        PaneLayout mixed;
        for (int step = 0; step < 300; ++step) {
            size_t id = random() % mixed.count();
            if (random() % 3) mixed.split(id, static_cast<PaneDirection>(random() % 4), 220, 80);
            else if (mixed.count() > 1) check(mixed.close(id) < mixed.count(), "close must return a live renumbered pane");
            partition(mixed, 220, 80); partition(mixed, 37, 9);
            for (int d = 0; d < 4; ++d) check(mixed.neighbor(0, static_cast<PaneDirection>(d), 220, 80) < mixed.count(), "spatial focus must return a live pane");
        }
        std::cout << "Directional pane layout checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
