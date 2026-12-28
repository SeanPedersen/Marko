// Shapes on a 24x24 grid. "x,y x,y ..." is a stroke through those points, "o x,y r,0" a circle, ';' separates shapes.
#include "icons.h"

#include <array>
#include <charconv>
#include <cmath>
#include <string_view>

namespace {

constexpr float kGrid = 24, kStroke = 2;

constexpr std::array<std::string_view, (size_t)Icon::Count> kShapes = {
    "2,5 3,3 9,3 11,6 21,6 22,7 22,20 21,21 3,21 2,20 2,5",
    "2,19 2,4 3,3 9,3 11,6 20,6 21,7 21,11;2,20 6,11 23,11 19,21 3,21 2,20",
    "14,2 5,2 4,3 4,21 5,22 19,22 20,21 20,8 14,2 14,8 20,8",
    "3,10 12,2 21,10 21,21 20,22 4,22 3,21 3,10;9,22 9,13 15,13 15,22",
    "12,5 12,19;5,12 19,12",
    "o 11,11 8,0;17,17 21,21",
    "1,18 6,5 11,18;3,13 9,13;18,5 18,19;14,15 18,19 22,15",
    "o 7,13 6,0;7,9 7,13 9,15;19,19 19,5;15,9 19,5 23,9",
    "9,18 15,12 9,6",
    "6,9 12,15 18,9",
    "15,18 9,12 15,6",
    "2,5 3,3 9,3 11,6 21,6 22,7 22,20 21,21 3,21 2,20 2,5;12,17 17,12;13,12 17,12 17,16",
    "6,9 6,2 18,2 18,9;6,18 4,18 2,16 2,11 4,9 20,9 22,11 22,16 20,18 18,18;6,14 18,14 18,22 6,22 6,14",
    "2,6 12,6;18,6 22,6;o 15,6 3,0;2,18 6,18;12,18 22,18;o 9,18 3,0",
    "21,13 20,16 17,20 12,21 7,19 4,16 3,12 4,8 7,4 11,3 9,6 9,10 11,13 14,15 18,15 21,13",
    "o 12,12 4,0;12,2 12,4;12,20 12,22;2,12 4,12;20,12 22,12;5,5 6,6;18,18 19,19;5,19 6,18;18,6 19,5",
    "3,5 21,5;3,12 15,12;3,19 18,19",
    "2,19 8,5 14,19;4,14 12,14;o 19,16 3,0;22,12 22,19",
    "3,4 9,4 9,20 3,20 3,4;9,4 15,4 15,14 9,14;15,4 21,4 21,17 15,17 15,14",
    "9,15 15,9;11,7 14,4 17,3 20,4 21,7 20,10 17,13;13,17 10,20 7,21 4,20 3,17 4,14 7,11",
    "20,6 9,17 4,12",
    "3,5 3,11 9,11;3,11 7,7 12,6 17,8 20,12 20,17 18,20",
    "12,16 12,22;5,16 19,16 15,11 15,4 17,2 7,2 9,4 9,11 5,16",
    "5,5 19,19;19,5 5,19",
    "12,19 12,5;5,12 12,5 19,12",
    "12,5 12,19;5,12 12,19 19,12",
    "4,12 20,12",
    "4,4 20,4 20,20 4,20 4,4",
};

struct Point { float x = 0, y = 0; };

Point take_point(std::string_view &shape) {
    Point p;
    for (float *value : {&p.x, &p.y}) {
        int number = 0;
        const auto end = std::from_chars(shape.data(), shape.data() + shape.size(), number).ptr;
        shape.remove_prefix((size_t)(end - shape.data()));
        if (!shape.empty()) shape.remove_prefix(1); // ',' or ' '
        *value = (float)number;
    }
    return p;
}

} // namespace

void draw_icon(Canvas &canvas, Icon icon, const Rect &area, float size, Color color) {
    const float unit = size / kGrid, left = area.x + (area.w - size) / 2, top = area.y + (area.h - size) / 2, stroke = kStroke * unit;
    const auto place = [&](Point p) { return Point{left + p.x * unit, top + p.y * unit}; };
    for (std::string_view shapes = kShapes[(size_t)icon]; !shapes.empty();) {
        std::string_view shape = shapes.substr(0, shapes.find(';'));
        shapes.remove_prefix(std::min(shape.size() + 1, shapes.size()));
        if (shape.starts_with('o')) {
            shape.remove_prefix(2);
            const Point center = place(take_point(shape));
            canvas.ring(center.x, center.y, take_point(shape).x * unit, stroke, color);
            continue;
        }
        for (Point from = place(take_point(shape)); !shape.empty();) {
            const Point to = place(take_point(shape));
            canvas.line(from.x, from.y, to.x, to.y, stroke, color);
            from = to;
        }
    }
}
