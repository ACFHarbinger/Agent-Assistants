#include "screens/atlas/shell/atlas_cast_export.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadialGradient>
#include <QRadioButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>

#include "screens/atlas/tiles/atlas_poster_export.hpp"

namespace rp::dashboard::atlas_shell {

AtlasCastExporter::AtlasCastExporter(QObject* parent) : QObject(parent) {
  qRegisterMetaType<rp::dashboard::atlas_shell::CastExportResult>(
      "rp::dashboard::atlas_shell::CastExportResult");
}

AtlasCastExporter::~AtlasCastExporter() {
  cancel();
  join_worker();
}

void AtlasCastExporter::cancel() { cancel_requested_.store(true); }

void AtlasCastExporter::join_worker() {
  if (worker_.joinable()) {
    worker_.join();
  }
  running_.store(false);
}

void AtlasCastExporter::start_export(std::vector<CharacterSheetExportSnapshot> snaps,
                                     CastExportSpec spec,
                                     std::filesystem::path target_dir,
                                     std::filesystem::path repo_root) {
  cancel();
  join_worker();

  cancel_requested_.store(false);
  running_.store(true);
  const uint64_t gen = ++job_gen_;
  QPointer<AtlasCastExporter> self(this);

  worker_ = std::thread([this, self, gen, snaps = std::move(snaps), spec = std::move(spec),
                         target_dir = std::move(target_dir),
                         repo_root = std::move(repo_root)]() mutable {
    auto emit_progress = [&](int done_steps, int total_steps, int pct, const QString& stage) {
      if (!self || job_gen_.load() != gen) return;
      QMetaObject::invokeMethod(
          self,
          [self, gen, done_steps, total_steps, pct, stage]() {
            if (!self || self->job_gen_.load() != gen) return;
            emit self->progress_changed(done_steps, total_steps, pct, stage);
          },
          Qt::QueuedConnection);
    };
    auto emit_done = [&](CastExportResult res) {
      running_.store(false);
      if (!self || job_gen_.load() != gen) return;
      QMetaObject::invokeMethod(
          self,
          [self, gen, res = std::move(res)]() {
            if (!self || self->job_gen_.load() != gen) return;
            emit self->finished(res);
          },
          Qt::QueuedConnection);
    };

    CastExportResult res;
    res.output_dir = QString::fromStdString(target_dir.string());

    if (snaps.empty()) {
      res.error = QStringLiteral("No characters matched the selected cast filter.");
      emit_done(std::move(res));
      return;
    }

    std::string dir_err;
    if (!validate_cast_export_dir(target_dir, repo_root, &dir_err)) {
      res.error = QString::fromStdString(dir_err);
      emit_done(std::move(res));
      return;
    }

    std::error_code ec;
    std::filesystem::create_directories(target_dir, ec);
    if (ec) {
      res.error = QStringLiteral("Could not create export folder %1: %2")
                      .arg(res.output_dir, QString::fromStdString(ec.message()));
      emit_done(std::move(res));
      return;
    }

    spec.scale = std::clamp(spec.scale, 1, 2);
    const int n = static_cast<int>(snaps.size());
    const int total_steps = n + 1;  // N character sheets + 1 contact sheet

    for (int i = 0; i < n; ++i) {
      if (cancel_requested_.load() || job_gen_.load() != gen) {
        res.cancelled = true;
        res.error = QStringLiteral("Cast export cancelled after %1/%2 sheets.").arg(i).arg(n);
        emit_done(std::move(res));
        return;
      }

      const auto& snap = snaps[static_cast<std::size_t>(i)];
      const QString display_name = QString::fromStdString(
          snap.data.name.empty() ? snap.data.id : snap.data.name);
      const int pct_start = static_cast<int>((100.0 * static_cast<double>(i)) / total_steps);
      emit_progress(i, total_steps, pct_start,
                    QStringLiteral("Rendering sheet %1/%2: %3…").arg(i + 1).arg(n).arg(display_name));

      CharacterSheetSpec char_spec;
      char_spec.scale = spec.scale;
      char_spec.safe_share = spec.safe_share || snap.safe_share;
      char_spec.show_mechanics = spec.show_mechanics;
      char_spec.date_iso = spec.date_iso;

      QString err;
      const QImage card =
          render_character_sheet_image(snap, char_spec, &err, {}, &cancel_requested_);
      if (cancel_requested_.load() || job_gen_.load() != gen) {
        res.cancelled = true;
        res.error = QStringLiteral("Cast export cancelled.");
        emit_done(std::move(res));
        return;
      }
      if (card.isNull()) {
        res.error = err.isEmpty()
                        ? QStringLiteral("Failed to render character sheet for %1.").arg(display_name)
                        : err;
        emit_done(std::move(res));
        return;
      }

      const std::filesystem::path card_path =
          target_dir / cast_member_sheet_filename(snap.data.id, char_spec.scale, char_spec.safe_share);
      if (!rp::dashboard::atlas_tiles::save_poster_png(card, card_path, repo_root, &err)) {
        res.error = err.isEmpty() ? QStringLiteral("Failed to write PNG for %1.").arg(display_name)
                                  : err;
        emit_done(std::move(res));
        return;
      }
      res.sheet_paths.push_back(QString::fromStdString(card_path.string()));
    }

    if (cancel_requested_.load() || job_gen_.load() != gen) {
      res.cancelled = true;
      res.error = QStringLiteral("Cast export cancelled before contact sheet.");
      emit_done(std::move(res));
      return;
    }

    const int pct_contact = static_cast<int>((100.0 * static_cast<double>(n)) / total_steps);
    emit_progress(n, total_steps, pct_contact, QStringLiteral("Rendering contact sheet…"));

    QString cs_err;
    const QImage contact =
        render_contact_sheet_image(snaps, spec, &cs_err, {}, &cancel_requested_);
    if (cancel_requested_.load() || job_gen_.load() != gen) {
      res.cancelled = true;
      res.error = QStringLiteral("Cast export cancelled.");
      emit_done(std::move(res));
      return;
    }
    if (contact.isNull()) {
      res.error = cs_err.isEmpty() ? QStringLiteral("Failed to render contact sheet.") : cs_err;
      emit_done(std::move(res));
      return;
    }

    bool any_safe = spec.safe_share;
    for (const auto& s : snaps) {
      if (s.safe_share) any_safe = true;
    }
    const std::filesystem::path cs_path =
        target_dir / contact_sheet_filename(spec.scale, any_safe);
    if (!rp::dashboard::atlas_tiles::save_poster_png(contact, cs_path, repo_root, &cs_err)) {
      res.error = cs_err.isEmpty() ? QStringLiteral("Failed to save contact sheet PNG.") : cs_err;
      emit_done(std::move(res));
      return;
    }

    res.contact_sheet_path = QString::fromStdString(cs_path.string());
    res.ok = true;
    emit_progress(total_steps, total_steps, 100,
                  QStringLiteral("Exported %1 sheets + contact sheet.").arg(n));
    emit_done(std::move(res));
  });
}

// ===========================================================================
// AtlasCastExportDialog (Velvet modal dialog)
// ===========================================================================

}  // namespace rp::dashboard::atlas_shell
