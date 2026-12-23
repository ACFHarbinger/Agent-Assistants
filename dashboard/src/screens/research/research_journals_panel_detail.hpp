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
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::research {

namespace detail_research_journals_panel {


constexpr const char* kScreenId = "research";
constexpr int kRoleId = Qt::UserRole + 1;

inline QString qs(const std::string& s) { return QString::fromStdString(s); }

inline QString session_label(const JournalSession& s) {
  return qs(s.date) + " · " + qs(s.title);
}

inline std::string score_md(const ScoreCell& c) {
  if (!c.present) return "—";
  return c.text.empty() ? (c.value ? format_score(*c.value) : "—") : c.text;
}


}  // namespace detail_research_journals_panel

}  // namespace rp::dashboard::research
