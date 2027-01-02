#pragma once

// Qt 6 Widgets Whiteboard screen: #Whiteboard notes as a spatial canvas of
// note cards and typed relations. Persists through /ca/whiteboard.

#include <QListWidget>
#include <QRadioButton>
#include <QStackedWidget>
#include <QString>
#include <QWidget>
#include <QByteArray>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "screens/whiteboard/whiteboard_core.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidgetItem;
class QPushButton;
class QTimer;

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::whiteboard {

class WhiteboardCanvas;

class WhiteboardWidget : public QWidget {
  Q_OBJECT

 public:
  explicit WhiteboardWidget(QWidget* parent = nullptr);
  ~WhiteboardWidget() override;

  void set_api(rp::dashboard::ApiClient* api);
  void set_navigate(std::function<void(const rp::dashboard::NavigationRequest&)> navigate);
  void reload();
  void open_board(const std::string& board_id);

  // Offline tests inject a board and a snapshot without the network.
  void set_boards(const std::vector<NoteSummary>& boards);
  void show_board(const NoteRecord& board, const Snapshot& snap,
                  const std::map<std::string, NoteRecord>& notes = {});
  void set_hits(const std::vector<NoteHit>& hits);
  void set_relation_kind(RelationKind kind);
  RelationKind relation_kind() const { return canvas_model_.kind; }
  const BoardCanvas& model() const { return canvas_model_; }
  BoardCanvas& model() { return canvas_model_; }
  WhiteboardCanvas* view() const { return view_; }
  QWidget* picker() const { return picker_; }
  QWidget* board_page() const { return board_page_; }
  const CardOpenTarget& last_open() const { return last_open_; }
  const std::string& status_text() const { return status_text_; }
  void simulate_title_open(const std::string& shape_id);
  void simulate_arrow(const std::string& from_shape, const std::string& to_shape);
  void simulate_drop(const NoteHit& hit, double x, double y);
  QByteArray render_export(const QString& format) const;
  int picker_count() const;
  void flush_layout();

  // Detached board windows. Closing a window does not delete the board.
  void open_detached_board(const std::string& board_id);
  QWidget* detached_board_window(const std::string& board_id) const;
  int detached_window_count() const;
  void set_allow_detach(bool allow) { allow_detach_ = allow; }

  // Test hook: when set, drop uses this slug (empty = none) and skips the dialog.
  void set_drop_anchor_choice(std::optional<std::string> choice);

 private:
  void build_ui();
  void show_picker();
  void persist_layout();
  void export_board(const QString& format);
  void search_notes(const QString& query);
  void add_hit_as_card(const NoteHit& hit, double x, double y);
  void drop_hit_as_card(const NoteHit& hit, double x, double y);
  void finish_drop(const NoteRecord& note,
                   const std::vector<std::pair<std::string, std::string>>& anchors, double x,
                   double y);
  std::optional<std::string> pick_drop_anchor(
      const std::vector<std::pair<std::string, std::string>>& anchors);
  void place_card(const NoteRecord& note, double x, double y, const std::string& anchor,
                  const std::string& excerpt);
  void open_card(const std::string& shape_id);
  void write_relation(const RelationWrite& write);
  void remember_detached(const std::string& board_id, QWidget* window);

  rp::dashboard::ApiClient* api_ = nullptr;
  std::function<void(const rp::dashboard::NavigationRequest&)> navigate_;
  BoardCanvas canvas_model_;
  std::map<std::string, NoteRecord> notes_;
  std::vector<NoteSummary> boards_;
  std::vector<NoteSummary> projects_;
  NoteRecord board_;
  CardOpenTarget last_open_;
  std::string status_text_;
  std::map<std::string, ArrowRecord> last_arrows_;
  LayoutSaver saver_;
  QTimer* save_timer_ = nullptr;

  QStackedWidget* stack_ = nullptr;
  QWidget* picker_ = nullptr;
  QWidget* board_page_ = nullptr;
  QListWidget* board_list_ = nullptr;
  QLineEdit* new_title_ = nullptr;
  QLabel* title_label_ = nullptr;
  QComboBox* concerns_ = nullptr;
  QRadioButton* related_radio_ = nullptr;
  QRadioButton* concerns_radio_ = nullptr;
  QRadioButton* unblock_radio_ = nullptr;
  QLineEdit* search_edit_ = nullptr;
  QListWidget* hits_list_ = nullptr;
  WhiteboardCanvas* view_ = nullptr;
  QLabel* status_label_ = nullptr;
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  bool allow_detach_ = true;
  std::optional<std::string> drop_anchor_choice_;
  std::map<std::string, QWidget*> detached_windows_;
};

class WhiteboardScreen : public rp::dashboard::Screen {
 public:
  explicit WhiteboardScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;
  void on_deactivated() override;

 private:
  WhiteboardWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::whiteboard
