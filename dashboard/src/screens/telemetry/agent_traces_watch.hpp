#pragma once

// Compact always-visible pinned agent watch strip mounted in Command Telemetry's header
// above the tab bar (AGENT-TELEMETRY-V1 v1.1 polish). Stays visible while switching tabs,
// collapses when 0 agents are pinned, and provides one-click Jump and Open Output actions.

#include <QFrame>
#include <QHBoxLayout>
#include <QPushButton>
#include <QWidget>

#include <string>
#include <vector>

#include "agent_traces_model.hpp"

namespace rp::dashboard::telemetry {

class PinnedAgentWatchStrip : public QFrame {
  Q_OBJECT

 public:
  explicit PinnedAgentWatchStrip(QWidget* parent = nullptr);

  void set_tiles(const std::vector<PinnedWatchTile>& tiles);
  const std::vector<PinnedWatchTile>& tiles() const { return tiles_; }
  int tile_count() const { return static_cast<int>(tiles_.size()); }

  // Test & inspection accessors.
  QPushButton* jump_button_for(const std::string& agent) const;
  QPushButton* open_button_for(const std::string& agent) const;
  QPushButton* unpin_button_for(const std::string& agent) const;

 signals:
  void jump_requested(const QString& agent, const QString& session_id);
  void open_output_requested(const QString& agent, const QString& output_path,
                             const QString& artifact_path);
  void unpin_requested(const QString& agent);

 private:
  void rebuild();

  QHBoxLayout* row_layout_ = nullptr;
  std::vector<PinnedWatchTile> tiles_;
};

}  // namespace rp::dashboard::telemetry
