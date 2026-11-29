// Force VSync (NVIDIA), the app's side of the helper: where xmb-gpu-profile.exe is, a background read of the driver's
// state (the helper's read-only `status --json`), and the elevated run after the owner confirms. The rules are in
// gpu_vsync.h; the Shell part (the confirmation and the toast) is gpu_vsync_shell.cpp.
#pragma once

#include "gpu_vsync.h"

#include <QString>

namespace xmb::gpuvsync {

// xmb-gpu-profile.exe next to the app, or an empty string when this build does not carry it.
QString helperPath(const QString& appDirectory);

// XMB_GPU_VSYNC=0 turns the whole feature off for a run: nothing is spawned and the row reads Not available.
bool disabledByEnvironment();

// Starts a background read of the driver state unless one ran a moment ago (force: whatever it was). Never blocks, never
// writes. The answer lands in snapshot().
void refreshAsync(const QString& appDirectory, bool force = false);

struct Snapshot {
    bool known = false;   // false until the first read has finished
    Status status;
};
Snapshot snapshot();

// The row's value text: the state's label, "Checking..." before the first answer.
QString rowValue();

struct ElevatedResult {
    enum class Kind { Done, Declined, NotStarted } kind = Kind::NotStarted;
    int exitCode = 0;   // the helper's own exit code (Done)
    QString why;        // NotStarted and Declined
};
// Runs the helper with `set-vsync on|default` elevated (the Windows administrator prompt) and waits for it to finish. It
// blocks, so call it from a worker thread. Only the helper is elevated; this process stays as it is.
ElevatedResult runElevated(const QString& appDirectory, Target target);

}  // namespace xmb::gpuvsync
