#pragma once

// The Atlas "Timeline" drawer tab: a read-only list of the lore bible's backstory events from
// GET /lore/timeline, with a way to the source line and to the first entity an event names.

#include <QString>
#include <QWidget>

#include <cstdint>
#include <string>

#include "screens/atlas/shell/atlas_timeline_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

class QLabel;
class QListWidget;
class QPushButton;

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::atlas_shell {

class AtlasTimelinePanel : public QWidget {
  Q_OBJECT

 public:
  explicit AtlasTimelinePanel(QWidget* parent = nullptr);

  void set_api_client(rp::dashboard::ApiClient* api);
  void set_search_query(const QString& query);
  void refresh();
  void ensure_loaded();

  // For offline tests.
  bool load_timeline_json(const std::string& json_text, std::string* error_out = nullptr);

  bool loaded_once() const { return loaded_once_; }
  int shown_events_count() const { return shown_; }
  QString summary_text() const;

 signals:
  void entity_selected(const QString& id);
  void open_source_requested(const QString& file_rel, const QString& anchor, int line);

 private:
  void rebuild();
  const TimelineEvent* current_event() const;
  void sync_buttons();

  rp::dashboard::ApiClient* api_ = nullptr;
  LoreTimeline timeline_;
  QString query_;
  bool loaded_once_ = false;
  uint64_t fetch_generation_ = 0;
  int shown_ = 0;

  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QLabel* summary_ = nullptr;
  QListWidget* list_ = nullptr;
  QPushButton* source_btn_ = nullptr;
  QPushButton* entity_btn_ = nullptr;
};

}  // namespace rp::dashboard::atlas_shell
