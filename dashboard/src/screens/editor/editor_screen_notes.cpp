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

}  // namespace rp::dashboard::editor
