// Qt 6 Widgets Search screen (#229).
#include "search_screen.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <functional>
#include <utility>

#include "ui/data/query_chips.hpp"
#include "ui/data/query_desk.hpp"

namespace rp::dashboard::search {

namespace query_chips = rp::dashboard::query_chips;
namespace query_desk = rp::dashboard::query_desk;


namespace {

const char* kSources[] = {"danbooru", "gelbooru", "reddit_booru"};

}  // namespace

SearchWidget::SearchWidget(QWidget* parent) : QWidget(parent) {
  settings_ = new QSettings(QApplication::organizationName(),
                            QApplication::applicationName() + QStringLiteral("-search"), this);
  build_ui();
  apply_role_ui();
  preview_debounce_.setSingleShot(true);
  preview_debounce_.setInterval(200);  // web debounce
  connect(&preview_debounce_, &QTimer::timeout, this, [this] { refresh_preview(); });
}

void SearchWidget::reload() {
  status_strip_->set_loading(QStringLiteral("Loading the catalog preview…"));
  ++in_flight_;
  load_presets();
  rebuild_presets_row();
  ++in_flight_;
  get_json(QStringLiteral("/health"), [this](const QByteArray& body) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    set_role(parse_session_role(QString::fromUtf8(body).toStdString()));
  });
  // The token check still expects this call. Role comes from /health, not /session.
  ++in_flight_;
  get_json(QStringLiteral("/session"), [this](const QByteArray&) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
  });
  refresh_preview();
}

void SearchWidget::set_role(const std::string& role) {
  role_ = role == "overseer" ? "overseer" : "partner";
  apply_role_ui();
}

void SearchWidget::apply_role_ui() {
  const bool partner = role_ == "partner";
  source_combo_->setEnabled(!partner);
  include_edit_->setEnabled(!partner);
  exclude_edit_->setEnabled(!partner);
  preset_label_edit_->setEnabled(!partner);
  rebuild_include_chips();
  rebuild_exclude_chips();
}

void SearchWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  root->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  auto* builder_card = new QFrame(this);
  builder_card->setFrameShape(QFrame::StyledPanel);
  auto* builder_layout = new QVBoxLayout(builder_card);
  builder_layout->addWidget(new QLabel(QStringLiteral("<b>Tag query</b>"), builder_card));
  auto* source_row = new QHBoxLayout();
  source_row->addWidget(new QLabel(QStringLiteral("Source"), builder_card));
  source_combo_ = new QComboBox(builder_card);
  for (const char* source : kSources) source_combo_->addItem(QString::fromLatin1(source));
  source_row->addWidget(source_combo_);
  source_row->addStretch(1);
  builder_layout->addLayout(source_row);

  auto* include_row = new QHBoxLayout();
  include_chips_host_ = new QWidget(builder_card);
  include_chips_host_->setLayout(new QHBoxLayout(include_chips_host_));
  include_chips_host_->layout()->setContentsMargins(0, 0, 0, 0);
  include_row->addWidget(new QLabel(QStringLiteral("Include tags"), builder_card));
  include_row->addWidget(include_chips_host_, /*stretch*/ 1);
  builder_layout->addLayout(include_row);
  auto* include_input_row = new QHBoxLayout();
  include_edit_ = new QLineEdit(builder_card);
  include_edit_->setPlaceholderText(QStringLiteral("Add include tag"));
  auto* include_add = new QPushButton(QStringLiteral("Add"), builder_card);
  include_input_row->addWidget(include_edit_, /*stretch*/ 1);
  include_input_row->addWidget(include_add);
  builder_layout->addLayout(include_input_row);

  auto* exclude_row = new QHBoxLayout();
  exclude_chips_host_ = new QWidget(builder_card);
  exclude_chips_host_->setLayout(new QHBoxLayout(exclude_chips_host_));
  exclude_chips_host_->layout()->setContentsMargins(0, 0, 0, 0);
  exclude_row->addWidget(new QLabel(QStringLiteral("Effective excludes"), builder_card));
  exclude_row->addWidget(exclude_chips_host_, /*stretch*/ 1);
  builder_layout->addLayout(exclude_row);
  auto* exclude_input_row = new QHBoxLayout();
  exclude_edit_ = new QLineEdit(builder_card);
  exclude_edit_->setPlaceholderText(QStringLiteral("Add job exclude"));
  auto* exclude_add = new QPushButton(QStringLiteral("Add"), builder_card);
  exclude_input_row->addWidget(exclude_edit_, /*stretch*/ 1);
  exclude_input_row->addWidget(exclude_add);
  builder_layout->addLayout(exclude_input_row);

  auto* filters_note = new QLabel(
      QStringLiteral("Banned tags (config/banned_tags.txt): ON — always unioned as exclusions; "
                     "not removable."),
      builder_card);
  filters_note->setWordWrap(true);
  builder_layout->addWidget(filters_note);

  presets_host_ = new QWidget(builder_card);
  presets_host_->setLayout(new QHBoxLayout(presets_host_));
  presets_host_->layout()->setContentsMargins(0, 0, 0, 0);
  builder_layout->addWidget(presets_host_);
  auto* preset_input_row = new QHBoxLayout();
  preset_label_edit_ = new QLineEdit(builder_card);
  preset_label_edit_->setPlaceholderText(QStringLiteral("Preset name"));
  auto* preset_save = new QPushButton(QStringLiteral("Save preset"), builder_card);
  auto* preset_reset = new QPushButton(QStringLiteral("Reset query"), builder_card);
  preset_input_row->addWidget(preset_label_edit_, /*stretch*/ 1);
  preset_input_row->addWidget(preset_save);
  preset_input_row->addWidget(preset_reset);
  builder_layout->addLayout(preset_input_row);

  auto* preview_row = new QHBoxLayout();
  preview_count_label_ = new QLabel(QStringLiteral("Preview count: —"), builder_card);
  show_effective_btn_ = new QPushButton(QStringLiteral("Show effective query"), builder_card);
  show_effective_btn_->setCheckable(true);
  auto* preview_refresh = new QPushButton(QStringLiteral("Refresh"), builder_card);
  preview_row->addWidget(preview_count_label_);
  preview_row->addWidget(show_effective_btn_);
  preview_row->addWidget(preview_refresh);
  preview_row->addStretch(1);
  builder_layout->addLayout(preview_row);
  preview_error_label_ = new QLabel(builder_card);
  preview_error_label_->setStyleSheet(QStringLiteral("color: #f7768e;"));
  preview_error_label_->setWordWrap(true);
  builder_layout->addWidget(preview_error_label_);
  auto add_metric = [builder_card, builder_layout](QLabel*& slot, const char* name, const QString& text) {
    slot = new QLabel(text, builder_card);
    slot->setObjectName(QString::fromLatin1(name));
    slot->setWordWrap(true);
    builder_layout->addWidget(slot);
  };
  add_metric(rate_label_, "desk-rate", QStringLiteral("Rate budget: unknown"));
  add_metric(paid_label_, "desk-paid", QStringLiteral("Paid tier: unknown"));
  add_metric(pass_label_, "desk-pass", QStringLiteral("Pass rate: —"));
  add_metric(hits_label_, "desk-hits", QStringLiteral("Character hits: none"));
  add_metric(samples_label_, "desk-samples", QStringLiteral("Preview samples: none"));
  effective_panel_ = new QWidget(builder_card);
  effective_panel_->setLayout(new QHBoxLayout(effective_panel_));
  effective_panel_->setVisible(false);
  builder_layout->addWidget(effective_panel_);
  root->addWidget(builder_card);

  auto* stubs = new QHBoxLayout();
  auto* nl_card = new QFrame(this);
  nl_card->setFrameShape(QFrame::StyledPanel);
  auto* nl_layout = new QVBoxLayout(nl_card);
  nl_layout->addWidget(new QLabel(QStringLiteral("<b>Natural language (stub)</b>"), nl_card));
  nl_layout->addWidget(
      new QLabel(QStringLiteral("LanceDB embeddings are not wired yet; text is not sent to a "
                                "model."),
                 nl_card));
  nl_edit_ = new QLineEdit(nl_card);
  nl_edit_->setPlaceholderText(QStringLiteral("Describe a scene…"));
  nl_layout->addWidget(nl_edit_);
  stubs->addWidget(nl_card);
  auto* graph_card = new QFrame(this);
  graph_card->setFrameShape(QFrame::StyledPanel);
  auto* graph_layout = new QVBoxLayout(graph_card);
  graph_layout->addWidget(new QLabel(QStringLiteral("<b>Graph neighbourhood</b>"), graph_card));
  graph_label_ = new QLabel(QStringLiteral("Graph neighbourhood: not ready"), graph_card);
  graph_label_->setObjectName(QStringLiteral("graph-neighbourhood"));
  graph_label_->setWordWrap(true);
  graph_layout->addWidget(graph_label_);
  stubs->addWidget(graph_card);
  root->addLayout(stubs);

  auto* results_card = new QFrame(this);
  results_card->setFrameShape(QFrame::StyledPanel);
  auto* results_layout = new QVBoxLayout(results_card);
  auto* results_row = new QHBoxLayout();
  auto* search_button = new QPushButton(QStringLiteral("Search catalog"), results_card);
  estimate_label_ = new QLabel(results_card);
  estimate_label_->setStyleSheet(QStringLiteral("color: #8a8078;"));
  results_row->addWidget(search_button);
  results_row->addWidget(estimate_label_, /*stretch*/ 1);
  results_layout->addLayout(results_row);
  hits_table_ = new QTableWidget(0, 3, results_card);
  hits_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Image"), QStringLiteral("SHA"), QStringLiteral("Tags")});
  hits_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  hits_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  hits_table_->setSortingEnabled(true);
  results_layout->addWidget(hits_table_);
  root->addWidget(results_card, /*stretch*/ 1);

  restore_query_state();

  connect(source_combo_, &QComboBox::currentTextChanged, this, [this](const QString& text) {
    source_ = text.toStdString();
    persist_query_state();
    schedule_preview();
  });
  connect(hits_table_->horizontalHeader(), &QHeaderView::sortIndicatorChanged, this,
          [this](int col, Qt::SortOrder order) {
            sort_column_ = col;
            sort_order_ = order;
            if (!restoring_layout_) {
              rp::dashboard::common::LayoutStore::save_sort_int("search", "column", col);
              rp::dashboard::common::LayoutStore::save_sort_string(
                  "search", "order",
                  order == Qt::DescendingOrder ? QStringLiteral("desc") : QStringLiteral("asc"));
            }
          });
  auto add_include = [this] {
    add_tag(false, include_edit_->text());
    include_edit_->clear();
  };
  auto add_exclude = [this] {
    add_tag(true, exclude_edit_->text());
    exclude_edit_->clear();
  };
  connect(include_add, &QPushButton::clicked, this, add_include);
  connect(include_edit_, &QLineEdit::returnPressed, this, add_include);
  connect(exclude_add, &QPushButton::clicked, this, add_exclude);
  connect(exclude_edit_, &QLineEdit::returnPressed, this, add_exclude);
  connect(preset_save, &QPushButton::clicked, this, [this] {
    const QString label = preset_label_edit_->text().trimmed();
    if (label.isEmpty() || role_ == "partner") return;
    SavedPreset preset;
    preset.id = QStringLiteral("preset-%1")
                    .arg(QDateTime::currentMSecsSinceEpoch())
                    .toStdString();
    preset.label = label.toStdString();
    preset.query = query_;
    preset.source = source_;
    presets_.push_back(preset);
    save_presets();
    preset_label_edit_->clear();
    rebuild_presets_row();
  });
  connect(preset_reset, &QPushButton::clicked, this, [this] {
    if (role_ == "partner") return;
    query_ = empty_query_draft();
    persist_query_state();
    rebuild_include_chips();
    rebuild_exclude_chips();
    schedule_preview();
  });
  connect(show_effective_btn_, &QPushButton::toggled, this, [this](bool on) {
    effective_panel_->setVisible(on);
    show_effective_btn_->setText(on ? QStringLiteral("Hide effective query")
                                    : QStringLiteral("Show effective query"));
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_bool("search", "show_effective", on);
    }
    if (on) rebuild_effective_panel();
  });
  connect(preview_refresh, &QPushButton::clicked, this, [this] { refresh_preview(); });
  connect(search_button, &QPushButton::clicked, this, [this] { run_search(); });
  connect(this, &SearchWidget::error_occurred, this, [this](const QString& msg) {
    preview_error_label_->setText(msg);
  });

  rebuild_include_chips();
  rebuild_exclude_chips();
}

void SearchWidget::add_tag(bool exclude, const QString& raw) {
  if (role_ == "partner") return;
  const std::string tag = normalize_tag_input(raw.toStdString());
  if (tag.empty() || std::all_of(tag.begin(), tag.end(),
                                 [](unsigned char c) { return std::isspace(c) != 0; }))
    return;
  if (exclude)
    query_.exclude.push_back(tag);
  else
    query_.include.push_back(tag);
  persist_query_state();
  if (exclude)
    rebuild_exclude_chips();
  else
    rebuild_include_chips();
  schedule_preview();
}

void SearchWidget::persist_query_state() {
  if (restoring_layout_) return;
  using rp::dashboard::common::LayoutStore;
  LayoutStore::save_filter_string("search", "source", QString::fromStdString(source_));
  QStringList inc;
  for (const auto& t : query_.include) inc << QString::fromStdString(t);
  QStringList exc;
  for (const auto& t : query_.exclude) exc << QString::fromStdString(t);
  LayoutStore::save_filter_list("search", "include", inc);
  LayoutStore::save_filter_list("search", "exclude", exc);
}

void SearchWidget::restore_query_state() {
  restoring_layout_ = true;
  using rp::dashboard::common::LayoutStore;
  const QString saved_src = LayoutStore::load_filter_string("search", "source", QStringLiteral("danbooru"));
  if (int idx = source_combo_->findText(saved_src); idx >= 0) {
    source_combo_->setCurrentIndex(idx);
    source_ = saved_src.toStdString();
  }
  query_.include.clear();
  for (const QString& t : LayoutStore::load_filter_list("search", "include")) {
    if (!t.trimmed().isEmpty()) query_.include.push_back(t.toStdString());
  }
  query_.exclude.clear();
  for (const QString& t : LayoutStore::load_filter_list("search", "exclude")) {
    if (!t.trimmed().isEmpty()) query_.exclude.push_back(t.toStdString());
  }
  const bool show_eff = LayoutStore::load_filter_bool("search", "show_effective", false);
  show_effective_btn_->setChecked(show_eff);
  effective_panel_->setVisible(show_eff);
  show_effective_btn_->setText(show_eff ? QStringLiteral("Hide effective query")
                                        : QStringLiteral("Show effective query"));

  sort_column_ = std::clamp(LayoutStore::load_sort_int("search", "column", 0), 0, 2);
  const QString ord = LayoutStore::load_sort_string("search", "order", QStringLiteral("asc"));
  sort_order_ = (ord == QStringLiteral("desc")) ? Qt::DescendingOrder : Qt::AscendingOrder;
  hits_table_->horizontalHeader()->setSortIndicator(sort_column_, sort_order_);
  restoring_layout_ = false;
}

void SearchWidget::reset_layout_state() {
  restoring_layout_ = true;
  {
    const QSignalBlocker b1(source_combo_);
    const QSignalBlocker b2(show_effective_btn_);
    source_combo_->setCurrentIndex(0);
    source_ = source_combo_->currentText().toStdString();
    show_effective_btn_->setChecked(false);
    show_effective_btn_->setText(QStringLiteral("Show effective query"));
    effective_panel_->setVisible(false);
  }
  query_ = empty_query_draft();
  sort_column_ = 0;
  sort_order_ = Qt::AscendingOrder;
  hits_table_->horizontalHeader()->setSortIndicator(sort_column_, sort_order_);
  restoring_layout_ = false;
  rebuild_include_chips();
  rebuild_exclude_chips();
}

void SearchWidget::set_source_and_tags(const QString& source, const QStringList& include_tags,
                                       const QStringList& exclude_tags) {
  if (int idx = source_combo_->findText(source); idx >= 0) {
    source_combo_->setCurrentIndex(idx);
  }
  query_.include.clear();
  for (const QString& t : include_tags) {
    const std::string norm = normalize_tag_input(t.toStdString());
    if (!norm.empty()) query_.include.push_back(norm);
  }
  query_.exclude.clear();
  for (const QString& t : exclude_tags) {
    const std::string norm = normalize_tag_input(t.toStdString());
    if (!norm.empty()) query_.exclude.push_back(norm);
  }
  persist_query_state();
  rebuild_include_chips();
  rebuild_exclude_chips();
}

void SearchWidget::set_hits_sort(int column, Qt::SortOrder order) {
  sort_column_ = std::clamp(column, 0, 2);
  sort_order_ = order;
  hits_table_->horizontalHeader()->setSortIndicator(sort_column_, sort_order_);
}

void SearchWidget::get_json(const QString& path, std::function<void(const QByteArray&)> on_ok) {
  api_.get(path, [this, path, on_ok = std::move(on_ok)](
                     const rp::dashboard::ApiResponse& reply) {
    const QByteArray& body = reply.raw_body;
    const int status = reply.status;
    if (status >= 200 && status < 300) {
      on_ok(body);
    } else {
      const QString msg = status > 0
          ? QStringLiteral("GET %1 failed (HTTP %2)").arg(path, QString::number(status))
          : QStringLiteral("Cannot reach the control server (%1)").arg(reply.transport_error);
      // A failed /health lookup stays partner. /session is unused for the role; a 4xx
      // there is expected while that route is absent. Connection-level failures and 5xx
      // must surface.
      if ((path == QStringLiteral("/health") || path == QStringLiteral("/session")) &&
          status > 0 && status < 500) {
        if (path == QStringLiteral("/health")) set_role("partner");
        if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      } else {
        if (path == QStringLiteral("/health")) set_role("partner");
        in_flight_ = 0;
        // Connection-level failures and 5xx paint the strip; plain 4xx on an
        // optional resource stays a local notice only (#252).
        if (status == 0 || status >= 500) status_strip_->set_error(msg);
        emit error_occurred(msg);
      }
    }
  });
}

void SearchWidget::post_json(const QString& path, const std::string& body,
                             std::function<void(const QByteArray&)> on_ok) {
  api_.post(
      path, QByteArray::fromStdString(body),
      [this, path, on_ok = std::move(on_ok)](const rp::dashboard::ApiResponse& reply) {
    const QByteArray& body_bytes = reply.raw_body;
    const int status = reply.status;
    if (status >= 200 && status < 300) {
      on_ok(body_bytes);
    } else {
      if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      const QString msg = status > 0
          ? QStringLiteral("POST %1 failed (HTTP %2)").arg(path, QString::number(status))
          : QStringLiteral("Cannot reach the control server (%1)").arg(reply.transport_error);
      if (status == 0 || status >= 500) status_strip_->set_error(msg);
      if (path == QStringLiteral("/pipeline/query/preview")) {
        preview_ = PreviewResponse{};
        preview_error_label_->setText(
            QStringLiteral("Query preview unavailable (HTTP %1). The counts, drop stats "
                           "and locked rules below are not current.")
                .arg(status));
        preview_count_label_->setText(QStringLiteral("Preview count: —"));
      } else {
        emit error_occurred(msg);
      }
    }
  });
}

SearchScreen::SearchScreen(QWidget* parent) : widget_(new SearchWidget(parent)) {}

rp::dashboard::ScreenDescriptor SearchScreen::descriptor() const {
  return {"search", "Search", "Dataset & Models",
          "Catalog SQL search sharing the crawl query builder and compile preview."};
}

void SearchScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api_client(ctx.api);
}

void SearchScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  (void)request;
  widget_->reload();
}

void SearchScreen::on_layout_reset() {
  if (widget_) widget_->reset_layout_state();
}

}  // namespace rp::dashboard::search
