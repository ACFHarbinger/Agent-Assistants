#include "editor_screen.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidgetItem>
#include <QMouseEvent>
#include <QPixmap>
#include <QTableWidgetItem>
#include <QTextCursor>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::editor {

EditorWidget::EditorWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void EditorWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload_lists(); });
  error_label_ = new QLabel(this);
  layout->addWidget(error_label_);

  tabs_ = new QTabWidget(this);
  auto* images = new QWidget(tabs_);
  auto* image_layout = new QVBoxLayout(images);

  auto* pick_row = new QHBoxLayout();
  job_box_ = new QComboBox(this);
  set_box_ = new QComboBox(this);
  pick_row->addWidget(new QLabel("Review job", this));
  pick_row->addWidget(job_box_, 1);
  pick_row->addWidget(new QLabel("Curation set", this));
  pick_row->addWidget(set_box_, 1);
  image_layout->addLayout(pick_row);

  images_table_ = new QTableWidget(0, 4, this);
  images_table_->setHorizontalHeaderLabels({"Name", "Bucket", "W", "H"});
  images_table_->horizontalHeader()->setStretchLastSection(true);
  image_layout->addWidget(images_table_);
  connect(images_table_, &QTableWidget::currentCellChanged, this, [this](int row, int) {
    if (row >= 0 && row < static_cast<int>(detail_.images.size())) {
      image_name_edit_->setText(QString::fromStdString(detail_.images[row].name));
    }
  });

  image_name_edit_ = new QLineEdit(this);
  image_name_edit_->setPlaceholderText("image name in the set");
  image_layout->addWidget(image_name_edit_);

  auto* crop_row = new QHBoxLayout();
  x_edit_ = new QLineEdit(this);
  y_edit_ = new QLineEdit(this);
  w_edit_ = new QLineEdit(this);
  h_edit_ = new QLineEdit(this);
  rotate_edit_ = new QLineEdit(this);
  for (auto* e : {x_edit_, y_edit_, w_edit_, h_edit_, rotate_edit_}) e->setMaximumWidth(80);
  crop_row->addWidget(new QLabel("x", this));
  crop_row->addWidget(x_edit_);
  crop_row->addWidget(new QLabel("y", this));
  crop_row->addWidget(y_edit_);
  crop_row->addWidget(new QLabel("w", this));
  crop_row->addWidget(w_edit_);
  crop_row->addWidget(new QLabel("h", this));
  crop_row->addWidget(h_edit_);
  crop_row->addWidget(new QLabel("rotate°", this));
  crop_row->addWidget(rotate_edit_);
  crop_row->addStretch();
  image_layout->addLayout(crop_row);

  auto* preset_row = new QHBoxLayout();
  auto add_preset = [&](const char* label, int64_t rw, int64_t rh) {
    auto* btn = new QPushButton(label, this);
    preset_row->addWidget(btn);
    connect(btn, &QPushButton::clicked, this, [this, rw, rh] {
      int64_t bw = 1024, bh = 1024;
      if (!detail_.images.empty()) {
        bw = detail_.images.front().width;
        bh = detail_.images.front().height;
      }
      set_crop_fields(aspect_preset(bw, bh, rw, rh));
    });
  };
  add_preset("1:1", 1, 1);
  add_preset("16:9", 16, 9);
  add_preset("9:16", 9, 16);
  add_preset("4:3", 4, 3);
  preset_row->addStretch();
  image_layout->addLayout(preset_row);

  auto* btn_row = new QHBoxLayout();
  auto* apply_btn = new QPushButton("Apply edit", this);
  auto* undo_btn = new QPushButton("Undo", this);
  btn_row->addWidget(apply_btn);
  btn_row->addWidget(undo_btn);
  btn_row->addStretch();
  image_layout->addLayout(btn_row);
  status_label_ = new QLabel(this);
  image_layout->addWidget(status_label_);

  preview_label_ = new QLabel("(no preview)", this);
  image_layout->addWidget(preview_label_);
  tabs_->addTab(images, "Images");

  auto* notes = new QWidget(tabs_);
  auto* notes_layout = new QHBoxLayout(notes);
  auto* list_col = new QVBoxLayout();
  notes_list_ = new QListWidget(notes);
  notes_list_->setObjectName("vaultNotesList");
  list_col->addWidget(new QLabel("Vault notes", notes));
  list_col->addWidget(notes_list_, 1);
  auto* new_btn = new QPushButton("New note", notes);
  auto* save_btn = new QPushButton("Save", notes);
  list_col->addWidget(new_btn);
  list_col->addWidget(save_btn);
  notes_layout->addLayout(list_col, 1);

  auto* edit_col = new QVBoxLayout();
  note_title_edit_ = new QLineEdit(notes);
  note_title_edit_->setPlaceholderText("Title");
  note_path_label_ = new QLabel(notes);
  note_path_label_->setStyleSheet("color: #8f9bb3;");
  note_body_edit_ = new QPlainTextEdit(notes);
  note_body_edit_->setPlaceholderText("Markdown with [[WikiLinks]] and $math$");
  note_body_edit_->installEventFilter(this);
  math_preview_ = new QTextBrowser(notes);
  math_preview_->setObjectName("mathPreview");
  math_preview_->setMaximumHeight(140);
  backlinks_list_ = new QListWidget(notes);
  backlinks_list_->setObjectName("backlinksList");
  backlinks_list_->setMaximumHeight(120);
  edit_col->addWidget(note_title_edit_);
  edit_col->addWidget(note_path_label_);
  edit_col->addWidget(note_body_edit_, 3);
  edit_col->addWidget(new QLabel("Math preview (KaTeX spans)", notes));
  edit_col->addWidget(math_preview_, 1);
  edit_col->addWidget(new QLabel("Backlinks", notes));
  edit_col->addWidget(backlinks_list_, 1);
  notes_layout->addLayout(edit_col, 3);
  tabs_->addTab(notes, "Notes");
  layout->addWidget(tabs_, 1);

  connect(notes_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row >= 0 && row < static_cast<int>(vault_notes_.size())) {
      open_note(vault_notes_[static_cast<size_t>(row)]);
    }
  });
  connect(new_btn, &QPushButton::clicked, this, [this] { create_new_note(); });
  connect(save_btn, &QPushButton::clicked, this, [this] { save_current_note(); });
  connect(note_body_edit_, &QPlainTextEdit::textChanged, this, [this] { refresh_preview(); });
  connect(backlinks_list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    if (!item) return;
    follow_wikilink(item->data(Qt::UserRole).toString().toStdString());
  });

  // The combo displays the set's name but carries its slug as item data: the
  // /sets/<key> routes (detail/edit/undo) all key by slug, and a display name
  // with spaces or capitals does not even match the route pattern (#256).
  connect(set_box_, &QComboBox::currentIndexChanged, this, [this](int index) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
    const QString id = set_box_->itemData(index).toString();
    if (api_ && !id.isEmpty()) {
      api_->get_json(QString::fromStdString("/sets/" + id.toStdString()), [this](const ApiResponse& resp) {
        if (!resp.ok) return;
        rp::dashboard::json_lite::Value root;
        if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
        ArtSetDetail d;
        if (parse_set_detail(root, d)) set_set_detail(d);
      });
    }
#endif
  });
  connect(apply_btn, &QPushButton::clicked, this, [this] { apply_edit(); });
  connect(undo_btn, &QPushButton::clicked, this, [this] { undo(); });
}

void EditorWidget::set_api(ApiClient* api) { api_ = api; }

void EditorWidget::set_navigate(std::function<void(const rp::dashboard::NavigationRequest&)> navigate) {
  navigate_ = std::move(navigate);
}

void EditorWidget::reload_lists() {
  load_vault_notes();
  status_strip_->set_loading(QStringLiteral("Loading jobs and curation sets…"));
  in_flight_ += 2;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json("/jobs", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      std::vector<Job> jobs;
      if (parse_jobs(root, jobs)) set_jobs(jobs);
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
  });
  api_->get_json("/sets", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      std::vector<ArtSet> sets;
      if (parse_sets(root, sets)) set_sets(sets);
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
  });
#endif
}

void EditorWidget::set_jobs(const std::vector<Job>& jobs) {
  jobs_ = jobs;
  job_box_->clear();
  job_box_->addItem("None");
  for (const auto& j : editable_jobs(jobs)) {
    job_box_->addItem(QString::fromStdString((j.asset_id.empty() ? j.workflow : j.asset_id) + " · " +
                                             j.id.substr(0, 8)));
  }
}

void EditorWidget::set_sets(const std::vector<ArtSet>& sets) {
  sets_ = sets;
  set_box_->clear();
  set_box_->addItem("None");
  for (const auto& s : sets) {
    // Display the name, key every request by the slug (#256).
    set_box_->addItem(QString::fromStdString(s.name), QString::fromStdString(s.id));
  }
}

std::string EditorWidget::current_set_id() const {
  const int index = set_box_->currentIndex();
  return index > 0 && index - 1 < static_cast<int>(sets_.size()) ? sets_[index - 1].id : "";
}

void EditorWidget::set_set_detail(const ArtSetDetail& detail) {
  detail_ = detail;
  images_table_->setRowCount(static_cast<int>(detail.images.size()));
  for (int i = 0; i < static_cast<int>(detail.images.size()); ++i) {
    const auto& im = detail.images[i];
    images_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(im.name)));
    images_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(im.bucket)));
    images_table_->setItem(i, 2, new QTableWidgetItem(QString::number(im.width)));
    images_table_->setItem(i, 3, new QTableWidgetItem(QString::number(im.height)));
  }
}

json_lite::Value EditorWidget::current_payload() const {
  return build_edit_payload(x_edit_->text().toStdString(), y_edit_->text().toStdString(),
                            w_edit_->text().toStdString(), h_edit_->text().toStdString(),
                            rotate_edit_->text().toStdString());
}

void EditorWidget::set_crop_fields(const Crop& c) {
  x_edit_->setText(QString::number(c.x));
  y_edit_->setText(QString::number(c.y));
  w_edit_->setText(QString::number(c.w));
  h_edit_->setText(QString::number(c.h));
}

void EditorWidget::apply_edit() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  // The combo lists editable jobs only, so map its index back through the
  // editable list.
  const auto editable = editable_jobs(jobs_);
  const std::string jid = job_box_->currentIndex() > 0 && job_box_->currentIndex() - 1 < static_cast<int>(editable.size())
                              ? editable[job_box_->currentIndex() - 1].id
                              : "";
  const std::string sid = current_set_id();
  QJsonObject obj = QJsonDocument::fromJson(
                        QString::fromStdString(json_lite::dump(current_payload())).toUtf8())
                        .object();
  const QString path = !jid.empty()
                           ? QString::fromStdString("/jobs/" + jid + "/edit")
                           : QString::fromStdString("/sets/" + sid + "/edit");
  if (path.endsWith("/edit") && (jid.empty() && sid.empty())) {
    error_label_->setText("pick a review job or a curation set first");
    return;
  }
  // The sets route keys the edit by image + bucket (jobs carry a single
  // current.png and take neither); without them the server rejects every
  // edit with "image name is not a png token" (#245).
  if (jid.empty() && !sid.empty()) {
    obj[QStringLiteral("image")] = image_name_edit_->text();
    const int row = images_table_->currentRow();
    if (QTableWidgetItem* bucket = images_table_->item(row, 1)) {
      obj[QStringLiteral("bucket")] = bucket->text();
    }
  }
  api_->post_json(path, obj, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty() ?
          QStringLiteral("Cannot reach the control server") : resp.error);
      error_label_->setText("edit failed: " + resp.error);
      return;
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    status_label_->setText("Edit applied.");
  });
#endif
}

void EditorWidget::undo() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto editable = editable_jobs(jobs_);
  const std::string jid = job_box_->currentIndex() > 0 && job_box_->currentIndex() - 1 < static_cast<int>(editable.size())
                              ? editable[job_box_->currentIndex() - 1].id
                              : "";
  const std::string sid = current_set_id();
  const QString path = !jid.empty() ? QString::fromStdString("/jobs/" + jid + "/undo")
                                    : QString::fromStdString("/sets/" + sid + "/undo");
  QJsonObject body;
  if (jid.empty() && !sid.empty()) {
    // Sets undo is keyed by image + bucket, like the edit.
    body[QStringLiteral("image")] = image_name_edit_->text();
    const int row = images_table_->currentRow();
    if (QTableWidgetItem* bucket = images_table_->item(row, 1)) {
      body[QStringLiteral("bucket")] = bucket->text();
    }
  }
  api_->post_json(path, body, [this](const ApiResponse& resp) {
    status_label_->setText(resp.ok ? "Undone." : "undo failed: " + resp.error);
  });
#endif
}

void EditorWidget::set_vault_notes(const std::vector<VaultNote>& notes) {
  vault_notes_ = notes;
  notes_list_->clear();
  for (const auto& note : vault_notes_) {
    auto* item = new QListWidgetItem(QString::fromStdString(note.title + "  " + note.path));
    item->setData(Qt::UserRole, QString::fromStdString(note.id));
    notes_list_->addItem(item);
  }
}

void EditorWidget::open_note(const VaultNote& note) {
  current_note_ = note;
  note_title_edit_->setText(QString::fromStdString(note.title));
  note_body_edit_->setPlainText(QString::fromStdString(note.body));
  note_path_label_->setText(QString::fromStdString(note.path));
  refresh_preview();
  refresh_backlinks();
  if (tabs_) tabs_->setCurrentIndex(1);
}

void EditorWidget::open_note_id(const std::string& id) {
  if (id.empty()) return;
  for (const auto& note : vault_notes_) {
    if (note.id == id || note.title == id) {
      open_note(note);
      return;
    }
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json(QString::fromStdString(vault_note_path(id)), [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      return;
    }
    VaultNote note;
    if (parse_vault_note(root, note)) open_note(note);
  });
#endif
}

void EditorWidget::show_notes_tab() {
  if (tabs_) tabs_->setCurrentIndex(1);
}

std::string EditorWidget::current_note_id() const { return current_note_.id; }

json_lite::Value EditorWidget::current_note_payload() const {
  return build_note_save_payload(note_title_edit_->text().toStdString(),
                                 note_body_edit_->toPlainText().toStdString(), current_note_.sha256);
}

std::string EditorWidget::preview_html() const {
  return math_preview_html(note_body_edit_ ? note_body_edit_->toPlainText().toStdString() : "");
}

void EditorWidget::refresh_preview() {
  if (!math_preview_) return;
  math_preview_->setHtml(QString::fromStdString(preview_html()));
}

void EditorWidget::refresh_backlinks() {
  if (!backlinks_list_) return;
  backlinks_list_->clear();
  for (const auto& link : backlinks_for(vault_notes_, current_note_.title)) {
    auto* item = new QListWidgetItem(QString::fromStdString(link.title));
    item->setData(Qt::UserRole, QString::fromStdString(link.id));
    backlinks_list_->addItem(item);
  }
}

void EditorWidget::follow_wikilink(const std::string& target) {
  if (target.empty()) return;
  for (const auto& note : vault_notes_) {
    if (note.id == target || note.title == target) {
      open_note(note);
      return;
    }
  }
}

bool EditorWidget::eventFilter(QObject* watched, QEvent* event) {
  if (watched == note_body_edit_ && event->type() == QEvent::MouseButtonRelease) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (mouse->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
      const QTextCursor cursor = note_body_edit_->cursorForPosition(mouse->pos());
      const int pos = cursor.position();
      const std::string body = note_body_edit_->toPlainText().toStdString();
      for (const auto& span : wikilink_ranges(body)) {
        if (pos >= static_cast<int>(span.start) && pos < static_cast<int>(span.end)) {
          follow_wikilink(span.target);
          return true;
        }
      }
    }
  }
  return QWidget::eventFilter(watched, event);
}

void EditorWidget::load_vault_notes() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json(QString::fromStdString(vault_notes_path()), [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      return;
    }
    std::vector<VaultNote> notes;
    if (parse_vault_notes(root, notes)) set_vault_notes(notes);
  });
#endif
}

void EditorWidget::save_current_note() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || current_note_.id.empty()) return;
  const auto payload = current_note_payload();
  QJsonObject obj =
      QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  api_->patch_json(QString::fromStdString(vault_note_path(current_note_.id)), obj,
                  [this](const ApiResponse& resp) {
                    if (!resp.ok) {
                      error_label_->setText("save failed: " + resp.error);
                      return;
                    }
                    rp::dashboard::json_lite::Value root;
                    if (rp::dashboard::json_lite::parse(
                            resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
                      VaultNote note;
                      if (parse_vault_note(root, note)) open_note(note);
                    }
                    load_vault_notes();
                    status_label_->setText("Note saved.");
                  });
#endif
}

void EditorWidget::create_new_note() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const std::string title = note_title_edit_->text().trimmed().isEmpty()
                                ? "Untitled"
                                : note_title_edit_->text().toStdString();
  const auto payload = build_note_create_payload(title, note_body_edit_->toPlainText().toStdString(), "");
  QJsonObject obj =
      QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  api_->post_json(QString::fromStdString(vault_notes_path()), obj, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      error_label_->setText("create failed: " + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      VaultNote note;
      if (parse_vault_note(root, note)) open_note(note);
    }
    load_vault_notes();
  });
#endif
}

EditorScreen::EditorScreen(QWidget* parent) { widget_ = new EditorWidget(parent); }

rp::dashboard::ScreenDescriptor EditorScreen::descriptor() const {
  return {"editor", "Editor", "Art Review",
          "Crop images or edit vault Markdown with wiki links, math, and backlinks"};
}

void EditorScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
  widget_->set_navigate(ctx.navigate);
}

void EditorScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  widget_->reload_lists();
  const auto note = request.params.find("note");
  if (note != request.params.end() && !note->second.empty()) {
    widget_->show_notes_tab();
    widget_->open_note_id(note->second);
  }
}

}  // namespace rp::dashboard::editor
