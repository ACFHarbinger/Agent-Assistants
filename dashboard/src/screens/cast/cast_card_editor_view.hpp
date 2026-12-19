#pragma once

// Schema-driven character card editor tab for the Cast screen.
// Loads the card index and JSON Schema from /cast/cards, opens individual cards
// from /cast/card, previews unified diffs via /cast/card/diff, and saves via
// /cast/card/save with optimistic sha256 locking.

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>
#include <utility>
#include <vector>

#include "screens/cast/cast_view_base.hpp"

class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace rp::dashboard::cast {

struct CardSummary {
  QString id;
  QString name;
  QString category;
  QString path;
  QString folder;
};

class CardEditorView : public ViewBase {
  Q_OBJECT

 public:
  explicit CardEditorView(QWidget* parent = nullptr);

  void set_selected(const QString& id) override;
  void reset_layout();

  // Populate the left-pane card index and schema from GET /cast/cards.
  void set_card_list(const std::vector<CardSummary>& cards, const QJsonObject& schema);
  void show_list_error(const QString& message);

  // Populate the right-pane editor from GET /cast/card.
  void set_card_document(const QString& path, const QString& id, const QString& sha256,
                         const QJsonObject& front_matter, const QJsonObject& schema);
  void show_card_error(const QString& message);

  // Results from POST /cast/card/diff and POST /cast/card/save.
  void show_diff_result(bool valid, const QStringList& errors, bool unchanged,
                        const QString& diff, const QString& current_sha256);
  // Ends the save in flight; false when its card is no longer the one shown.
  bool finish_save(const QString& path, const QString& new_sha256);
  void show_save_success(const QString& new_sha256, bool unchanged, const QString& diff);
  void show_save_invalid(const QString& message, const QStringList& errors);
  void show_save_conflict(const QString& message);
  void show_action_error(const QString& message);

  // Asks a yes/no question; tests replace the dialog.
  void set_confirm(std::function<bool(const QString&)> confirm) { confirm_ = std::move(confirm); }

  // Programmatic actions & accessors (also used by GUI tests).
  void select_card_by_path(const QString& path);
  void request_diff();
  void request_save();
  void revert_edits();

  QString current_path() const { return current_path_; }
  QString requested_path() const { return requested_path_; }  // the card being loaded, or shown
  QString current_id() const { return current_id_; }
  QString current_sha256() const { return current_sha256_; }
  bool is_dirty() const { return dirty_; }
  QJsonObject front_matter() const { return working_front_matter_; }
  QJsonObject schema() const { return schema_; }

  QLineEdit* filter_edit() const { return filter_edit_; }
  QTreeWidget* card_tree() const { return card_tree_; }
  QLabel* path_label() const { return path_label_; }
  QLabel* status_label() const { return status_label_; }
  QPushButton* diff_button() const { return diff_btn_; }
  QPushButton* save_button() const { return save_btn_; }
  QPushButton* revert_button() const { return revert_btn_; }
  QListWidget* error_list() const { return error_list_; }
  QPlainTextEdit* diff_viewer() const { return diff_viewer_; }
  QWidget* field_widget(const QString& dotted_path) const;
  QStringList field_paths() const;

 signals:
  void card_selected(const QString& path);
  void diff_requested(const QString& path, const QJsonObject& front_matter);
  void save_requested(const QString& path, const QJsonObject& front_matter,
                      const QString& expected_sha256);

 private:
  void build_ui();
  void rebuild_tree();
  void apply_filter();
  void rebuild_form();
  void add_section_fields(QVBoxLayout* parent_layout, const QString& title,
                          const QJsonObject& properties, const QStringList& required_keys,
                          const QStringList& prefix, const QStringList& preferred_order);
  QWidget* build_field_widget(const QStringList& path, const QJsonObject& field_schema,
                              bool required, const QJsonValue& current_value, bool present,
                              QWidget* parent);
  void set_field_value(const QStringList& path, const QJsonValue& value, bool remove_key = false);
  void mark_dirty();
  void update_actions();
  void open_card(const QString& path, const QString& id);
  void select_tree_item(const QString& path);
  void reload_card();
  void reload_after_conflict(const QString& notice);
  void disarm_save();
  void set_status(const QString& text);
  void set_errors(const QStringList& errors);
  void clear_errors();

  // Schema & JSON helpers.
  QJsonObject resolve_schema(const QJsonObject& node, int depth = 0) const;
  static QJsonValue value_at(const QJsonObject& root, const QStringList& path, bool* found);
  static void set_value_at(QJsonObject& root, const QStringList& path, const QJsonValue& value,
                           bool remove_key);

  std::vector<CardSummary> cards_;
  QJsonObject schema_;
  QJsonObject defs_;

  QString current_path_;
  QString current_id_;
  QString current_sha256_;
  QJsonObject original_front_matter_;
  QJsonObject working_front_matter_;
  QString selected_id_;
  bool dirty_ = false;
  bool loading_form_ = false;

  std::function<bool(const QString&)> confirm_;
  QString requested_path_;
  QString notice_;  // shown again once the reload that follows a conflict lands
  // Save is two steps: the first asks for the diff, the second writes what was reviewed.
  bool review_requested_ = false;
  QString reviewed_sha256_;  // set while a reviewed save waits to be confirmed
  QJsonObject diff_front_matter_;
  // The save in flight.
  QString saving_path_;
  QJsonObject sent_front_matter_;
  int document_load_ = 0;
  int saving_load_ = 0;

  QSplitter* h_splitter_ = nullptr;
  QSplitter* v_splitter_ = nullptr;
  QLineEdit* filter_edit_ = nullptr;
  QTreeWidget* card_tree_ = nullptr;
  QLabel* path_label_ = nullptr;
  QLabel* status_label_ = nullptr;
  QPushButton* diff_btn_ = nullptr;
  QPushButton* save_btn_ = nullptr;
  QPushButton* revert_btn_ = nullptr;
  QScrollArea* form_scroll_ = nullptr;
  QWidget* form_host_ = nullptr;
  QListWidget* error_list_ = nullptr;
  QPlainTextEdit* diff_viewer_ = nullptr;

  QHash<QString, QWidget*> field_widgets_;
  QMap<QString, QString> json_parse_errors_;
};

}  // namespace rp::dashboard::cast
