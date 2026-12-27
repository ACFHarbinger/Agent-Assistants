#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_open_questions_panel.hpp"

#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>

#include "screens/atlas/common/atlas_today.hpp"
#include "screens/atlas/shell/atlas_index_model.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

class QuestionRowFrame : public QFrame {
  Q_OBJECT

 public:
  explicit QuestionRowFrame(QWidget* parent = nullptr) : QFrame(parent) {
    setCursor(Qt::PointingHandCursor);
  }

 signals:
  void clicked();

 protected:
  void mouseReleaseEvent(QMouseEvent* ev) override {
    if (ev && ev->button() == Qt::LeftButton && rect().contains(ev->position().toPoint())) {
      emit clicked();
      ev->accept();
      return;
    }
    QFrame::mouseReleaseEvent(ev);
  }
};

QString marker_badge_style(const std::string& marker) {
  if (marker == "todo-overseer") {
    return QStringLiteral(
        "QLabel { background: #3c2312; color: #f7ba74; border: 1px solid #d98236; "
        "border-radius: 7px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
  }
  if (marker == "hypothesis") {
    return QStringLiteral(
        "QLabel { background: #152d36; color: #8ee2f7; border: 1px solid #48b6d4; "
        "border-radius: 7px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
  }
  if (marker == "open") {
    return QStringLiteral(
        "QLabel { background: #332712; color: #f6d37b; border: 1px solid #b58d3c; "
        "border-radius: 7px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
  }
  if (marker == "lint-gap") {
    return QStringLiteral(
        "QLabel { background: #361d24; color: #f2a7b8; border: 1px solid #a64b63; "
        "border-radius: 7px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
  }
  return QStringLiteral(
      "QLabel { background: #262038; color: #d2c4ff; border: 1px solid #6e5aa8; "
      "border-radius: 7px; padding: 1px 6px; font-size: 10px; font-weight: bold; }");
}

bool question_matches_query(const OpenQuestionGroup& g, const OpenQuestionEntry& q,
                            const QString& needle) {
  if (needle.isEmpty()) return true;
  if (QString::fromStdString(g.label).toLower().contains(needle) ||
      QString::fromStdString(g.id).toLower().contains(needle) ||
      QString::fromStdString(q.quote).toLower().contains(needle) ||
      QString::fromStdString(q.file).toLower().contains(needle) ||
      QString::fromStdString(q.anchor).toLower().contains(needle)) {
    return true;
  }
  for (const auto& m : q.markers) {
    if (QString::fromStdString(m).toLower().contains(needle) ||
        QString::fromStdString(format_marker_label(m)).toLower().contains(needle)) {
      return true;
    }
  }
  return false;
}

}  // namespace

AtlasOpenQuestionsPanel::AtlasOpenQuestionsPanel(QWidget* parent) : QWidget(parent) {
  build_ui();
}

void AtlasOpenQuestionsPanel::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_xs", {"0"});

  auto* hdr_bar = new QFrame(this);
  atlas::set_style(hdr_bar,
      "QFrame { background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm; }");
  auto* hlay = new QHBoxLayout(hdr_bar);
  ui::theme_gaps(hdr_bar, hlay, "space_sm", {"space_md", "space_xs"});

  header_label_ = new QLabel(QStringLiteral("Open Questions (0)"), hdr_bar);
  header_label_->setWordWrap(true);
  header_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  atlas::set_style(header_label_,
      "QLabel { background: transparent; border: none; color: @accent; font-weight: bold; "
      "font-size: @fs_caption; }");
  hlay->addWidget(header_label_, 1);

  show_all_btn_ = new QPushButton(QStringLiteral("Show all"), hdr_bar);
  show_all_btn_->setCursor(Qt::PointingHandCursor);
  atlas::set_style(show_all_btn_,
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; }");
  connect(show_all_btn_, &QPushButton::clicked, this, [this]() { clear_entity_focus(); });
  show_all_btn_->hide();
  hlay->addWidget(show_all_btn_);

  refresh_btn_ = new QPushButton(QStringLiteral("↻"), hdr_bar);
  refresh_btn_->setMinimumWidth(26);
  refresh_btn_->setCursor(Qt::PointingHandCursor);
  refresh_btn_->setToolTip(QStringLiteral("Reload /lore/open-questions"));
  atlas::set_style(refresh_btn_,
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xxs; font-weight: bold; }"
      "QPushButton:hover { color: @accent; border-color: @accent; }");
  connect(refresh_btn_, &QPushButton::clicked, this, [this]() { emit retry_requested(); });
  hlay->addWidget(refresh_btn_);
  root->addWidget(hdr_bar);

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this]() { emit retry_requested(); });
  root->addWidget(status_strip_);

  scroll_area_ = new QScrollArea(this);
  scroll_area_->setWidgetResizable(true);
  scroll_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  atlas::set_style(scroll_area_, "QScrollArea { background: transparent; border: none; }");

  cards_host_ = new QWidget(scroll_area_);
  cards_host_->setMinimumWidth(0);
  cards_layout_ = new QVBoxLayout(cards_host_);
  ui::theme_gaps(cards_host_, cards_layout_, "space_sm", {"0", "0", "space_xs", "space_md"});
  cards_layout_->addStretch(1);
  scroll_area_->setWidget(cards_host_);
  root->addWidget(scroll_area_, 1);
}

void AtlasOpenQuestionsPanel::set_reference_date_override(const QString& iso_yyyy_mm_dd) {
  ref_date_override_ = iso_yyyy_mm_dd.trimmed();
  if (has_report_) rebuild_cards();
}

QString AtlasOpenQuestionsPanel::effective_reference_date() const {
  if (!ref_date_override_.isEmpty()) return ref_date_override_;
  return atlas::today().toString(Qt::ISODate);
}

void AtlasOpenQuestionsPanel::set_loading(const QString& message) {
  status_strip_->set_loading(
      message.isEmpty() ? QStringLiteral("Loading open questions from /lore/open-questions…")
                        : message);
}

void AtlasOpenQuestionsPanel::set_error(const QString& message) {
  clear_cards();
  visible_group_count_ = 0;
  visible_question_row_count_ = 0;
  status_strip_->set_error(message);
  header_label_->setText(QStringLiteral("Open Questions — unavailable"));
}

void AtlasOpenQuestionsPanel::clear_report() {
  report_ = {};
  has_report_ = false;
  focused_group_id_.clear();
  expanded_groups_.clear();
  show_all_groups_.clear();
  show_all_btn_->hide();
  clear_cards();
  visible_group_count_ = 0;
  visible_question_row_count_ = 0;
  header_label_->setText(QStringLiteral("Open Questions (0)"));
}

void AtlasOpenQuestionsPanel::set_report(const OpenQuestionsReport& report) {
  report_ = report;
  has_report_ = true;

  // Expand the 3 oldest groups on first load for immediate scannability without heavy widget cost.
  if (expanded_groups_.isEmpty()) {
    const size_t initial_expand = std::min<size_t>(3, report_.groups.size());
    for (size_t i = 0; i < initial_expand; ++i) {
      expanded_groups_.insert(QString::fromStdString(report_.groups[i].id));
    }
  }
  rebuild_cards();
}

void AtlasOpenQuestionsPanel::set_search_query(const QString& query) {
  const QString norm = query.trimmed().toLower();
  if (search_query_ == norm) return;
  search_query_ = norm;
  if (has_report_) rebuild_cards();
}

void AtlasOpenQuestionsPanel::focus_entity_group(const QString& group_id) {
  focused_group_id_ = group_id.trimmed();
  if (!focused_group_id_.isEmpty()) {
    expanded_groups_.insert(focused_group_id_);
    show_all_groups_.insert(focused_group_id_);
  }
  if (has_report_) rebuild_cards();
  if (scroll_area_ && scroll_area_->verticalScrollBar()) {
    scroll_area_->verticalScrollBar()->setValue(0);
  }
}

void AtlasOpenQuestionsPanel::clear_entity_focus() {
  if (focused_group_id_.isEmpty()) return;
  focused_group_id_.clear();
  if (has_report_) rebuild_cards();
}

QString AtlasOpenQuestionsPanel::summary_text() const {
  return header_label_ ? header_label_->text() : QString();
}

void AtlasOpenQuestionsPanel::clear_cards() {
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

void AtlasOpenQuestionsPanel::rebuild_cards() {
  clear_cards();
  visible_group_count_ = 0;
  visible_question_row_count_ = 0;
  if (!cards_layout_ || !has_report_) return;

  const std::string ref_iso = effective_reference_date().toStdString();
  const bool has_focus = !focused_group_id_.isEmpty();
  show_all_btn_->setVisible(has_focus);

  int matched_questions = 0;
  QString focused_label;

  for (const auto& group : report_.groups) {
    const QString gid = QString::fromStdString(group.id);
    if (has_focus && gid.compare(focused_group_id_, Qt::CaseInsensitive) != 0) {
      continue;
    }

    std::vector<const OpenQuestionEntry*> matched;
    for (const auto& q : group.questions) {
      if (question_matches_query(group, q, search_query_)) {
        matched.push_back(&q);
      }
    }
    if (matched.empty()) continue;

    ++visible_group_count_;
    matched_questions += static_cast<int>(matched.size());
    if (has_focus && focused_label.isEmpty()) {
      focused_label = QString::fromStdString(group.label);
    }

    auto* group_card = new QFrame(cards_host_);
    atlas::set_style(group_card,
        "QFrame { background: @surface; border: 1px solid @border; border-radius: @radius_md; }");
    auto* glay = new QVBoxLayout(group_card);
    ui::theme_gaps(group_card, glay, "space_xs", {"space_md", "space_sm"});

    const bool expanded = has_focus || !search_query_.isEmpty() || expanded_groups_.contains(gid);
    const QString oldest_age = QString::fromStdString(format_question_age(group.oldest, ref_iso));
    const QString caret = expanded ? QStringLiteral("▾") : QStringLiteral("▸");
    const QString gtitle =
        QStringLiteral("%1 %2 — %3 open (oldest %4)")
            .arg(caret, QString::fromStdString(group.label), QString::number(matched.size()), oldest_age);

    auto* toggle_btn = new QPushButton(gtitle, group_card);
    toggle_btn->setCursor(Qt::PointingHandCursor);
    toggle_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    atlas::set_style(toggle_btn,
        "QPushButton { text-align: left; background: transparent; color: @accent; border: none; "
        "padding: @space_xxs @space_xxs; font-weight: bold; font-size: @fs_small; }"
        "QPushButton:hover { color: @accent; }");
    connect(toggle_btn, &QPushButton::clicked, this, [this, gid]() {
      if (expanded_groups_.contains(gid)) {
        expanded_groups_.remove(gid);
      } else {
        expanded_groups_.insert(gid);
      }
      rebuild_cards();
    });
    glay->addWidget(toggle_btn);

    if (expanded) {
      constexpr size_t kInitialPerGroup = 6;
      const bool show_all = show_all_groups_.contains(gid) || !search_query_.isEmpty();
      const size_t limit = show_all ? matched.size() : std::min(matched.size(), kInitialPerGroup);

      for (size_t i = 0; i < limit; ++i) {
        const auto& q = *matched[i];
        ++visible_question_row_count_;

        auto* row = new QuestionRowFrame(group_card);
        atlas::set_style(row,
            "QuestionRowFrame { background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm; }"
            "QuestionRowFrame:hover { background: @surface_hover; border-color: @accent; }");
        auto* rlay = new QVBoxLayout(row);
        ui::theme_gaps(row, rlay, "space_xs", {"space_sm", "space_xs"});

        // Top meta row: age pill + marker badges + Open Source button.
        auto* meta = new QHBoxLayout();
        ui::theme_gaps(row, meta, "space_xs");

        const QString age_str = QString::fromStdString(
            format_question_age(q.age.has_value() ? q.age->date : std::string(), ref_iso));
        auto* age_lbl = new QLabel(age_str, row);
        atlas::set_style(age_lbl,
            "QLabel { background: @surface_alt; color: @text; border: 1px solid @border; "
            "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-family: monospace; font-size: @fs_micro; "
            "font-weight: bold; }");
        if (q.age.has_value() && !q.age->date.empty()) {
          age_lbl->setToolTip(
              QStringLiteral("Introduced %1 (%2) — %3")
                  .arg(QString::fromStdString(q.age->date.substr(0, std::min<size_t>(10, q.age->date.size()))),
                       QString::fromStdString(q.age->commit),
                       QString::fromStdString(q.age->subject)));
        }
        meta->addWidget(age_lbl);

        const size_t max_badges = std::min<size_t>(2, q.markers.size());
        for (size_t mi = 0; mi < max_badges; ++mi) {
          const auto& mk = q.markers[mi];
          auto* mlbl = new QLabel(QString::fromStdString(format_marker_label(mk)), row);
          atlas::set_style(mlbl, marker_badge_style(mk));
          meta->addWidget(mlbl);
        }
        meta->addStretch(1);

        if (!q.file.empty()) {
          auto* open_btn = new QPushButton(QStringLiteral("Open Source"), row);
          open_btn->setCursor(Qt::PointingHandCursor);
          open_btn->setToolTip(
              q.line > 0
                  ? QStringLiteral("Open %1:%2 (read-only)").arg(QString::fromStdString(q.file), QString::number(q.line))
                  : QStringLiteral("Open %1 (read-only)").arg(QString::fromStdString(q.file)));
          atlas::set_style(open_btn,
              "QPushButton { background: @button_bg; color: @info; border: 1px solid @button_border; "
              "border-radius: @radius_sm; padding: @space_xxs @space_sm; font-size: @fs_micro; font-weight: bold; }"
              "QPushButton:hover { background: @button_hover; border-color: @accent; }");
          const QString f_q = QString::fromStdString(q.file);
          const QString a_q = QString::fromStdString(q.anchor);
          const QString qt_q = QString::fromStdString(q.quote);
          const int ln = q.line;
          connect(open_btn, &QPushButton::clicked, this, [this, f_q, a_q, qt_q, ln]() {
            emit open_source_requested(f_q, a_q, qt_q, ln);
          });
          meta->addWidget(open_btn);
        }
        rlay->addLayout(meta);

        // Quote text (cleaned of raw ** display markers, never mutating source).
        const QString clean_quote = QString::fromStdString(
            q.quote.empty() ? "?" : clean_lore_prose_for_display(q.quote));
        auto* q_lbl = new QLabel(clean_quote, row);
        q_lbl->setWordWrap(true);
        q_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        atlas::set_style(q_lbl,
            "QLabel { background: transparent; border: none; color: @text; font-size: @fs_caption; }");
        rlay->addWidget(q_lbl);

        // Compact muted file:line location line.
        if (!q.file.empty()) {
          const QString loc =
              q.line > 0
                  ? QStringLiteral("%1:%2%3")
                        .arg(QString::fromStdString(q.file), QString::number(q.line),
                             q.anchor.empty() ? QString()
                                              : QStringLiteral(" · ") + QString::fromStdString(q.anchor))
                  : QString::fromStdString(q.file);
          auto* loc_lbl = new QLabel(loc, row);
          loc_lbl->setWordWrap(true);
          loc_lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
          atlas::set_style(loc_lbl,
              "QLabel { background: transparent; border: none; color: @muted; "
              "font-family: monospace; font-size: @fs_micro; }");
          rlay->addWidget(loc_lbl);
        }

        const QString glabel_q = QString::fromStdString(group.label);
        const QString qanchor_q = QString::fromStdString(q.anchor);
        connect(row, &QuestionRowFrame::clicked, this, [this, gid, glabel_q, qanchor_q]() {
          emit question_row_clicked(gid, glabel_q, qanchor_q);
        });
        glay->addWidget(row);
      }

      if (matched.size() > limit) {
        const size_t remaining = matched.size() - limit;
        auto* more_btn = new QPushButton(
            QStringLiteral("Show %1 more in %2…")
                .arg(remaining)
                .arg(QString::fromStdString(group.label)),
            group_card);
        more_btn->setCursor(Qt::PointingHandCursor);
        atlas::set_style(more_btn,
            "QPushButton { text-align: left; background: @button_bg; color: @text_secondary; "
            "border: 1px solid @button_border; border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_caption; }"
            "QPushButton:hover { color: @accent; border-color: @accent; }");
        connect(more_btn, &QPushButton::clicked, this, [this, gid]() {
          show_all_groups_.insert(gid);
          rebuild_cards();
        });
        glay->addWidget(more_btn);
      }
    }

    cards_layout_->addWidget(group_card);
  }

  cards_layout_->addStretch(1);

  if (visible_group_count_ == 0) {
    if (has_focus) {
      header_label_->setText(QStringLiteral("Open Questions — 0 for %1").arg(focused_group_id_));
      status_strip_->set_empty(
          QStringLiteral("No open questions for %1").arg(focused_group_id_),
          QStringLiteral("Click Show all to browse open questions across the rest of the lore."));
    } else if (!search_query_.isEmpty()) {
      header_label_->setText(QStringLiteral("Open Questions (0 matching)"));
      status_strip_->set_empty(
          QStringLiteral("No open questions match \"%1\"").arg(search_query_),
          QStringLiteral("Clear the search bar to see all open questions."));
    } else {
      header_label_->setText(QStringLiteral("Open Questions (0)"));
      status_strip_->set_empty(
          QStringLiteral("No open questions recorded"),
          QStringLiteral("All lore docs and world_map entries are free of open-question markers."));
    }
  } else {
    status_strip_->clear();
    if (has_focus) {
      header_label_->setText(
          QStringLiteral("Open Questions: %1 (%2)")
              .arg(focused_label.isEmpty() ? focused_group_id_ : focused_label,
                   QString::number(matched_questions)));
    } else {
      header_label_->setText(
          QStringLiteral("Open Questions (%1 · %2 group%3)")
              .arg(matched_questions)
              .arg(visible_group_count_)
              .arg(visible_group_count_ == 1 ? QString() : QStringLiteral("s")));
    }
  }
}

}  // namespace rp::dashboard::atlas_shell

#include "atlas_open_questions_panel.moc"
