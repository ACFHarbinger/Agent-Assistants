#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_mentions_section.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace rp::dashboard::atlas_shell {
namespace {

constexpr size_t kInitialRowsPerFile = 5;

void clear_vbox(QVBoxLayout* lay) {
  if (!lay) return;
  while (auto* item = lay->takeAt(0)) {
    if (auto* w = item->widget()) w->deleteLater();
    delete item;
  }
}

QPushButton* make_open_source_btn(QWidget* parent) {
  auto* btn = new QPushButton(QStringLiteral("Open Source"), parent);
  btn->setCursor(Qt::PointingHandCursor);
  btn->setToolTip(QStringLiteral("Open this markdown line in the read-only source preview"));
  atlas::set_style(btn,
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; color: @accent; }");
  return btn;
}

}  // namespace

AtlasMentionsSection::AtlasMentionsSection(QWidget* parent) : QFrame(parent) {
  setObjectName(QStringLiteral("atlasMentionsSection"));
  setFrameShape(QFrame::StyledPanel);
  atlas::set_style(this,
      "#atlasMentionsSection { background: @surface; border: 1px solid @border; "
      "border-radius: @radius_md; }");

  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"space_md", "space_sm", "space_md", "space_md"});

  header_btn_ = new QPushButton(QStringLiteral("▸ Mentions (0)"), this);
  header_btn_->setCursor(Qt::PointingHandCursor);
  header_btn_->setFlat(true);
  header_btn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  atlas::set_style(header_btn_,
      "QPushButton { text-align: left; background: transparent; color: @text; border: none; "
      "padding: @space_xs @space_xxs; font-weight: bold; font-size: @fs_small; }"
      "QPushButton:hover { color: @accent; }");
  connect(header_btn_, &QPushButton::clicked, this, [this]() { set_expanded(!expanded_); });
  root->addWidget(header_btn_);

  body_widget_ = new QWidget(this);
  auto* body_lay = new QVBoxLayout(body_widget_);
  ui::theme_gaps(body_widget_, body_lay, "space_sm", {"0", "space_xxs", "0", "0"});

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(body_widget_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          &AtlasMentionsSection::retry_requested);
  body_lay->addWidget(status_strip_);

  rows_layout_ = new QVBoxLayout();
  ui::theme_gaps(body_widget_, rows_layout_, "space_sm", {"0"});
  body_lay->addLayout(rows_layout_);

  body_widget_->hide();
  root->addWidget(body_widget_);
}

void AtlasMentionsSection::set_loading() {
  loading_ = true;
  error_text_.clear();
  update_header();
  if (expanded_) rebuild_body();
}

void AtlasMentionsSection::set_error(const QString& message) {
  loading_ = false;
  has_data_ = false;
  error_text_ = message;
  mentions_ = {};
  expanded_files_.clear();
  update_header();
  if (expanded_) rebuild_body();
}

void AtlasMentionsSection::set_mentions(const ConcordanceEntityMentions& mentions) {
  const bool same_entity = (has_data_ && mentions_.entity_id == mentions.entity_id);
  loading_ = false;
  has_data_ = true;
  error_text_.clear();
  mentions_ = mentions;
  if (!same_entity) expanded_files_.clear();
  update_header();
  if (expanded_) rebuild_body();
}

void AtlasMentionsSection::clear_selection() {
  loading_ = false;
  has_data_ = false;
  error_text_.clear();
  mentions_ = {};
  expanded_files_.clear();
  clear_rows();
  if (status_strip_) status_strip_->clear();
  update_header();
}

void AtlasMentionsSection::set_expanded(bool expanded) {
  if (expanded_ == expanded) {
    if (expanded_) rebuild_body();
    return;
  }
  expanded_ = expanded;
  body_widget_->setVisible(expanded_);
  update_header();
  if (expanded_) rebuild_body();
  emit expanded_changed(expanded_);
}

void AtlasMentionsSection::expand_all_files() {
  for (const auto& fg : mentions_.file_groups) {
    expanded_files_.insert(QString::fromStdString(fg.file));
  }
  if (expanded_) rebuild_body();
}

QString AtlasMentionsSection::header_text() const {
  return header_btn_ ? header_btn_->text() : QString();
}

void AtlasMentionsSection::update_header() {
  if (!header_btn_) return;
  const bool has_err = !error_text_.isEmpty();
  const std::string text =
      format_mentions_header(mentions_.total_occurrences, warning_count(), expanded_, loading_,
                             has_err);
  header_btn_->setText(QString::fromStdString(text));
  if (has_err) {
    atlas::set_style(header_btn_,
        "QPushButton { text-align: left; background: transparent; color: @accent; border: none; "
        "padding: @space_xs @space_xxs; font-weight: bold; font-size: @fs_small; }"
        "QPushButton:hover { color: @accent; }");
  } else if (warning_count() > 0) {
    atlas::set_style(header_btn_,
        "QPushButton { text-align: left; background: transparent; color: @accent; border: none; "
        "padding: @space_xs @space_xxs; font-weight: bold; font-size: @fs_small; }"
        "QPushButton:hover { color: @accent; }");
  } else {
    atlas::set_style(header_btn_,
        "QPushButton { text-align: left; background: transparent; color: @text; border: none; "
        "padding: @space_xs @space_xxs; font-weight: bold; font-size: @fs_small; }"
        "QPushButton:hover { color: @accent; }");
  }
}

void AtlasMentionsSection::clear_rows() { clear_vbox(rows_layout_); }

void AtlasMentionsSection::rebuild_body() {
  clear_rows();
  if (!status_strip_ || !rows_layout_) return;

  if (loading_) {
    status_strip_->set_loading(
        QStringLiteral("Loading concordance mentions from /lore/concordance…"));
    return;
  }
  if (!error_text_.isEmpty()) {
    status_strip_->set_error(error_text_);
    return;
  }
  if (!has_data_ || (mentions_.total_occurrences == 0 && warning_count() == 0)) {
    status_strip_->set_empty(QStringLiteral("No markdown mentions found for this entry."));
    return;
  }

  status_strip_->clear();

  // 1. Report-only advisory warning rows (near-miss: "possible misspelling", no edit actions).
  auto add_finding_row = [&](const ConcordanceFinding& f, const QString& badge_text) {
    auto* warn = new QFrame(body_widget_);
    warn->setObjectName(QStringLiteral("atlasMentionWarningRow"));
    atlas::set_style(warn,
        "#atlasMentionWarningRow { background: @surface; border: 1px solid @accent; "
        "border-radius: @radius_sm; }");
    auto* wlay = new QVBoxLayout(warn);
    ui::theme_gaps(warn, wlay, "space_xs", {"space_md", "space_sm"});

    auto* top = new QHBoxLayout();
    ui::theme_gaps(warn, top, "space_sm");
    auto* badge = new QLabel(badge_text, warn);
    atlas::set_style(badge,
        "QLabel { background: @surface; color: @accent; border: 1px solid @accent; "
        "border-radius: @radius_md; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }");
    top->addWidget(badge);

    auto* word_lbl = new QLabel(QStringLiteral("\"%1\"").arg(QString::fromStdString(f.text)), warn);
    atlas::set_style(word_lbl,
        "QLabel { background: transparent; border: none; color: @text; font-weight: bold; "
        "font-size: @fs_caption; }");
    top->addWidget(word_lbl, 1);

    auto* open_btn = make_open_source_btn(warn);
    const QString frel = QString::fromStdString(f.file);
    const QString fanchor = QString::fromStdString(f.anchor);
    const int fline = f.line;
    connect(open_btn, &QPushButton::clicked, this,
            [this, frel, fanchor, fline]() { emit open_source_requested(frel, fanchor, fline); });
    top->addWidget(open_btn);
    wlay->addLayout(top);

    const QString loc_text = f.anchor.empty()
                                 ? QStringLiteral("%1 · L%2").arg(frel, QString::number(fline))
                                 : QStringLiteral("%1 · %2 · L%3").arg(frel, fanchor, QString::number(fline));
    auto* loc_lbl = new QLabel(loc_text, warn);
    loc_lbl->setWordWrap(true);
    loc_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    atlas::set_style(loc_lbl,
        "QLabel { background: transparent; border: none; color: @accent; "
        "font-family: monospace; font-size: @fs_micro; }");
    wlay->addWidget(loc_lbl);

    auto* ctx_lbl = new QLabel(
        QString::fromStdString(format_mentions_context_snippet(f.context, f.text, 130)), warn);
    ctx_lbl->setWordWrap(true);
    ctx_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    atlas::set_style(ctx_lbl,
        "QLabel { background: transparent; border: none; color: @text; font-size: @fs_caption; }");
    wlay->addWidget(ctx_lbl);

    rows_layout_->addWidget(warn);
  };

  for (const auto& f : mentions_.near_miss_findings) {
    add_finding_row(f, QStringLiteral("possible misspelling"));
  }
  for (const auto& f : mentions_.other_findings) {
    add_finding_row(f, QStringLiteral("alias mismatch"));
  }

  // 2. Occurrences grouped by file.
  for (const auto& fg : mentions_.file_groups) {
    const QString file_q = QString::fromStdString(fg.file);
    auto* grp = new QFrame(body_widget_);
    grp->setObjectName(QStringLiteral("atlasMentionFileGroup"));
    atlas::set_style(grp,
        "#atlasMentionFileGroup { background: @surface_alt; border: 1px solid @border; "
        "border-radius: @radius_sm; }");
    auto* glay = new QVBoxLayout(grp);
    ui::theme_gaps(grp, glay, "space_xs", {"space_md", "space_sm"});

    auto* file_hdr =
        new QLabel(QStringLiteral("%1  (%2)").arg(file_q, QString::number(fg.occurrences.size())), grp);
    file_hdr->setWordWrap(true);
    file_hdr->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    file_hdr->setToolTip(file_q);
    atlas::set_style(file_hdr,
        "QLabel { background: transparent; border: none; color: @accent; "
        "font-family: monospace; font-size: @fs_caption; font-weight: bold; }");
    glay->addWidget(file_hdr);

    const bool show_all =
        expanded_files_.contains(file_q) || fg.occurrences.size() <= kInitialRowsPerFile;
    const size_t limit = show_all ? fg.occurrences.size() : kInitialRowsPerFile;

    for (size_t i = 0; i < limit; ++i) {
      const auto& occ = fg.occurrences[i];
      auto* row = new QFrame(grp);
      atlas::set_style(row,
          "QFrame { background: @surface; border: 1px solid @border; border-radius: @radius_sm; }");
      auto* rlay = new QVBoxLayout(row);
      ui::theme_gaps(row, rlay, "space_xxs", {"space_sm", "space_xs"});

      auto* meta = new QHBoxLayout();
      ui::theme_gaps(row, meta, "space_sm");
      const QString anchor_q =
          occ.anchor.empty() ? QStringLiteral("L%1").arg(occ.line)
                             : QStringLiteral("%1 · L%2")
                                   .arg(QString::fromStdString(occ.anchor), QString::number(occ.line));
      auto* anchor_lbl = new QLabel(anchor_q, row);
      anchor_lbl->setWordWrap(true);
      anchor_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
      atlas::set_style(anchor_lbl,
          "QLabel { background: transparent; border: none; color: @info; "
          "font-family: monospace; font-size: @fs_micro; }");
      meta->addWidget(anchor_lbl, 1);

      auto* open_btn = make_open_source_btn(row);
      const QString oanchor = QString::fromStdString(occ.anchor);
      const int oline = occ.line;
      connect(open_btn, &QPushButton::clicked, this,
              [this, file_q, oanchor, oline]() {
                emit open_source_requested(file_q, oanchor, oline);
              });
      meta->addWidget(open_btn);
      rlay->addLayout(meta);

      auto* ctx_lbl = new QLabel(
          QString::fromStdString(format_mentions_context_snippet(occ.context, occ.text, 130)), row);
      ctx_lbl->setWordWrap(true);
      ctx_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
      atlas::set_style(ctx_lbl,
          "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_caption; }");
      rlay->addWidget(ctx_lbl);

      glay->addWidget(row);
    }

    if (!show_all) {
      const size_t remaining = fg.occurrences.size() - limit;
      const QString base_q = QString::fromStdString(concordance_file_basename(fg.file));
      auto* more_btn = new QPushButton(
          QStringLiteral("Show %1 more in %2…").arg(remaining).arg(base_q), grp);
      more_btn->setCursor(Qt::PointingHandCursor);
      atlas::set_style(more_btn,
          "QPushButton { background: transparent; color: @accent; border: 1px dashed @button_border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_micro; font-weight: bold; }"
          "QPushButton:hover { background: @button_hover; border-color: @accent; }");
      connect(more_btn, &QPushButton::clicked, this, [this, file_q]() {
        expanded_files_.insert(file_q);
        rebuild_body();
      });
      glay->addWidget(more_btn);
    }

    rows_layout_->addWidget(grp);
  }
}

}  // namespace rp::dashboard::atlas_shell
