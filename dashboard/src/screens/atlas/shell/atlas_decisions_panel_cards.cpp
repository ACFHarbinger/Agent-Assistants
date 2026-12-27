#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_decisions_panel_detail.hpp"
#include "screens/atlas/common/atlas_today.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_decisions_panel;

void AtlasDecisionsPanel::apply_filters_and_rebuild() {
  refresh_filter_controls();
  refresh_entity_chip_row();

  if (!has_payload_) {
    displayed_.clear();
    clear_cards();
    return;
  }

  displayed_ = filter_lore_decisions(ledger_, filter_opts_);

  if (displayed_.empty()) {
    if (!ledger_.decisions.empty()) {
      status_strip_->set_empty(
          QStringLiteral("No canon decisions match the active filters"),
          QStringLiteral("Clear the entity or date-range filter, or clear the Atlas search query."));
    } else {
      status_strip_->set_empty(
          QStringLiteral("No canon decisions found"),
          QStringLiteral("GET /lore/decisions returned 0 dated decisions."));
    }
    summary_label_->setText(QStringLiteral("0 of %1 decisions").arg(ledger_.decisions.size()));
  } else {
    status_strip_->clear();
    const bool filtered = has_active_decision_filters(filter_opts_) ||
                          !filter_opts_.search_query.empty();
    const QString newest = displayed_.front().date.has_value()
                               ? QString::fromStdString(*displayed_.front().date)
                               : QStringLiteral("§1 rules");
    if (filtered) {
      summary_label_->setText(
          QStringLiteral("%1 of %2 decisions · newest %3")
              .arg(displayed_.size())
              .arg(ledger_.decisions.size())
              .arg(newest));
    } else {
      summary_label_->setText(
          QStringLiteral("%1 decisions (%2 dated · %3 §1 rules) · newest %4")
              .arg(ledger_.decisions.size())
              .arg(ledger_.dated_count())
              .arg(ledger_.canon_rule_count())
              .arg(newest));
    }
  }

  rebuild_cards();
}

void AtlasDecisionsPanel::refresh_filter_controls() {
  if (date_from_edit_) {
    QSignalBlocker b(date_from_edit_);
    date_from_edit_->setText(QString::fromStdString(filter_opts_.date_from));
  }
  if (date_to_edit_) {
    QSignalBlocker b(date_to_edit_);
    date_to_edit_->setText(QString::fromStdString(filter_opts_.date_to));
  }

  const bool has_dates =
      !filter_opts_.date_from.empty() || !filter_opts_.date_to.empty();
  auto sync_checked = [](QPushButton* btn, bool checked) {
    if (!btn) return;
    QSignalBlocker b(btn);
    btn->setChecked(checked);
  };
  sync_checked(preset_all_btn_, !has_dates && !filter_opts_.canon_rules_only);
  sync_checked(preset_rules_btn_, filter_opts_.canon_rules_only);
  const QDate today = atlas::today();
  const QString today_s = today.toString(Qt::ISODate);
  sync_checked(preset_7d_btn_,
               !filter_opts_.canon_rules_only &&
                   filter_opts_.date_from == today.addDays(-7).toString(Qt::ISODate).toStdString() &&
                   filter_opts_.date_to == today_s.toStdString());
  sync_checked(preset_30d_btn_,
               !filter_opts_.canon_rules_only &&
                   filter_opts_.date_from == today.addDays(-30).toString(Qt::ISODate).toStdString() &&
                   filter_opts_.date_to == today_s.toStdString());

  if (clear_filters_btn_) {
    clear_filters_btn_->setVisible(has_active_decision_filters(filter_opts_));
  }
}

void AtlasDecisionsPanel::refresh_entity_chip_row() {
  if (!active_entity_chip_ || !selection_entity_chip_ || !entity_hint_label_) return;

  const bool has_active = !filter_opts_.entity_id.empty();
  const QString active_id = QString::fromStdString(filter_opts_.entity_id);
  const QString active_name = display_label_for_entity(filter_opts_.entity_id);

  if (has_active) {
    active_entity_chip_->setText(
        QStringLiteral("Entity: %1 ×").arg(elide_text(active_name, 18)));
    active_entity_chip_->setToolTip(
        QStringLiteral("Filtering decisions touching %1. Click to clear.").arg(active_name));
    atlas::set_style(active_entity_chip_, entity_chip_style());
    active_entity_chip_->setVisible(true);
  } else {
    active_entity_chip_->setVisible(false);
  }

  const bool has_sel = !current_selection_id_.isEmpty();
  const bool sel_differs =
      has_sel && (!has_active || current_selection_id_.compare(active_id, Qt::CaseInsensitive) != 0);
  if (sel_differs) {
    const QString sel_name =
        current_selection_label_.isEmpty() ? current_selection_id_ : current_selection_label_;
    selection_entity_chip_->setText(
        QStringLiteral("Filter: %1").arg(elide_text(sel_name, has_active ? 14 : 22)));
    selection_entity_chip_->setToolTip(
        QStringLiteral("Filter canon decisions touching %1").arg(sel_name));
    atlas::set_style(selection_entity_chip_, entity_chip_style());
    selection_entity_chip_->setVisible(true);
  } else {
    selection_entity_chip_->setVisible(false);
  }

  entity_hint_label_->setVisible(!has_active && !sel_differs);
  if (clear_filters_btn_) {
    clear_filters_btn_->setVisible(has_active_decision_filters(filter_opts_));
  }
}

QString AtlasDecisionsPanel::display_label_for_entity(const std::string& id) const {
  if (id.empty()) return {};
  const QString qid = QString::fromStdString(id);
  if (entity_resolver_) {
    const QString resolved = entity_resolver_(qid);
    if (!resolved.isEmpty()) return resolved;
  }
  if (!current_selection_id_.isEmpty() &&
      current_selection_id_.compare(qid, Qt::CaseInsensitive) == 0 &&
      !current_selection_label_.isEmpty()) {
    return current_selection_label_;
  }
  return qid;
}

void AtlasDecisionsPanel::clear_cards() {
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

void AtlasDecisionsPanel::rebuild_cards() {
  clear_cards();
  if (!cards_layout_) return;

  const size_t limit = std::min(displayed_.size(), render_limit_);
  for (size_t idx = 0; idx < limit; ++idx) {
    const auto& d = displayed_[idx];
    const QString file_q = QString::fromStdString(d.file);
    const QString anchor_q = QString::fromStdString(d.anchor);
    const int line_no = d.line;

    auto* card = new QFrame(cards_host_);
    atlas::set_style(card,
        d.is_superseded()
            ? QStringLiteral(
                  "QFrame { background: @surface; border: 1px solid @border; border-radius: @radius_md; }")
            : QStringLiteral(
                  "QFrame { background: @surface; border: 1px solid @border; border-radius: @radius_md; }"));
    auto* clay = new QVBoxLayout(card);
    ui::theme_gaps(card, clay, "space_xs", {"space_lg", "space_md"});

    // Row 1: Date / Canon Rule pill + superseded / retired marks + Open Source.
    auto* top_row = new QHBoxLayout();
    ui::theme_gaps(card, top_row, "5");

    auto* date_pill = new QLabel(
        d.date.has_value() ? QString::fromStdString(*d.date) : QStringLiteral("Canon Rule §1"),
        card);
    atlas::set_style(date_pill,
        d.date.has_value()
            ? QStringLiteral(
                  "QLabel { background: @surface; color: @accent; border: 1px solid @border; "
                  "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_micro; "
                  "font-weight: bold; }")
            : QStringLiteral(
                  "QLabel { background: @surface; color: @text; border: 1px solid @border; "
                  "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"));
    top_row->addWidget(date_pill);

    if (d.is_superseded()) {
      auto* sup_badge = new QLabel(QStringLiteral("Superseded"), card);
      QStringList by_list;
      for (const auto& s : d.superseded_by) by_list << QString::fromStdString(s);
      sup_badge->setToolTip(QStringLiteral("Superseded by: %1").arg(by_list.join(QStringLiteral(", "))));
      atlas::set_style(sup_badge,
          "QLabel { background: @surface; color: @error; border: 1px solid @border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }");
      top_row->addWidget(sup_badge);
    }

    if (d.has_supersedes()) {
      auto* s_badge =
          new QLabel(QStringLiteral("Supersedes %1").arg(d.supersedes.size()), card);
      QStringList refs;
      for (const auto& r : d.supersedes) refs << QString::fromStdString(r);
      s_badge->setToolTip(QStringLiteral("Supersedes: %1").arg(refs.join(QStringLiteral(", "))));
      atlas::set_style(s_badge,
          "QLabel { background: @surface; color: @accent; border: 1px solid @border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }");
      top_row->addWidget(s_badge);
    }

    if (d.mentions_retired) {
      auto* ret_badge = new QLabel(QStringLiteral("Retired"), card);
      ret_badge->setToolTip(QStringLiteral("Documents retired fiction / retired naming"));
      atlas::set_style(ret_badge,
          "QLabel { background: @surface; color: @text; border: 1px solid @border; "
          "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }");
      top_row->addWidget(ret_badge);
    }

    top_row->addStretch(1);

    auto* open_btn = new QPushButton(QStringLiteral("Open Source"), card);
    open_btn->setCursor(Qt::PointingHandCursor);
    open_btn->setToolTip(
        QStringLiteral("Open read-only source preview at %1:%2").arg(file_q, QString::number(line_no)));
    atlas::set_style(open_btn,
        "QPushButton { background: @button_bg; color: @info; border: 1px solid @button_border; "
        "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
        "QPushButton:hover { background: @button_hover; border-color: @accent; }");
    connect(open_btn, &QPushButton::clicked, this, [this, file_q, anchor_q, line_no]() {
      emit open_source_requested(file_q, anchor_q, line_no);
    });
    top_row->addWidget(open_btn);
    clay->addLayout(top_row);

    // Row 2: Decision text (with progressive More/Less toggle for long paragraphs).
    const QString full_text = QString::fromStdString(d.text.empty() ? d.quote : d.text);
    const std::string excerpt_std = format_decision_excerpt(d.text.empty() ? d.quote : d.text, 230);
    const QString short_text = QString::fromStdString(excerpt_std);
    const bool is_long = full_text.size() > short_text.size() + 8;

    auto* text_lbl = new QLabel(is_long ? short_text : full_text, card);
    text_lbl->setWordWrap(true);
    text_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    atlas::set_style(text_lbl,
        d.is_superseded()
            ? QStringLiteral(
                  "QLabel { background: transparent; border: none; color: @text_secondary; "
                  "font-size: @fs_caption; }")
            : QStringLiteral(
                  "QLabel { background: transparent; border: none; color: @text; "
                  "font-size: @fs_caption; }"));
    clay->addWidget(text_lbl);

    if (is_long) {
      auto* more_btn = new QPushButton(QStringLiteral("Show full decision…"), card);
      more_btn->setCursor(Qt::PointingHandCursor);
      more_btn->setCheckable(true);
      atlas::set_style(more_btn,
          "QPushButton { background: transparent; border: none; color: @accent; "
          "font-size: @fs_micro; font-weight: bold; text-align: left; padding: 0px; }"
          "QPushButton:hover { color: @accent; }");
      connect(more_btn, &QPushButton::toggled, this,
              [text_lbl, more_btn, full_text, short_text](bool expanded) {
                text_lbl->setText(expanded ? full_text : short_text);
                more_btn->setText(expanded ? QStringLiteral("Show less")
                                           : QStringLiteral("Show full decision…"));
              });
      clay->addWidget(more_btn);
    }

    // Row 3: Clickable touched-entity chips (2 per row so narrow drawers never clip).
    if (!d.entity_ids.empty()) {
      constexpr size_t kMaxChips = 6;
      constexpr size_t kPerRow = 2;
      const size_t show_n = std::min(d.entity_ids.size(), kMaxChips);
      for (size_t i = 0; i < show_n; i += kPerRow) {
        auto* chip_row = new QHBoxLayout();
        ui::theme_gaps(card, chip_row, "space_xs");
        for (size_t j = i; j < std::min(i + kPerRow, show_n); ++j) {
          const std::string& eid = d.entity_ids[j];
          const QString eid_q = QString::fromStdString(eid);
          const QString label = display_label_for_entity(eid);
          auto* chip = new QPushButton(elide_text(label, 18), card);
          chip->setCursor(Qt::PointingHandCursor);
          chip->setToolTip(QStringLiteral("Jump to entity: %1 (%2)").arg(label, eid_q));
          atlas::set_style(chip, entity_chip_style());
          connect(chip, &QPushButton::clicked, this, [this, eid_q]() {
            emit entity_selected(eid_q);
          });
          chip_row->addWidget(chip);
        }
        chip_row->addStretch(1);
        clay->addLayout(chip_row);
      }
      if (d.entity_ids.size() > kMaxChips) {
        auto* extra_lbl =
            new QLabel(QStringLiteral("+%1 more entities").arg(d.entity_ids.size() - kMaxChips),
                       card);
        atlas::set_style(extra_lbl,
            "QLabel { background: transparent; border: none; color: @muted; font-size: @fs_micro; }");
        clay->addWidget(extra_lbl);
      }
    }

    // Row 4: Superseded-by / Supersedes jump link (first target) + exact source citation.
    if (!d.superseded_by.empty()) {
      std::string sf;
      int sl = 0;
      if (parse_decision_source_ref(d.superseded_by.front(), sf, sl)) {
        const QString sf_q = QString::fromStdString(sf);
        auto* jump = new QPushButton(
            QStringLiteral("Superseded by %1%2")
                .arg(QString::fromStdString(format_decision_source_short(sf, sl)),
                     d.superseded_by.size() > 1
                         ? QStringLiteral(" (+%1)").arg(d.superseded_by.size() - 1)
                         : QString()),
            card);
        jump->setCursor(Qt::PointingHandCursor);
        atlas::set_style(jump,
            "QPushButton { background: transparent; border: none; color: @error; "
            "font-family: monospace; font-size: @fs_micro; text-align: left; padding: 0px; }"
            "QPushButton:hover { color: @text; }");
        connect(jump, &QPushButton::clicked, this, [this, sf_q, sl]() {
          emit open_source_requested(sf_q, QString(), sl);
        });
        clay->addWidget(jump);
      }
    } else if (!d.supersedes.empty()) {
      std::string sf;
      int sl = 0;
      if (parse_decision_source_ref(d.supersedes.front(), sf, sl)) {
        const QString sf_q = QString::fromStdString(sf);
        auto* jump = new QPushButton(
            QStringLiteral("Supersedes %1%2")
                .arg(QString::fromStdString(format_decision_source_short(sf, sl)),
                     d.supersedes.size() > 1
                         ? QStringLiteral(" (+%1)").arg(d.supersedes.size() - 1)
                         : QString()),
            card);
        jump->setCursor(Qt::PointingHandCursor);
        atlas::set_style(jump,
            "QPushButton { background: transparent; border: none; color: @accent; "
            "font-family: monospace; font-size: @fs_micro; text-align: left; padding: 0px; }"
            "QPushButton:hover { color: @accent; }");
        connect(jump, &QPushButton::clicked, this, [this, sf_q, sl]() {
          emit open_source_requested(sf_q, QString(), sl);
        });
        clay->addWidget(jump);
      }
    }

    const QString src_line =
        d.anchor.empty()
            ? QStringLiteral("%1:%2").arg(file_q, QString::number(line_no))
            : QStringLiteral("%1:%2 · %3").arg(file_q, QString::number(line_no), anchor_q);
    auto* src_lbl = new QLabel(src_line, card);
    src_lbl->setWordWrap(true);
    src_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    atlas::set_style(src_lbl,
        "QLabel { background: transparent; border: none; color: @muted; "
        "font-family: monospace; font-size: @fs_micro; }");
    clay->addWidget(src_lbl);

    cards_layout_->addWidget(card);
  }

  if (displayed_.size() > limit) {
    const size_t remaining = displayed_.size() - limit;
    auto* more_page = new QPushButton(
        QStringLiteral("Show %1 more decisions (%2 remaining)…")
            .arg(std::min(remaining, kRenderPageStep))
            .arg(remaining),
        cards_host_);
    more_page->setCursor(Qt::PointingHandCursor);
    atlas::set_style(more_page,
        "QPushButton { background: @button_bg; color: @accent; border: 1px solid @button_border; "
        "border-radius: @radius_sm; padding: @space_sm @space_lg; font-size: @fs_caption; font-weight: bold; }"
        "QPushButton:hover { background: @button_hover; border-color: @accent; }");
    connect(more_page, &QPushButton::clicked, this, [this]() {
      render_limit_ += kRenderPageStep;
      rebuild_cards();
    });
    cards_layout_->addWidget(more_page);
  }

  cards_layout_->addStretch(1);
}

}  // namespace rp::dashboard::atlas_shell
