#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_commit_diff_dialog.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "net/api_client.hpp"
#include "screens/atlas/shell/atlas_changes_model.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

QString compact_btn_style() {
  return QStringLiteral(
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_caption; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; color: @accent; border-color: @accent; }"
      "QPushButton:disabled { color: @disabled_text; border-color: @button_border; }");
}

}  // namespace

AtlasCommitDiffDialog::AtlasCommitDiffDialog(QWidget* parent) : QDialog(parent) {
  setWindowTitle(QStringLiteral("Commit Diff Preview (Read-Only)"));
  setMinimumSize(820, 560);
  resize(980, 680);
  atlas::set_style(this,
      "QDialog { background: @surface_alt; color: @text; }"
      "QScrollArea { background: transparent; border: none; }");
  build_ui();
}

void AtlasCommitDiffDialog::set_api_client(rp::dashboard::ApiClient* api) { api_ = api; }

void AtlasCommitDiffDialog::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_md", {"space_xl", "space_lg"});

  // Header card: commit SHA, date, author, subject, stats, and read-only toolbar.
  auto* header_card = new QFrame(this);
  atlas::set_style(header_card,
      "QFrame { background: @surface_alt; border: 1px solid @border; border-radius: @radius_md; }");
  auto* hlay = new QVBoxLayout(header_card);
  ui::theme_gaps(header_card, hlay, "space_sm", {"space_xl", "space_lg"});

  auto* top_row = new QHBoxLayout();
  ui::theme_gaps(header_card, top_row, "space_md");

  sha_btn_ = new QPushButton(QStringLiteral("?"), header_card);
  sha_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(sha_btn_,
      "QPushButton { background: @button_bg; color: @info; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; font-family: monospace; font-size: @fs_small; "
      "font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }");
  connect(sha_btn_, &QPushButton::clicked, this, &AtlasCommitDiffDialog::copy_sha_to_clipboard);
  top_row->addWidget(sha_btn_);

  meta_label_ = new QLabel(header_card);
  meta_label_->setWordWrap(true);
  meta_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(meta_label_,
      "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_small; }");
  top_row->addWidget(meta_label_, 1);

  auto* ro_badge = new QLabel(QStringLiteral("Read-Only Diff"), header_card);
  atlas::set_style(ro_badge,
      "QLabel { background: @surface; color: @text_secondary; border: 1px solid @border; "
      "border-radius: @radius_md; padding: @space_xxs @space_md; font-size: @fs_micro; font-weight: bold; }");
  top_row->addWidget(ro_badge);
  hlay->addLayout(top_row);

  subject_label_ = new QLabel(header_card);
  subject_label_->setWordWrap(true);
  subject_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(subject_label_,
      "QLabel { background: transparent; border: none; color: @text; font-size: @fs_body; "
      "font-weight: bold; }");
  hlay->addWidget(subject_label_);

  auto* ctrl_row = new QHBoxLayout();
  ui::theme_gaps(header_card, ctrl_row, "space_sm");

  stats_label_ = new QLabel(QStringLiteral("Waiting for lore diff…"), header_card);
  atlas::set_style(stats_label_,
      "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_caption; "
      "font-weight: bold; }");
  ctrl_row->addWidget(stats_label_, 1);

  expand_all_btn_ = new QPushButton(QStringLiteral("Expand all"), header_card);
  expand_all_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(expand_all_btn_, compact_btn_style());
  expand_all_btn_->setEnabled(false);
  connect(expand_all_btn_, &QPushButton::clicked, this, &AtlasCommitDiffDialog::expand_all_files);
  ctrl_row->addWidget(expand_all_btn_);

  collapse_all_btn_ = new QPushButton(QStringLiteral("Collapse all"), header_card);
  collapse_all_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(collapse_all_btn_, compact_btn_style());
  collapse_all_btn_->setEnabled(false);
  connect(collapse_all_btn_, &QPushButton::clicked, this,
          &AtlasCommitDiffDialog::collapse_all_files);
  ctrl_row->addWidget(collapse_all_btn_);

  reload_btn_ = new QPushButton(QStringLiteral("Reload"), header_card);
  reload_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(reload_btn_, compact_btn_style());
  connect(reload_btn_, &QPushButton::clicked, this, &AtlasCommitDiffDialog::refresh);
  ctrl_row->addWidget(reload_btn_);

  auto* close_btn = new QPushButton(QStringLiteral("Close"), header_card);
  close_btn->setCursor(Qt::PointingHandCursor);
  atlas::set_style(close_btn,
      "QPushButton { background: @button_bg; color: @accent; border: 1px solid @accent; "
      "border-radius: @radius_sm; padding: @space_xxs @space_xl; font-size: @fs_caption; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);
  ctrl_row->addWidget(close_btn);
  hlay->addLayout(ctrl_row);

  root->addWidget(header_card);

  // Shared ScreenStatusStrip for Loading / Empty / Error / Retry.
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this]() { refresh(); });
  root->addWidget(status_strip_);

  // Truncation notice banner (visible only when server size cap truncated the diff).
  truncation_banner_ = new QFrame(this);
  atlas::set_style(truncation_banner_,
      "QFrame { background: @surface; border: 1px solid @accent; border-radius: @radius_sm; }");
  auto* tlay = new QHBoxLayout(truncation_banner_);
  ui::theme_gaps(truncation_banner_, tlay, nullptr, {"space_lg", "space_sm"});
  truncation_label_ = new QLabel(
      QStringLiteral("Diff truncated by server size cap — use Open Source to inspect full lore files."),
      truncation_banner_);
  truncation_label_->setWordWrap(true);
  atlas::set_style(truncation_label_,
      "QLabel { background: transparent; border: none; color: @accent; font-size: @fs_caption; "
      "font-weight: bold; }");
  tlay->addWidget(truncation_label_, 1);
  truncation_banner_->setVisible(false);
  root->addWidget(truncation_banner_);

  // Scrollable list of per-file diff cards.
  scroll_area_ = new QScrollArea(this);
  scroll_area_->setWidgetResizable(true);
  scroll_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

  cards_host_ = new QWidget(scroll_area_);
  atlas::set_style(cards_host_, "QWidget { background: transparent; }");
  cards_layout_ = new QVBoxLayout(cards_host_);
  ui::theme_gaps(cards_host_, cards_layout_, "space_lg", {"0", "0", "space_xs", "space_md"});
  cards_layout_->addStretch(1);
  scroll_area_->setWidget(cards_host_);
  root->addWidget(scroll_area_, 1);
}

void AtlasCommitDiffDialog::load_commit(const QString& full_sha,
                                        const QString& date_iso,
                                        const QString& author,
                                        const QString& subject,
                                        bool trigger_fetch) {
  commit_sha_ = full_sha.trimmed();
  commit_date_ = date_iso.trimmed();
  commit_author_ = author.trimmed();
  commit_subject_ = subject.trimmed();
  payload_ = CommitDiffPayload{};
  clear_file_cards();
  if (truncation_banner_) truncation_banner_->setVisible(false);
  update_header();
  if (trigger_fetch) {
    refresh();
  }
}

void AtlasCommitDiffDialog::update_header() {
  const std::string sha_std =
      !payload_.commit.empty() ? payload_.commit : commit_sha_.toStdString();
  const QString short_sha = QString::fromStdString(format_short_sha(sha_std));
  setWindowTitle(QStringLiteral("Commit Diff Preview — %1 (Read-Only)").arg(short_sha));

  if (sha_btn_) {
    sha_btn_->setText(short_sha);
    sha_btn_->setToolTip(
        sha_std.empty()
            ? QStringLiteral("Commit SHA unavailable")
            : QStringLiteral("Click to copy full commit SHA: %1")
                  .arg(QString::fromStdString(sha_std)));
  }

  const std::string dt_raw =
      !payload_.date.empty() ? payload_.date : commit_date_.toStdString();
  const std::string auth_raw =
      !payload_.author.empty() ? payload_.author : commit_author_.toStdString();
  const std::string subj_raw =
      !payload_.subject.empty() ? payload_.subject : commit_subject_.toStdString();

  const QString dt_str = QString::fromStdString(format_commit_date_short(dt_raw));
  const QString auth_str =
      auth_raw.empty() ? QStringLiteral("?") : QString::fromStdString(auth_raw);
  if (meta_label_) {
    meta_label_->setText(QStringLiteral("%1 · %2").arg(dt_str, auth_str));
  }
  if (subject_label_) {
    subject_label_->setText(
        subj_raw.empty() ? QStringLiteral("?") : QString::fromStdString(subj_raw));
  }
}

void AtlasCommitDiffDialog::refresh() {
  const std::string route = build_commit_diff_route(commit_sha_.toStdString());
  if (route.empty()) {
    ++fetch_generation_;
    payload_ = CommitDiffPayload{};
    clear_file_cards();
    status_strip_->set_error(
        QStringLiteral("Invalid commit SHA '%1' — expected 4–64 hexadecimal characters.")
            .arg(commit_sha_));
    stats_label_->setText(QStringLiteral("Invalid commit SHA."));
    emit diff_load_completed(false);
    return;
  }

  if (!api_) {
    status_strip_->set_error(
        QStringLiteral("Control API client not attached; cannot fetch %1.")
            .arg(QString::fromStdString(route)));
    stats_label_->setText(QStringLiteral("Offline — control API not attached."));
    emit diff_load_completed(false);
    return;
  }

  const uint64_t gen = ++fetch_generation_;
  const QString short_sha = QString::fromStdString(format_short_sha(commit_sha_.toStdString()));
  status_strip_->set_loading(QStringLiteral("Loading lore diff for %1…").arg(short_sha));
  stats_label_->setText(QStringLiteral("Fetching %1…").arg(QString::fromStdString(route)));

  QPointer<AtlasCommitDiffDialog> self(this);
  api_->get_json(QString::fromStdString(route), [self, gen](const rp::dashboard::ApiResponse& resp) {
    if (!self || gen != self->fetch_generation_) return;

    if (!resp.ok || resp.status >= 400) {
      const std::string body(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size()));
      const std::string msg = format_commit_diff_error(
          resp.status, resp.error.toStdString(), body, self->commit_sha_.toStdString());
      self->payload_ = CommitDiffPayload{};
      self->clear_file_cards();
      if (self->truncation_banner_) self->truncation_banner_->setVisible(false);
      self->status_strip_->set_error(QString::fromStdString(msg));
      self->stats_label_->setText(QStringLiteral("Could not load commit diff."));
      emit self->diff_load_completed(false);
      return;
    }

    const std::string body(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size()));
    std::string parse_err;
    if (!self->load_diff_json(body, &parse_err)) {
      self->status_strip_->set_error(
          QStringLiteral("Invalid /lore/changes/<sha>/diff payload: %1")
              .arg(QString::fromStdString(parse_err)));
      self->stats_label_->setText(QStringLiteral("Invalid diff response."));
      emit self->diff_load_completed(false);
      return;
    }

    emit self->diff_load_completed(true);
  });
}

bool AtlasCommitDiffDialog::load_diff_json(const std::string& json_text, std::string* error_out) {
  CommitDiffPayload parsed;
  if (!parse_commit_diff_json(json_text, parsed, error_out)) {
    return false;
  }
  payload_ = std::move(parsed);
  if (!payload_.commit.empty() && commit_sha_.isEmpty()) {
    commit_sha_ = QString::fromStdString(payload_.commit);
  }
  update_header();

  if (truncation_banner_) {
    truncation_banner_->setVisible(payload_.truncated);
    if (payload_.truncated && payload_.cap_bytes > 0 && truncation_label_) {
      truncation_label_->setText(
          QStringLiteral("Diff truncated at %1 KB server cap — use Open Source to inspect full lore files.")
              .arg(std::max(1, payload_.cap_bytes / 1024)));
    }
  }

  const QString short_sha = QString::fromStdString(
      format_short_sha(!payload_.commit.empty() ? payload_.commit : commit_sha_.toStdString()));

  if (payload_.empty()) {
    clear_file_cards();
    status_strip_->set_empty(
        QStringLiteral("No lore file changes in commit %1").arg(short_sha),
        QStringLiteral("Merge commits and non-lore commits have no lore bible, brief, or world_map.json hunks."));
    stats_label_->setText(QStringLiteral("0 lore files changed"));
    return true;
  }

  status_strip_->clear();
  stats_label_->setText(
      QStringLiteral("%1 lore file%2 · +%3 / -%4 (%5 diff lines)")
          .arg(payload_.files.size())
          .arg(payload_.files.size() == 1 ? QString() : QStringLiteral("s"),
               QString::number(payload_.total_added()), QString::number(payload_.total_removed()),
               QString::number(payload_.total_diff_lines())));
  rebuild_file_cards();
  return true;
}

void AtlasCommitDiffDialog::clear_file_cards() {
  file_cards_.clear();
  if (expand_all_btn_) expand_all_btn_->setEnabled(false);
  if (collapse_all_btn_) collapse_all_btn_->setEnabled(false);
  if (!cards_layout_) return;
  while (cards_layout_->count() > 0) {
    QLayoutItem* item = cards_layout_->takeAt(0);
    if (QWidget* w = item->widget()) {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }
    delete item;
  }
}

}  // namespace rp::dashboard::atlas_shell
