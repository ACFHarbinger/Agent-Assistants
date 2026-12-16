#include "playtests_screen.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

#include "ui/frame/screen_status_strip.hpp"
#include "compare_view.hpp"
#include "net/api_client.hpp"
#include "media_panel.hpp"
#include "qt_json.hpp"
#include "telemetry_panel.hpp"

namespace rp::dashboard::playtests {

PlaytestsWidget::PlaytestsWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void PlaytestsWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  status_ = new rp::dashboard::common::ScreenStatusStrip(this);
  root->addWidget(status_);
  connect(status_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload_list(); });

  main_tabs_ = new QTabWidget(this);
  auto* split = new QSplitter(Qt::Horizontal, main_tabs_);
  split->addWidget(build_list_pane());
  split->addWidget(build_detail_pane());
  split->setStretchFactor(0, 2);
  split->setStretchFactor(1, 3);
  main_tabs_->addTab(split, tr("Sessions"));
  compare_ = new CompareView(main_tabs_);
  main_tabs_->addTab(compare_, tr("Compare"));
  root->addWidget(main_tabs_, 1);
  connect(main_tabs_, &QTabWidget::currentChanged, this, [this](int i) {
    if (i == 1) compare_->reload();
  });
  set_detail_enabled(false);
}

QWidget* PlaytestsWidget::build_list_pane() {
  auto* w = new QWidget(this);
  auto* l = new QVBoxLayout(w);
  auto* filters = new QHBoxLayout();
  f_build_ = new QLineEdit(w);
  f_build_->setPlaceholderText(tr("build"));
  f_proto_ = new QLineEdit(w);
  f_proto_->setPlaceholderText(tr("prototype"));
  f_tester_ = new QLineEdit(w);
  f_tester_->setPlaceholderText(tr("tester"));
  f_status_ = new QComboBox(w);
  f_status_->addItems({tr("any status"), "draft", "final"});
  for (QWidget* x : {static_cast<QWidget*>(f_build_), static_cast<QWidget*>(f_proto_),
                     static_cast<QWidget*>(f_tester_), static_cast<QWidget*>(f_status_)})
    filters->addWidget(x);
  l->addLayout(filters);

  auto* sort = new QHBoxLayout();
  sort->addWidget(new QLabel(tr("Sort"), w));
  f_sort_ = new QComboBox(w);
  f_sort_->addItem(tr("date"), "date");
  f_sort_->addItem(tr("score"), "score");
  f_order_ = new QComboBox(w);
  f_order_->addItem(tr("descending"), "desc");
  f_order_->addItem(tr("ascending"), "asc");
  sort->addWidget(f_sort_);
  sort->addWidget(f_order_);
  auto* refresh = new QPushButton(tr("Refresh"), w);
  auto* add = new QPushButton(tr("New session"), w);
  delete_btn_ = new QPushButton(tr("Delete"), w);
  delete_btn_->setEnabled(false);
  sort->addStretch();
  sort->addWidget(refresh);
  sort->addWidget(add);
  sort->addWidget(delete_btn_);
  l->addLayout(sort);

  table_ = new QTableWidget(0, 7, w);
  table_->setHorizontalHeaderLabels({tr("Date"), tr("Build"), tr("Tester"), tr("Proto"),
                                     tr("Status"), tr("Score"), tr("Media/Tel")});
  table_->horizontalHeader()->setStretchLastSection(true);
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  l->addWidget(table_, 1);
  count_label_ = new QLabel(w);
  l->addWidget(count_label_);

  connect(refresh, &QPushButton::clicked, this, [this] { reload_list(); });
  connect(add, &QPushButton::clicked, this, [this] { new_session(); });
  connect(delete_btn_, &QPushButton::clicked, this, [this] { delete_session(); });
  for (QLineEdit* e : {f_build_, f_proto_, f_tester_})
    connect(e, &QLineEdit::returnPressed, this, [this] { reload_list(); });
  for (QComboBox* c : {f_status_, f_sort_, f_order_})
    connect(c, &QComboBox::currentIndexChanged, this, [this] { reload_list(); });
  connect(table_, &QTableWidget::itemSelectionChanged, this, [this] {
    const auto rows = table_->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    const std::string id = table_->item(rows.first().row(), 0)->data(Qt::UserRole).toString().toStdString();
    if (id == current_id_) return;
    if (!confirm_leave()) {
      // restore previous selection
      for (int r = 0; r < table_->rowCount(); ++r) {
        if (table_->item(r, 0)->data(Qt::UserRole).toString().toStdString() == current_id_) {
          table_->blockSignals(true);
          table_->selectRow(r);
          table_->blockSignals(false);
          return;
        }
      }
      return;
    }
    open_session(id);
  });
  return w;
}

void PlaytestsWidget::set_api(rp::dashboard::ApiClient* api) {
  api_ = api;
  media_->set_api(api);
  telemetry_->set_api(api);
  compare_->set_api(api);
}

int PlaytestsWidget::row_count() const { return table_->rowCount(); }

void PlaytestsWidget::mark_dirty() {
  if (loading_form_) return;
  dirty_ = true;
  save_msg_->setStyleSheet(QString());
  save_msg_->setText(tr("Unsaved changes"));
}

void PlaytestsWidget::update_score_label(int i) {
  score_labels_[i]->setText(unset_[i]->isChecked() ? QStringLiteral("-")
                                                   : QString::number(sliders_[i]->value()));
}

void PlaytestsWidget::render_preview() { preview_->setMarkdown(notes_->toPlainText()); }

void PlaytestsWidget::set_detail_enabled(bool on) {
  detail_tabs_->setEnabled(on);
  save_btn_->setEnabled(on);
  delete_btn_->setEnabled(on);
}

PlaytestsScreen::PlaytestsScreen(QWidget* parent) { widget_ = new PlaytestsWidget(parent); }

rp::dashboard::ScreenDescriptor PlaytestsScreen::descriptor() const {
  return {"playtests", "Playtests", "Command & Telemetry",
          "Playtest sessions: notes, scores, media, telemetry, and build comparison"};
}

void PlaytestsScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void PlaytestsScreen::on_activated(const rp::dashboard::NavigationRequest&) {
  widget_->reload_list();
}

}  // namespace rp::dashboard::playtests
