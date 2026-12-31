#include "lore_editor_screen.hpp"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::lore_editor {

namespace {

QJsonObject payload_object(const json_lite::Value& payload) {
  return QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8())
      .object();
}

}  // namespace

LoreEditorWidget::LoreEditorWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void LoreEditorWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  notice_ = new QLabel(
      QStringLiteral("Hand-written atlas only. Type every entry and every manual link. "
                     "The check flags contradictions and never rewrites an entry."),
      this);
  notice_->setObjectName(QStringLiteral("loreEditorNotice"));
  notice_->setWordWrap(true);
  layout->addWidget(notice_);

  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("loreEditorError"));
  layout->addWidget(error_label_);

  auto* reload_btn = new QPushButton(QStringLiteral("Reload atlas store"), this);
  reload_btn->setObjectName(QStringLiteral("loreEditorReload"));
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  layout->addWidget(reload_btn);

  layout->addWidget(new QLabel(QStringLiteral("Atlas entry (you type this)"), this));
  entry_id_ = new QLineEdit(this);
  entry_id_->setObjectName(QStringLiteral("loreEditorEntryId"));
  entry_id_->setPlaceholderText(QStringLiteral("id, e.g. harbour"));
  entry_title_ = new QLineEdit(this);
  entry_title_->setObjectName(QStringLiteral("loreEditorEntryTitle"));
  entry_title_->setPlaceholderText(QStringLiteral("title"));
  entry_body_ = new QPlainTextEdit(this);
  entry_body_->setObjectName(QStringLiteral("loreEditorEntryBody"));
  entry_body_->setPlaceholderText(
      QStringLiteral("Write the entry. Optional claim line: claim: harbour.region = north"));
  auto* save_entry_btn = new QPushButton(QStringLiteral("Save typed entry"), this);
  save_entry_btn->setObjectName(QStringLiteral("loreEditorSaveEntry"));
  connect(save_entry_btn, &QPushButton::clicked, this, [this] { save_entry(); });
  layout->addWidget(entry_id_);
  layout->addWidget(entry_title_);
  layout->addWidget(entry_body_);
  layout->addWidget(save_entry_btn);

  layout->addWidget(new QLabel(QStringLiteral("Manual link (you type this)"), this));
  link_from_ = new QLineEdit(this);
  link_from_->setObjectName(QStringLiteral("loreEditorLinkFrom"));
  link_from_->setPlaceholderText(QStringLiteral("from id"));
  link_to_ = new QLineEdit(this);
  link_to_->setObjectName(QStringLiteral("loreEditorLinkTo"));
  link_to_->setPlaceholderText(QStringLiteral("to id"));
  link_relation_ = new QLineEdit(this);
  link_relation_->setObjectName(QStringLiteral("loreEditorLinkRelation"));
  link_relation_->setPlaceholderText(QStringLiteral("relation, e.g. allied_with"));
  link_note_ = new QLineEdit(this);
  link_note_->setObjectName(QStringLiteral("loreEditorLinkNote"));
  link_note_->setPlaceholderText(QStringLiteral("note"));
  auto* save_link_btn = new QPushButton(QStringLiteral("Save typed link"), this);
  save_link_btn->setObjectName(QStringLiteral("loreEditorSaveLink"));
  connect(save_link_btn, &QPushButton::clicked, this, [this] { save_link(); });
  layout->addWidget(link_from_);
  layout->addWidget(link_to_);
  layout->addWidget(link_relation_);
  layout->addWidget(link_note_);
  layout->addWidget(save_link_btn);

  auto* check_btn = new QPushButton(QStringLiteral("Flag contradictions"), this);
  check_btn->setObjectName(QStringLiteral("loreEditorCheck"));
  connect(check_btn, &QPushButton::clicked, this, [this] { run_check(); });
  layout->addWidget(check_btn);

  form_message_ = new QLabel(this);
  form_message_->setObjectName(QStringLiteral("loreEditorFormMessage"));
  layout->addWidget(form_message_);

  entries_table_ = new QTableWidget(0, 3, this);
  entries_table_->setObjectName(QStringLiteral("loreEditorEntries"));
  entries_table_->setHorizontalHeaderLabels({QStringLiteral("Id"), QStringLiteral("Title"),
                                             QStringLiteral("Body")});
  entries_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(entries_table_);

  links_table_ = new QTableWidget(0, 4, this);
  links_table_->setObjectName(QStringLiteral("loreEditorLinks"));
  links_table_->setHorizontalHeaderLabels({QStringLiteral("From"), QStringLiteral("To"),
                                           QStringLiteral("Relation"), QStringLiteral("Note")});
  links_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(links_table_);

  flags_table_ = new QTableWidget(0, 2, this);
  flags_table_->setObjectName(QStringLiteral("loreEditorFlags"));
  flags_table_->setHorizontalHeaderLabels({QStringLiteral("Kind"), QStringLiteral("Detail")});
  flags_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(flags_table_);
}

void LoreEditorWidget::set_api(ApiClient* api) { api_ = api; }

void LoreEditorWidget::apply_reply(const std::string& json, const char* fail_prefix) {
  rp::dashboard::json_lite::Value root;
  if (!rp::dashboard::json_lite::parse(json, root)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": invalid JSON"));
    return;
  }
  Store store;
  if (!parse_store(root, store)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": unexpected shape"));
    return;
  }
  error_label_->clear();
  set_store(store);
}

void LoreEditorWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading the hand-written atlas…"));
  ++in_flight_;
  api_->get_json("/lore-editor", [this](const ApiResponse& resp) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty()
                                   ? QStringLiteral("Cannot reach the control server")
                                   : resp.error);
      error_label_->setText(QStringLiteral("lore editor failed: ") + resp.error);
      return;
    }
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "lore editor");
  });
#endif
}

void LoreEditorWidget::save_entry() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_entry_payload(entry_id_->text().toStdString(),
                                           entry_title_->text().toStdString(),
                                           entry_body_->toPlainText().toStdString());
  api_->post_json("/lore-editor/entries", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("entry failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Typed entry saved. Nothing was auto-written."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "entry");
  });
#endif
}

void LoreEditorWidget::save_link() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_link_payload(link_from_->text().toStdString(),
                                          link_to_->text().toStdString(),
                                          link_relation_->text().toStdString(),
                                          link_note_->text().toStdString());
  api_->post_json("/lore-editor/links", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("link failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Typed link saved. Nothing was auto-written."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "link");
  });
#endif
}

void LoreEditorWidget::run_check() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->post_json("/lore-editor/check", QJsonObject{}, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("check failed: ") + resp.error);
      return;
    }
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "check");
    form_message_->setText(
        QStringLiteral("Contradiction check finished. Entries were not rewritten."));
  });
#endif
}

void LoreEditorWidget::set_store(const Store& store) {
  store_ = store;
  loaded_ = true;
  render();
}

void LoreEditorWidget::render() {
  if (!loaded_) return;
  if (!store_.notice.empty()) notice_->setText(QString::fromStdString(store_.notice));
  entries_table_->setRowCount(static_cast<int>(store_.entries.size()));
  for (int i = 0; i < static_cast<int>(store_.entries.size()); ++i) {
    const auto& row = store_.entries[i];
    entries_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(row.id)));
    entries_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.title)));
    entries_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(row.body)));
  }
  links_table_->setRowCount(static_cast<int>(store_.links.size()));
  for (int i = 0; i < static_cast<int>(store_.links.size()); ++i) {
    const auto& row = store_.links[i];
    links_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(row.from_id)));
    links_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.to_id)));
    links_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(row.relation)));
    links_table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(row.note)));
  }
  flags_table_->setRowCount(static_cast<int>(store_.flags.size()));
  for (int i = 0; i < static_cast<int>(store_.flags.size()); ++i) {
    const auto& row = store_.flags[i];
    flags_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(row.kind)));
    flags_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.detail)));
  }
}

LoreEditorScreen::LoreEditorScreen(QWidget* parent) { widget_ = new LoreEditorWidget(parent); }

rp::dashboard::ScreenDescriptor LoreEditorScreen::descriptor() const {
  return {"lore_editor", "Lore Editor", "Command & Telemetry",
          "Hand-written atlas entries and manual links; agents only flag contradictions"};
}

void LoreEditorScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void LoreEditorScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::lore_editor
