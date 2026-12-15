#pragma once

#include "research_journals_panel.hpp"
#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include "paper_briefing.hpp"
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "research_net.hpp"

namespace rp::dashboard::research {

namespace detail_research_journals_panel {


constexpr const char* kScreenId = "research";
constexpr int kRoleId = Qt::UserRole + 1;

inline QString qs(const std::string& s) { return QString::fromStdString(s); }

inline QString chip_style(StatusTone tone) {
  switch (tone) {
    case StatusTone::Active:
      return "background:#1e7d4f; color:white; border-radius:8px; padding:1px 8px; font-size:11px;";
    case StatusTone::Paused:
      return "background:#b7791f; color:white; border-radius:8px; padding:1px 8px; font-size:11px;";
    case StatusTone::Closed:
      return "background:#5a6478; color:white; border-radius:8px; padding:1px 8px; font-size:11px;";
    case StatusTone::Other: break;
  }
  return "background:#3d4b66; color:white; border-radius:8px; padding:1px 8px; font-size:11px;";
}

inline QColor tone_color(DeltaTone tone) {
  switch (tone) {
    case DeltaTone::Positive: return QColor("#26a65b");
    case DeltaTone::Negative: return QColor("#e0435e");
    default: return QColor();
  }
}

inline QColor highlight_color(RowHighlight h) {
  // Translucent so the tint reads on both the dark and the light theme.
  switch (h) {
    case RowHighlight::Keep: return QColor(38, 166, 91, 48);
    case RowHighlight::Candidate: return QColor(240, 173, 40, 56);
    case RowHighlight::Locked: return QColor(91, 120, 230, 64);
    case RowHighlight::None: break;
  }
  return QColor();
}

inline QString session_label(const JournalSession& s) {
  return qs(s.date) + " · " + qs(s.title);
}

inline std::string score_md(const ScoreCell& c) {
  if (!c.present) return "—";
  return c.text.empty() ? (c.value ? format_score(*c.value) : "—") : c.text;
}


}  // namespace detail_research_journals_panel

}  // namespace rp::dashboard::research
