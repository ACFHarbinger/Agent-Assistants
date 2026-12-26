#pragma once

// ffmpeg for a BackgroundJob: stops the process as soon as the job is cancelled.

#include "ui/frame/background_job.hpp"

#include <QByteArray>
#include <QElapsedTimer>
#include <QProcess>
#include <QStringList>

namespace rp::dashboard::extract {

// True when ffmpeg finished well within `timeout_ms`. `output` receives its standard output.
inline bool run_ffmpeg(const common::BackgroundJob::Handle& job, const QStringList& args,
                       int timeout_ms, QByteArray* output = nullptr) {
    QProcess proc;
    QElapsedTimer timer;
    timer.start();
    proc.start("ffmpeg", args);
    while (!proc.waitForFinished(50) && proc.state() != QProcess::NotRunning) {
        if (!job.cancelled() && timer.elapsed() < timeout_ms) continue;
        proc.kill();
        proc.waitForFinished(1000);
        return false;
    }
    if (proc.error() == QProcess::FailedToStart || proc.exitStatus() != QProcess::NormalExit ||
        proc.exitCode() != 0) return false;
    if (output) *output = proc.readAllStandardOutput();
    return true;
}

}  // namespace rp::dashboard::extract
