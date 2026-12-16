#include "screens/atlas/shell/atlas_changes_panel_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_changes_panel;

void AtlasChangesPanel::rebuild_cards() {
  clear_cards();
  if (!cards_layout_) return;

  for (const auto& entry : displayed_changes_) {
    const QString full_sha = QString::fromStdString(entry.commit);
    const QString date_iso = QString::fromStdString(entry.date);
    const QString raw_author = QString::fromStdString(entry.author);
    const QString raw_subject = QString::fromStdString(entry.subject);
    const bool is_selected_commit =
        !selected_commit_sha_.isEmpty() && full_sha == selected_commit_sha_;

    auto* card = new QFrame(cards_host_);
    card->setStyleSheet(
        is_selected_commit
            ? QStringLiteral(
                  "QFrame { background: #192924; border: 1.5px solid #48e0a8; border-radius: 8px; }")
            : QStringLiteral(
                  "QFrame { background: #221712; border: 1px solid #4d3627; border-radius: 8px; }"));
    auto* clay = new QVBoxLayout(card);
    clay->setContentsMargins(10, 8, 10, 8);
    clay->setSpacing(5);

    // Row 1: clickable short SHA pill + date + author + "Highlight on map" toggle (#303).
    auto* meta_row = new QHBoxLayout();
    meta_row->setSpacing(6);

    const QString short_sha = QString::fromStdString(format_short_sha(entry.commit));
    auto* sha_btn = new QPushButton(short_sha, card);
    sha_btn->setCursor(Qt::PointingHandCursor);
    sha_btn->setToolTip(
        full_sha.isEmpty()
            ? QStringLiteral("Commit SHA unavailable")
            : QStringLiteral("Click to copy full commit SHA: %1").arg(full_sha));
    sha_btn->setStyleSheet(
        "QPushButton { background: #16100d; color: #5ac6e4; border: 1px solid #3c5864; "
        "border-radius: 6px; padding: 1px 6px; font-family: monospace; font-size: 11px; "
        "font-weight: bold; }"
        "QPushButton:hover { background: #1f2b31; border-color: #5ac6e4; }");
    connect(sha_btn, &QPushButton::clicked, this, [this, full_sha]() {
      copy_sha_to_clipboard(full_sha);
    });
    meta_row->addWidget(sha_btn);

    const QString date_str = QString::fromStdString(format_commit_date_short(entry.date));
    const QString author_str =
        entry.author.empty() ? QStringLiteral("?") : QString::fromStdString(entry.author);
    auto* meta_lbl = new QLabel(QStringLiteral("%1 · %2").arg(date_str, author_str), card);
    meta_lbl->setWordWrap(true);
    meta_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    meta_lbl->setStyleSheet(
        "QLabel { background: transparent; border: none; color: #b8a391; font-size: 11px; }");
    meta_row->addWidget(meta_lbl, 1);

    if (!full_sha.isEmpty()) {
      auto* diff_btn = new QPushButton(QStringLiteral("Diff"), card);
      diff_btn->setCursor(Qt::PointingHandCursor);
      diff_btn->setToolTip(
          QStringLiteral("Open read-only unified lore diff preview for %1 (#314)").arg(short_sha));
      diff_btn->setStyleSheet(
          "QPushButton { background: #261a14; color: #f4d896; border: 1px solid #6b522c; "
          "border-radius: 6px; padding: 1px 7px; font-size: 10px; font-weight: bold; }"
          "QPushButton:hover { background: #3a2b12; border-color: #e5b254; }");
      connect(diff_btn, &QPushButton::clicked, this,
              [this, full_sha, date_iso, raw_author, raw_subject]() {
                emit commit_diff_requested(full_sha, date_iso, raw_author, raw_subject);
              });
      meta_row->addWidget(diff_btn);
    }

    if (!full_sha.isEmpty() && !is_entityless_change(entry)) {
      auto* map_btn = new QPushButton(
          is_selected_commit ? QStringLiteral("On Map ✓") : QStringLiteral("Map"), card);
      map_btn->setCursor(Qt::PointingHandCursor);
      map_btn->setToolTip(
          is_selected_commit
              ? QStringLiteral("Click to clear single-commit filter and show all commits since ref")
              : QStringLiteral("Highlight only this commit's pins and buildings on the map (#303)"));
      map_btn->setStyleSheet(
          is_selected_commit
              ? QStringLiteral(
                    "QPushButton { background: #1f4d3e; color: #d8fff0; border: 1px solid #48e0a8; "
                    "border-radius: 6px; padding: 1px 7px; font-size: 10px; font-weight: bold; }"
                    "QPushButton:hover { background: #296350; }")
              : QStringLiteral(
                    "QPushButton { background: #261a14; color: #a8e8ce; border: 1px solid #3c6958; "
                    "border-radius: 6px; padding: 1px 7px; font-size: 10px; font-weight: bold; }"
                    "QPushButton:hover { background: #1c362d; border-color: #48e0a8; }"));
      connect(map_btn, &QPushButton::clicked, this, [this, full_sha, is_selected_commit]() {
        if (is_selected_commit) {
          clear_selected_commit();
        } else {
          set_selected_commit_sha(full_sha);
        }
      });
      meta_row->addWidget(map_btn);
    } else if (is_entityless_change(entry)) {
      auto* empty_badge = new QLabel(QStringLiteral("no lore entities"), card);
      empty_badge->setStyleSheet(
          "QLabel { background: #281e18; color: #9c8774; border: 1px solid #4a372a; "
          "border-radius: 6px; padding: 1px 6px; font-size: 10px; }");
      meta_row->addWidget(empty_badge);
    }

    clay->addLayout(meta_row);

    // Row 2: clickable commit subject (opens read-only lore diff preview #314).
    const QString subj_text =
        entry.subject.empty() ? QStringLiteral("?") : QString::fromStdString(entry.subject);
    auto* subj_lbl = new QLabel(card);
    subj_lbl->setWordWrap(true);
    subj_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    if (!full_sha.isEmpty()) {
      subj_lbl->setTextFormat(Qt::RichText);
      subj_lbl->setTextInteractionFlags(Qt::TextBrowserInteraction);
      subj_lbl->setOpenExternalLinks(false);
      subj_lbl->setCursor(Qt::PointingHandCursor);
      subj_lbl->setToolTip(
          QStringLiteral("Click to open read-only lore diff preview for %1 (#314)").arg(short_sha));
      subj_lbl->setText(
          QStringLiteral("<a href=\"diff\" style=\"color:#f2e6d6; text-decoration:none;\">%1</a>")
              .arg(subj_text.toHtmlEscaped()));
      connect(subj_lbl, &QLabel::linkActivated, this,
              [this, full_sha, date_iso, raw_author, raw_subject](const QString&) {
                emit commit_diff_requested(full_sha, date_iso, raw_author, raw_subject);
              });
    } else {
      subj_lbl->setText(subj_text);
    }
    subj_lbl->setStyleSheet(
        "QLabel { background: transparent; border: none; color: #f2e6d6; font-weight: bold; "
        "font-size: 12px; }");
    clay->addWidget(subj_lbl);

    // Row 3: clickable affected-entity chips (grouped cleanly so nothing clips horizontally).
    if (!entry.entities.empty()) {
      constexpr size_t kMaxChips = 6;
      constexpr size_t kPerRow = 2;
      const size_t show_count = std::min(entry.entities.size(), kMaxChips);
      for (size_t i = 0; i < show_count; i += kPerRow) {
        auto* chip_row = new QHBoxLayout();
        chip_row->setSpacing(5);
        for (size_t j = i; j < std::min(i + kPerRow, show_count); ++j) {
          const auto& ref = entry.entities[j];
          const QString kind_q = QString::fromStdString(ref.kind);
          const QString id_q = QString::fromStdString(ref.id);
          const QString label = display_label_for_entity(ref);
          auto* chip = new QPushButton(label, card);
          chip->setCursor(Qt::PointingHandCursor);
          chip->setToolTip(QStringLiteral("Jump to %1: %2").arg(kind_q, id_q));
          chip->setStyleSheet(entity_chip_style(ref.kind));
          connect(chip, &QPushButton::clicked, this,
                  [this, kind_q, id_q]() { emit entity_selected(kind_q, id_q); });
          chip_row->addWidget(chip);
        }
        chip_row->addStretch(1);
        clay->addLayout(chip_row);
      }
      if (entry.entities.size() > kMaxChips) {
        const size_t extra = entry.entities.size() - kMaxChips;
        QStringList rest_names;
        for (size_t i = kMaxChips; i < entry.entities.size(); ++i) {
          rest_names << display_label_for_entity(entry.entities[i]);
        }
        auto* more_lbl =
            new QLabel(QStringLiteral("+%1 more entities (%2)")
                           .arg(extra)
                           .arg(rest_names.mid(0, 4).join(QStringLiteral(", ")) +
                                (rest_names.size() > 4 ? QStringLiteral(", …") : QString())),
                       card);
        more_lbl->setWordWrap(true);
        more_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        more_lbl->setToolTip(rest_names.join(QStringLiteral(", ")));
        more_lbl->setStyleSheet(
            "QLabel { background: transparent; border: none; color: #9e8a78; font-size: 10px; }");
        clay->addWidget(more_lbl);
      }
    }

    // Row 4: touched lore files.
    if (!entry.files.empty()) {
      QStringList files_q;
      for (const auto& f : entry.files) files_q << QString::fromStdString(f);
      auto* files_lbl = new QLabel(files_q.join(QStringLiteral(" · ")), card);
      files_lbl->setWordWrap(true);
      files_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
      files_lbl->setStyleSheet(
          "QLabel { background: transparent; border: none; color: #8c7868; "
          "font-family: monospace; font-size: 10px; }");
      clay->addWidget(files_lbl);
    }

    cards_layout_->addWidget(card);
  }

  cards_layout_->addStretch(1);
}

}  // namespace rp::dashboard::atlas_shell
