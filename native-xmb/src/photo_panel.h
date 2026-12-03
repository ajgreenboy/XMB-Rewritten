// The photo viewer's control panels, as photoviewer_plugin.rco lays them out (audit/PLAYER-PANELS-SPEC.md 2.1/2.2):
// control_panel_page / view_controlpanel_group (19 buttons in three rows) and controlpanel_slideshow_page /
// slideshow_controlpanel_group (8 buttons, one row). Pure logic, no Qt: the view draws it and acts on it.
//
// Provenance: every cell, icon and label key is TRACED from the container's object tree (work/pv-tree-fields.txt).
// What each button does in this build is the button's own name; a button this build cannot honour carries a
// reason and is drawn dimmed, as the video panel's are.
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>

namespace photopanel {

enum class Command {
    Unavailable, DisplayMode, SetAsWallpaper, Display, ZoomIn, ZoomOut, RotateLeft, RotateRight,
    Up, Down, Left, Right, Previous, Next, Slideshow,
    // slideshow panel
    SlideshowStyle, SlideshowSpeed, Play, Pause, Stop, Repeat
};

struct Button {
    int x, y;              // RCO grid cell; +y is up
    const char* icon;      // tex_cp_* in photoviewer_plugin (the _shadow and _focus variants share the name)
    const char* label;     // photoviewer_plugin text key
    Command command;
    const char* reason;    // why this build cannot honour it (null: it can)
};

constexpr std::size_t kViewCount = 19;
constexpr int kViewSlideshow = 18;   // the slot the panel opens on: the console's Slideshow button

inline constexpr std::array<Button, kViewCount> kView{{
    {-7, 2, "tex_cp_viewmode", "msg_displaymode", Command::DisplayMode, nullptr},
    {-5, 2, "tex_cp_effect_change", "msg_effect_change", Command::Unavailable, "Photo effects are not implemented by this viewer."},
    {-3, 2, "tex_cp_trimming", "msg_trimming", Command::Unavailable, "This viewer does not edit or crop files."},
    {-1, 2, "tex_cp_playlist", "msg_add_to_playlist", Command::Unavailable, "Add photos to a playlist from the Photo column's options."},
    {1, 2, "tex_cp_print", "msg_print", Command::Unavailable, "Printing is not supported."},
    {3, 2, "tex_cp_wpaper", "msg_set_as_wallpaper", Command::SetAsWallpaper, nullptr},
    {5, 2, "tex_cp_delete", "msg_del", Command::Unavailable, "Delete photos from the Photo column's options."},
    {7, 2, "tex_cp_showinfo", "msg_display_display_with_icon", Command::Display, nullptr},
    {-7, 0, "tex_cp_zoom_in", "msg_zoom_in", Command::ZoomIn, nullptr},
    {-5, 0, "tex_cp_zoom_out", "msg_zoom_out", Command::ZoomOut, nullptr},
    {-3, 0, "tex_cp_rotate_left", "msg_rotate_left_with_icon", Command::RotateLeft, nullptr},
    {-1, 0, "tex_cp_rotate_right", "msg_rotate_right_with_icon", Command::RotateRight, nullptr},
    {1, 0, "tex_cp_cursor_up", "msg_up", Command::Up, nullptr},
    {3, 0, "tex_cp_cursor_down", "msg_down", Command::Down, nullptr},
    {5, 0, "tex_cp_cursor_left", "msg_left", Command::Left, nullptr},
    {7, 0, "tex_cp_cursor_right", "msg_right", Command::Right, nullptr},
    {-1, -1, "tex_cp_prev", "msg_prev_with_icon", Command::Previous, nullptr},
    {0, -1, "tex_cp_next", "msg_next_with_icon", Command::Next, nullptr},
    {1, -1, "tex_cp_play", "msg_slideshow_with_icon", Command::Slideshow, nullptr},
}};

constexpr std::size_t kSlideshowCount = 8;
constexpr int kSlideshowPause = 5;   // the slot the slideshow panel opens on
constexpr int kSlideshowRepeat = 7;

// slideshow_controlpanel_group in object order. The container places the eight on one row; its cells are not
// spelled out beyond the order, so the x cells (-7..+7 in steps of 2) are a FIT on the view panel's pitch.
inline constexpr std::array<Button, kSlideshowCount> kSlideshow{{
    {-7, 0, "tex_cp_slideshowoption", "msg_slideshow_change", Command::Unavailable, "Only the Slide style is implemented."},
    {-5, 0, "tex_cp_slide_speed", "msg_slide_speed", Command::SlideshowSpeed, nullptr},
    {-3, 0, "tex_cp_prev", "msg_prev_with_icon", Command::Previous, nullptr},
    {-1, 0, "tex_cp_next", "msg_next_with_icon", Command::Next, nullptr},
    {1, 0, "tex_cp_play", "msg_play_with_icon", Command::Play, nullptr},
    {3, 0, "tex_cp_pause", "msg_pause_with_icon", Command::Pause, nullptr},
    {5, 0, "tex_cp_stop", "msg_stop", Command::Stop, nullptr},
    {7, 0, "tex_cp_repeat", "msg_repeat", Command::Repeat, nullptr},
}};

// The same geometric walk as the video panel: horizontal moves stay on the row and take the nearest cell that way,
// vertical moves take the nearest row and the cell closest in x within it. +dy is up. Returns `current` when
// nothing lies that way.
template <std::size_t N>
int moveFocus(const std::array<Button, N>& buttons, int current, int dx, int dy) {
    const Button& from = buttons[std::size_t(std::clamp(current, 0, int(N) - 1))];
    int best = -1, score = 10000;
    for(int i = 0; i < int(N); ++i) {
        const Button& c = buttons[std::size_t(i)];
        const int x = c.x - from.x, y = c.y - from.y;
        if(dx && (y != 0 || x * dx <= 0)) continue;
        if(dy && y * dy <= 0) continue;
        const int distance = dx ? std::abs(x) : std::abs(y) * 20 + std::abs(x);
        if(distance < score) { score = distance; best = i; }
    }
    return best >= 0 ? best : current;
}

// Slideshow Speed: msg_fast / msg_normal / msg_slow, as photoviewer_plugin names the three speeds. The interval each
// stands for is a FIT (the container carries the words, not the timing).
enum class Speed { Normal, Fast, Slow };
inline Speed nextSpeed(Speed s) { return s == Speed::Normal ? Speed::Fast : s == Speed::Fast ? Speed::Slow : Speed::Normal; }
inline const char* speedKey(Speed s) { return s == Speed::Fast ? "msg_fast" : s == Speed::Slow ? "msg_slow" : "msg_normal"; }
inline int speedIntervalMs(Speed s) { return s == Speed::Fast ? 3000 : s == Speed::Slow ? 10000 : 5000; }

} // namespace photopanel
