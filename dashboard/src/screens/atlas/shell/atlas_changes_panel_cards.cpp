#include "screens/atlas/common/atlas_style.hpp"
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
    atlas::set_style(card,
        is_selected_commit
            ? QStringLiteral(
                  "QFrame { background: @surface; border: 1.5px solid #48e0a8; border-radius: @radius_md; }")
            : QStringLiteral(
                  "QFrame { background: @surface; border: 1px solid @border; border-radius: @radius_md; }"));
    auto* clay = new QVBoxLayout(card);
    ui::theme_gaps(card, clay, "space_xs", {"space_lg", "space_md"});

    // Row 1: clickable short SHA pill + date + author + "Highlight on map" toggle (#303).
    auto* meta_row = new QHBoxLayout();
    ui::theme_gaps(card, meta_row, "space_sm");

    const QString short_sha = QString::fromStdString(format_short_sha(entry.commit));
    auto* sha_btn = new QPushButton(short_sha, card);
    sha_btn->setCursor(Qt::PointingHandCursor);
    sha_btn->setToolTip(
        full_sha.isEmpty()
            ? QStringLiteral("Commit SHA unavailable")
            : QStringLiteral("Click to copy full commit SHA: %1").arg(full_sha));
    atlas::set_style(sha_btn,
        "QPushButton { background: @button_bg; color: @info; border: 1px solid @button_border; "
        "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_caption; "
        "font-weight: bold; }"
        "QPushButton:hover { background: @button_hover; border-color: @accent; }");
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
    atlas::set_style(meta_lbl,
        "QLabel { background: transparent; border: none; color: @text_secondary; font-size: @fs_caption; }");
    meta_row->addWidget(meta_lbl, 1);

    if (!full_sha.isEmpty()) {
      auto* diff_btn = new QPushButton(QStringLiteral("Diff"), card);
      diff_btn->setCursor(Qt::PointingHandCursor);
      diff_btn->setToolTip(
          QStringLiteral("Open read-only unified lore diff preview for %1 (#314)").arg(short_sha));
      atlas::set_style(diff_btn,
          "QPushButton { background: @button_bg; color: @accent; border: 1px solid @button_border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
          "QPushButton:hover { background: @button_hover; border-color: @accent; }");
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
      atlas::set_style(map_btn,
          is_selected_commit
              ? QStringLiteral(
                    "QPushButton { background: @button_bg; color: @text; border: 1px solid @accent; "
                    "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
                    "QPushButton:hover { background: @button_hover; }")
              : QStringLiteral(
                    "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
                    "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
                    "QPushButton:hover { background: @button_hover; border-color: @accent; }"));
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
      atlas::set_style(empty_badge,
          "QLabel { background: @surface; color: @muted; border: 1px solid @border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; }");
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
    atlas::set_style(subj_lbl,
        "QLabel { background: transparent; border: none; color: @text; font-weight: bold; "
        "font-size: @fs_small; }");
    clay->addWidget(subj_lbl);

    // Row 3: clickable affected-entity chips (grouped cleanly so nothing clips horizontally).
    if (!entry.entities.empty()) {
      constexpr size_t kMaxChips = 6;
      constexpr size_t kPerRow = 2;
      const size_t show_count = std::min(entry.entities.size(), kMaxChips);
      for (size_t i = 0; i < show_count; i += kPerRow) {
        auto* chip_row = new QHBoxLayout();
        ui::theme_gaps(card, chip_row, "5");
        for (size_t j = i; j < std::min(i + kPerRow, show_count); ++j) {
          const auto& ref = entry.entities[j];
          const QString kind_q = QString::fromStdString(ref.kind);
          const QString id_q = QString::fromStdString(ref.id);
          const QString label = display_label_for_entity(ref);
          auto* chip = new QPushButton(label, card);
          chip->setCursor(Qt::PointingHandCursor);
          chip->setToolTip(QStringLiteral("Jump to %1: %2").arg(kind_q, id_q));
          atlas::set_style(chip, entity_chip_style(ref.kind));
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
        atlas::set_style(more_lbl,
            "QLabel { background: transparent; border: none; color: @muted; font-size: @fs_micro; }");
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
      atlas::set_style(files_lbl,
          "QLabel { background: transparent; border: none; color: @muted; "
          "font-family: monospace; font-size: @fs_micro; }");
      clay->addWidget(files_lbl);
    }

    cards_layout_->addWidget(card);
  }

  cards_layout_->addStretch(1);
}

}  // namespace rp::dashboard::atlas_shell
