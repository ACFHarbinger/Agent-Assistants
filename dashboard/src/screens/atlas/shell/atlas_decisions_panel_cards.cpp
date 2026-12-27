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
    active_entity_chip_->setStyleSheet(entity_chip_style());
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
    selection_entity_chip_->setStyleSheet(entity_chip_style());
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
    card->setStyleSheet(
        d.is_superseded()
            ? QStringLiteral(
                  "QFrame { background: #211614; border: 1px solid #6b4536; border-radius: 8px; }")
            : QStringLiteral(
                  "QFrame { background: #221712; border: 1px solid #4d3627; border-radius: 8px; }"));
    auto* clay = new QVBoxLayout(card);
    clay->setContentsMargins(10, 8, 10, 8);
    clay->setSpacing(5);

    // Row 1: Date / Canon Rule pill + superseded / retired marks + Open Source.
    auto* top_row = new QHBoxLayout();
    top_row->setSpacing(5);

    auto* date_pill = new QLabel(
        d.date.has_value() ? QString::fromStdString(*d.date) : QStringLiteral("Canon Rule §1"),
        card);
    date_pill->setStyleSheet(
        d.date.has_value()
            ? QStringLiteral(
                  "QLabel { background: #2e2212; color: #f6d37b; border: 1px solid #755926; "
                  "border-radius: 6px; padding: 1px 6px; font-family: monospace; font-size: 10px; "
                  "font-weight: bold; }")
            : QStringLiteral(
                  "QLabel { background: #261e36; color: #d6c5ff; border: 1px solid #625096; "
                  "border-radius: 6px; padding: 1px 6px; font-size: 10px; font-weight: bold; }"));
    top_row->addWidget(date_pill);

    if (d.is_superseded()) {
      auto* sup_badge = new QLabel(QStringLiteral("Superseded"), card);
      QStringList by_list;
      for (const auto& s : d.superseded_by) by_list << QString::fromStdString(s);
      sup_badge->setToolTip(QStringLiteral("Superseded by: %1").arg(by_list.join(QStringLiteral(", "))));
      sup_badge->setStyleSheet(
          "QLabel { background: #3b1c1a; color: #f6a69d; border: 1px solid #8c453e; "
          "border-radius: 6px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
      top_row->addWidget(sup_badge);
    }

    if (d.has_supersedes()) {
      auto* s_badge =
          new QLabel(QStringLiteral("Supersedes %1").arg(d.supersedes.size()), card);
      QStringList refs;
      for (const auto& r : d.supersedes) refs << QString::fromStdString(r);
      s_badge->setToolTip(QStringLiteral("Supersedes: %1").arg(refs.join(QStringLiteral(", "))));
      s_badge->setStyleSheet(
          "QLabel { background: #332411; color: #f6c97a; border: 1px solid #8a6429; "
          "border-radius: 6px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
      top_row->addWidget(s_badge);
    }

    if (d.mentions_retired) {
      auto* ret_badge = new QLabel(QStringLiteral("Retired"), card);
      ret_badge->setToolTip(QStringLiteral("Documents retired fiction / retired naming"));
      ret_badge->setStyleSheet(
          "QLabel { background: #261f2e; color: #c7b4de; border: 1px solid #63517a; "
          "border-radius: 6px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
      top_row->addWidget(ret_badge);
    }

    top_row->addStretch(1);

    auto* open_btn = new QPushButton(QStringLiteral("Open Source"), card);
    open_btn->setCursor(Qt::PointingHandCursor);
    open_btn->setToolTip(
        QStringLiteral("Open read-only source preview at %1:%2").arg(file_q, QString::number(line_no)));
    open_btn->setStyleSheet(
        "QPushButton { background: #1b2830; color: #9cd9f0; border: 1px solid #3c6578; "
        "border-radius: 6px; padding: 1px 7px; font-size: 10px; font-weight: bold; }"
        "QPushButton:hover { background: #243844; border-color: #6bc6e8; }");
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
    text_lbl->setStyleSheet(
        d.is_superseded()
            ? QStringLiteral(
                  "QLabel { background: transparent; border: none; color: #bfa999; "
                  "font-size: 11px; }")
            : QStringLiteral(
                  "QLabel { background: transparent; border: none; color: #f2e6d6; "
                  "font-size: 11px; }"));
    clay->addWidget(text_lbl);

    if (is_long) {
      auto* more_btn = new QPushButton(QStringLiteral("Show full decision…"), card);
      more_btn->setCursor(Qt::PointingHandCursor);
      more_btn->setCheckable(true);
      more_btn->setStyleSheet(
          "QPushButton { background: transparent; border: none; color: #d6b26f; "
          "font-size: 10px; font-weight: bold; text-align: left; padding: 0px; }"
          "QPushButton:hover { color: #f6d37b; }");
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
        chip_row->setSpacing(4);
        for (size_t j = i; j < std::min(i + kPerRow, show_n); ++j) {
          const std::string& eid = d.entity_ids[j];
          const QString eid_q = QString::fromStdString(eid);
          const QString label = display_label_for_entity(eid);
          auto* chip = new QPushButton(elide_text(label, 18), card);
          chip->setCursor(Qt::PointingHandCursor);
          chip->setToolTip(QStringLiteral("Jump to entity: %1 (%2)").arg(label, eid_q));
          chip->setStyleSheet(entity_chip_style());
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
        extra_lbl->setStyleSheet(
            "QLabel { background: transparent; border: none; color: #9e8a78; font-size: 10px; }");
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
        jump->setStyleSheet(
            "QPushButton { background: transparent; border: none; color: #f09e94; "
            "font-family: monospace; font-size: 10px; text-align: left; padding: 0px; }"
            "QPushButton:hover { color: #ffd0ca; }");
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
        jump->setStyleSheet(
            "QPushButton { background: transparent; border: none; color: #e8be74; "
            "font-family: monospace; font-size: 10px; text-align: left; padding: 0px; }"
            "QPushButton:hover { color: #ffe0a3; }");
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
    src_lbl->setStyleSheet(
        "QLabel { background: transparent; border: none; color: #8c7868; "
        "font-family: monospace; font-size: 10px; }");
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
    more_page->setStyleSheet(
        "QPushButton { background: #261a14; color: #f6d37b; border: 1px solid #6b522c; "
        "border-radius: 7px; padding: 6px 10px; font-size: 11px; font-weight: bold; }"
        "QPushButton:hover { background: #3a2b12; border-color: #e5b254; }");
    connect(more_page, &QPushButton::clicked, this, [this]() {
      render_limit_ += kRenderPageStep;
      rebuild_cards();
    });
    cards_layout_->addWidget(more_page);
  }

  cards_layout_->addStretch(1);
}

}  // namespace rp::dashboard::atlas_shell
