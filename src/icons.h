// Line icons, drawn as anti-aliased strokes at any size.
#pragma once
#include "canvas.h"

enum class Icon : uint8_t {
    Folder, FolderOpen, File, Home, Plus, Search, SortNames, SortTime, ChevronRight, ChevronDown, ChevronLeft, Reveal, Print, Sliders, Moon, Sun, Outline, Format,
    Board, Link, Check, Revert, Pin, Cross, ArrowUp, ArrowDown, Minimize, Maximize, Count
};

void draw_icon(Canvas &canvas, Icon icon, const Rect &area, float size, Color color); // centered in `area`
