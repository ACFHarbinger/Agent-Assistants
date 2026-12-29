#include "library_screen.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidgetItem>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::library {

LibraryWidget::LibraryWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  refresh_catalog_views();
  refresh_ledger_view();
}

void LibraryWidget::build_ui() {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);

  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* host = new QWidget(scroll);
  auto* root = new QVBoxLayout(host);
  ui::theme_gaps(host, root, "space_lg", {"space_lg"});

  auto* top = new QHBoxLayout();
  auto* subtitle = new QLabel("Checked-in workflows, prompt recipes, style block, custom nodes, and model ledger", host);
  ui::set_label_tone(subtitle, "muted");
  top->addWidget(subtitle);
  top->addStretch(1);
  auto* reload_btn = new QPushButton("Reload", host);
  top->addWidget(reload_btn);
  root->addLayout(top);

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  {
      auto* top_lay = qobject_cast<QVBoxLayout*>(layout());
      if (top_lay) top_lay->insertWidget(0, status_strip_);
  }
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });
  error_label_ = new QLabel(host);
  ui::set_label_tone(error_label_, "error");
  error_label_->setWordWrap(true);
  error_label_->hide();
  root->addWidget(error_label_);

  // 4 summary stat cards.
  auto* stats = new QGridLayout();
  auto make_stat = [&](int col, const QString& title, QLabel*& out_val) {
    auto* box = new QGroupBox(title, host);
    auto* bl = new QVBoxLayout(box);
    out_val = new QLabel("0", box);
    out_val->setStyleSheet("font-size: 16px; font-weight: bold;");
    bl->addWidget(out_val);
    stats->addWidget(box, 0, col);
  };
  make_stat(0, "Workflows", stat_workflows_);
  make_stat(1, "Prompt Recipes", stat_prompts_);
  make_stat(2, "Custom Nodes", stat_nodes_);
  make_stat(3, "Models on Disk", stat_models_);
  root->addLayout(stats);

  auto* vault_box = new QGroupBox("Vault notes", host);
  auto* vl = new QVBoxLayout(vault_box);
  vault_search_ = new QLineEdit(vault_box);
  vault_search_->setPlaceholderText("Filter notes by title or path…");
  vault_list_ = new QListWidget(vault_box);
  vault_list_->setObjectName("vaultNotesList");
  vault_list_->setMaximumHeight(180);
  vl->addWidget(vault_search_);
  vl->addWidget(vault_list_);
  root->addWidget(vault_box);
  connect(vault_search_, &QLineEdit::textChanged, this, [this] { refresh_vault_view(); });
  connect(vault_list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    if (!item || !navigate_) return;
    rp::dashboard::NavigationRequest req;
    req.screen_id = "editor";
    req.params["note"] = item->data(Qt::UserRole).toString().toStdString();
    navigate_(req);
  });

  // Style card.
  auto* style_box = new QGroupBox("Style", host);
  auto* stl = new QVBoxLayout(style_box);
  style_pos_ = new QLabel(style_box);
  style_pos_->setWordWrap(true);
  style_neg_ = new QLabel(style_box);
  style_neg_->setWordWrap(true);
  ui::set_label_tone(style_neg_, "muted");
  style_lora_ = new QLabel(style_box);
  ui::set_label_tone(style_lora_, "muted");
  stl->addWidget(style_pos_);
  stl->addWidget(style_neg_);
  stl->addWidget(style_lora_);
  root->addWidget(style_box);

  // Workflows & Prompts card with search + Issues-only filter.
  auto* wp_box = new QGroupBox("Workflows and prompts", host);
  auto* wpl = new QVBoxLayout(wp_box);
  auto* filter_row = new QHBoxLayout();
  search_edit_ = new QLineEdit(wp_box);
  search_edit_->setPlaceholderText("Search asset_id, workflow, target…");
  issues_only_check_ = new QCheckBox("Issues only", wp_box);
  sort_combo_ = new QComboBox(wp_box);
  sort_combo_->addItem("Default", "default");
  sort_combo_->addItem("Name (A–Z)", "name_asc");
  sort_combo_->addItem("Name (Z–A)", "name_desc");
  sort_combo_->addItem("Issues first", "issues_first");
  filter_row->addWidget(search_edit_, 1);
  filter_row->addWidget(issues_only_check_);
  filter_row->addWidget(new QLabel("Sort:", wp_box));
  filter_row->addWidget(sort_combo_);
  wpl->addLayout(filter_row);

  workflows_heading_ = new QLabel("<b>Workflows (0)</b>", wp_box);
  workflows_list_ = new QListWidget(wp_box);
  workflows_list_->setMaximumHeight(160);
  workflows_list_->setTextElideMode(Qt::ElideRight);
  workflows_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  prompts_heading_ = new QLabel("<b>Prompts (0)</b>", wp_box);
  prompts_list_ = new QListWidget(wp_box);
  prompts_list_->setMaximumHeight(220);
  prompts_list_->setTextElideMode(Qt::ElideRight);
  prompts_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  wpl->addWidget(workflows_heading_);
  wpl->addWidget(workflows_list_);
  wpl->addWidget(prompts_heading_);
  wpl->addWidget(prompts_list_);
  root->addWidget(wp_box);

  // Custom nodes card.
  auto* nodes_box = new QGroupBox("Custom nodes", host);
  auto* nl = new QVBoxLayout(nodes_box);
  nodes_list_ = new QListWidget(nodes_box);
  nodes_list_->setMaximumHeight(150);
  nodes_list_->setTextElideMode(Qt::ElideRight);
  nodes_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  nl->addWidget(nodes_list_);
  root->addWidget(nodes_box);

  // Model ledger card.
  auto* ledger_box = new QGroupBox("Model ledger", host);
  auto* ll = new QVBoxLayout(ledger_box);
  models_root_label_ = new QLabel("Hashing reads the whole file.", ledger_box);
  ui::set_label_tone(models_root_label_, "muted");
  hash_note_label_ = new QLabel(ledger_box);
  ui::set_label_tone(hash_note_label_, "ok");
  hash_note_label_->hide();

  ledger_table_ = new QTableWidget(0, 5, ledger_box);
  ledger_table_->setHorizontalHeaderLabels({"File", "Licence", "Size", "On disk", "Verify"});
  ledger_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int c = 1; c < 5; ++c) {
    ledger_table_->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
  }
  ledger_table_->verticalHeader()->setVisible(false);
  ledger_table_->verticalHeader()->setDefaultSectionSize(34);
  ledger_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  ledger_table_->setMinimumHeight(240);

  ll->addWidget(models_root_label_);
  ll->addWidget(hash_note_label_);
  ll->addWidget(ledger_table_);
  root->addWidget(ledger_box);

  scroll->setWidget(host);
  outer->addWidget(scroll);

  restoring_layout_ = true;
  {
    using rp::dashboard::common::LayoutStore;
    search_edit_->setText(LayoutStore::load_filter_string("library", "search", ""));
    issues_only_check_->setChecked(LayoutStore::load_filter_bool("library", "issues_only", false));
    const QString saved_sort = LayoutStore::load_sort_string("library", "order", "default");
    if (int idx = sort_combo_->findData(saved_sort); idx >= 0) {
      sort_combo_->setCurrentIndex(idx);
    }
  }
  restoring_layout_ = false;

  connect(reload_btn, &QPushButton::clicked, this, &LibraryWidget::reload);
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_string("library", "search", text);
    }
    refresh_catalog_views();
  });
  connect(issues_only_check_, &QCheckBox::toggled, this, [this](bool checked) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_bool("library", "issues_only", checked);
    }
    refresh_catalog_views();
  });
  connect(sort_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_sort_string("library", "order",
                                                           sort_combo_->currentData().toString());
    }
    refresh_catalog_views();
  });
}

void LibraryWidget::set_status_callback(std::function<void(const std::string&)> cb) {
  status_cb_ = std::move(cb);
}

void LibraryWidget::set_catalog(const CatalogData& catalog) {
  catalog_ = catalog;
  error_label_->hide();
  refresh_catalog_views();
  emit catalog_loaded(static_cast<int>(catalog_.workflows.size()),
                      static_cast<int>(catalog_.prompts.size()));
}

void LibraryWidget::set_ledger(const LedgerData& ledger) {
  ledger_ = ledger;
  error_label_->hide();
  refresh_ledger_view();
  emit ledger_loaded(static_cast<int>(ledger_.rows.size()));
}

void LibraryWidget::set_vault_notes(const std::vector<VaultNoteSummary>& notes) {
  vault_notes_ = notes;
  refresh_vault_view();
}

void LibraryWidget::set_navigate(std::function<void(const rp::dashboard::NavigationRequest&)> navigate) {
  navigate_ = std::move(navigate);
}

void LibraryWidget::refresh_vault_view() {
  if (!vault_list_) return;
  vault_list_->clear();
  const std::string q = vault_search_ ? vault_search_->text().toStdString() : std::string();
  for (const auto& note : filter_vault_notes(vault_notes_, q)) {
    const QString folder = QString::fromStdString(vault_folder_of(note.path));
    QString line = QString::fromStdString(note.title);
    if (!folder.isEmpty()) line += "  ·  " + folder;
    auto* item = new QListWidgetItem(line);
    item->setData(Qt::UserRole, QString::fromStdString(note.id));
    vault_list_->addItem(item);
  }
}

void LibraryWidget::reload() {
  const int generation = property("reloadGeneration").toInt() + 1;
  setProperty("reloadGeneration", generation);
  status_strip_->set_loading(QStringLiteral("Loading the library…"));
  ++in_flight_;
  ++in_flight_;
  error_label_->hide();
  load_vault_notes();

  api_.get("/catalog", [this, generation](const rp::dashboard::ApiResponse& cat_rep) {
    if (generation != property("reloadGeneration").toInt()) {
      if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      return;
    }
    const QByteArray& body = cat_rep.raw_body;
    const int st = cat_rep.status;
    if (cat_rep.ok) {
      CatalogData parsed;
      std::string err;
      if (parse_catalog_json(std::string_view(body.constData(), body.size()), parsed, &err)) {
        set_catalog(parsed);
        if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      } else {
        in_flight_ = 0;
        status_strip_->set_error(QString::fromStdString(err));
        error_label_->setText(QString::fromStdString(err));
        error_label_->show();
        emit error_occurred(QString::fromStdString(err));
      }
    } else {
      const QString msg = st > 0 ? QString("HTTP %1: %2").arg(st).arg(cat_rep.transport_error)
                                 : cat_rep.transport_error;
      in_flight_ = 0;
      status_strip_->set_error(msg);
      error_label_->setText(msg);
      error_label_->show();
      emit error_occurred(msg);
    }
  });

  api_.get("/ledger", [this, generation](const rp::dashboard::ApiResponse& led_rep) {
    if (generation != property("reloadGeneration").toInt()) {
      if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      return;
    }
    const QByteArray& body = led_rep.raw_body;
    const int st = led_rep.status;
    if (led_rep.ok) {
      LedgerData parsed;
      std::string err;
      if (parse_ledger_json(std::string_view(body.constData(), body.size()), parsed, &err)) {
        set_ledger(parsed);
        if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      } else {
        in_flight_ = 0;
        status_strip_->set_error(QString::fromStdString(err));
        error_label_->setText(QString::fromStdString(err));
        error_label_->show();
        emit error_occurred(QString::fromStdString(err));
      }
    } else {
      const QString msg = st > 0 ? QString("HTTP %1: %2").arg(st).arg(led_rep.transport_error)
                                 : led_rep.transport_error;
      in_flight_ = 0;
      status_strip_->set_error(msg);
      error_label_->setText(msg);
      error_label_->show();
      emit error_occurred(msg);
    }
  });
}

void LibraryWidget::reset_layout_state() {
  restoring_layout_ = true;
  {
    const QSignalBlocker b1(search_edit_);
    const QSignalBlocker b2(issues_only_check_);
    const QSignalBlocker b3(sort_combo_);
    search_edit_->clear();
    issues_only_check_->setChecked(false);
    sort_combo_->setCurrentIndex(0);
  }
  restoring_layout_ = false;
  refresh_catalog_views();
}

QString LibraryWidget::current_search_filter() const {
  return search_edit_ ? search_edit_->text() : QString();
}
bool LibraryWidget::current_issues_only() const {
  return issues_only_check_ && issues_only_check_->isChecked();
}
QString LibraryWidget::current_sort_order() const {
  return sort_combo_ ? sort_combo_->currentData().toString() : QStringLiteral("default");
}
void LibraryWidget::set_filters_and_sort(const QString& search, bool issues_only,
                                         const QString& sort_order) {
  search_edit_->setText(search);
  issues_only_check_->setChecked(issues_only);
  if (int idx = sort_combo_->findData(sort_order); idx >= 0) sort_combo_->setCurrentIndex(idx);
}

LibraryScreen::LibraryScreen(QWidget* parent) : widget_(new LibraryWidget(parent)) {}

rp::dashboard::ScreenDescriptor LibraryScreen::descriptor() const {
  return {"library", "Library", "Dataset & Models",
          "Vault notes, workflows, prompt recipes, style block, and model ledger"};
}

void LibraryScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api_client(ctx.api);
  widget_->set_navigate(ctx.navigate);
  if (ctx.set_status) {
    widget_->set_status_callback(ctx.set_status);
  }
}

void LibraryScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

std::vector<rp::dashboard::ScreenCommand> LibraryScreen::commands() {
  if (!widget_) return {};
  return {
      {"library.reload", "Reload Catalog & Model Ledger", "Library", "F5",
       "refresh workflows prompts ledger sha256",
       [this]() { if (widget_) widget_->reload(); }},
  };
}

void LibraryScreen::on_layout_reset() {
  if (widget_) widget_->reset_layout_state();
}

}  // namespace rp::dashboard::library
