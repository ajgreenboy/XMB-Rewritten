#pragma once
// The firmware icons the Jellyfin pages use for rows the server has no picture for (audit/JELLYFIN-ICON.md). Every one
// is a PS3 4.93 texture, so these rows look like the rest of the XMB instead of drawn line glyphs, and a theme that
// replaces the texture restyles them the way it restyles every other folder. Folder rows (the server's home lists,
// libraries, Latest, More) are the plain folder, as the Video and Music columns' own folders are; playlists keep the
// playlist icon; Search and Sign Out are the firmware's Search and Quit icons. Posters and album covers still replace
// the icon when the server sends one.
#include "shell.h"

namespace xmb::jellyfinicons {

struct Icon { const char* container; const char* texture; };

inline constexpr Icon folder{"explore_plugin_full","item_tex_plain_folder"};
inline constexpr Icon playlists{"explore_category_music","tex_playlist"};
inline constexpr Icon search{"explore_category_network","tex_kensaku"};
inline constexpr Icon signOut{"explore_category_video","tex_quit"};

inline Icon library(const QString& collectionType) {
    return collectionType==QLatin1String("playlists")?playlists:folder;
}

inline Entry withIcon(Entry e,Icon icon) {
    e.container=QString::fromLatin1(icon.container);e.texture=QString::fromLatin1(icon.texture);
    e.artwork={};e.iconSized=false;
    return e;
}

} // namespace xmb::jellyfinicons
