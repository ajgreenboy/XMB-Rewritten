#pragma once
// Linux launch targets for Add a Game (issue #10): a freedesktop .desktop file and an AppImage.
//
// A .desktop file is not a program QProcess can start, so its [Desktop Entry] Exec= line is read and split by the
// Desktop Entry Specification's quoting rules, with its field codes (%f, %u, %F, ...) dropped, and the result is
// started instead. An AppImage is started as itself, after its owner-execute bit is set when a download left it off.
// The parsing is plain text work and is the same on every platform, so it is tested on Windows too.
#include <QString>
#include <QStringList>

namespace xmb::desktopentry {

struct Entry {
    QString name;               // Name= (unlocalised), the default row title
    QString program;            // first word of Exec=
    QStringList arguments;      // the rest of Exec=, field codes removed
    QString workingDirectory;   // Path=
    QString error;              // set when the file cannot be launched; the other fields are then empty
};

// Parses the text of a .desktop file.
Entry parse(const QString& text);

// Splits an Exec= value (already unescaped as a string value) into words and drops field codes.
// Returns false on an unterminated quote.
bool splitExec(const QString& exec,QStringList& words);

struct Target {
    QString program;
    QStringList arguments;
    QString workingDirectory;
    QString error;              // a reason to show instead of starting anything
};

// What startTracked should run for program+arguments: a .desktop file becomes its Exec= command (the caller's
// arguments follow the file's own), an AppImage is made executable, anything else passes through unchanged.
Target resolve(const QString& program,const QStringList& arguments,const QString& workingDirectory);

bool isDesktopFile(const QString& path);
bool isAppImage(const QString& path);

} // namespace xmb::desktopentry
