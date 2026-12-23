#pragma once

#include "research_insights_panels.hpp"
#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include "research_net.hpp"
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::research {

namespace detail_research_insights_panels {


constexpr int kRoleName = Qt::UserRole + 1;
constexpr int kPollMs = 2000;

inline QString qs(const std::string& s) { return QString::fromStdString(s); }

inline QString split_text(const SplitScore& s) {
  if (!s.present) return QStringLiteral("—");
  QString out = qs(format_score(s.value));
  if (s.delta) out += " (" + qs(format_delta(*s.delta)) + ")";
  return out;
}

inline QString delta_text(const SplitScore& s) {
  return s.present && s.delta ? qs(format_delta(*s.delta)) : QStringLiteral("—");
}

inline QString delta_tip(const SplitScore& s, const LineageNode& n) {
  if (!s.present || !s.delta) return {};
  if (s.delta_from == "parent") {
    return QObject::tr("Δ against the parent run's score (%1)").arg(qs(n.parent));
  }
  return QObject::tr("Δ against the base recorded in summary.json");
}

inline const char* verdict_token(const std::string& verdict) {
  return verdict_tone_token(verdict_tone(verdict));
}

inline QString short_name(const std::string& name) {
  const std::string id = run_short_id(name);
  return qs(id);
}

inline QString sig_cell_tip(const LineageNode& n) {
  return qs(sig_chip_tip(n.sig, n.sig_dev, n.sig_eval));
}

inline QString slot_cell_text(const LineageNode& n) {
  if (!n.slot.known) return QStringLiteral("–");
  QString t = n.slot.index ? QString::number(*n.slot.index) : QStringLiteral("?");
  switch (slot_compare(n)) {
    case SlotCompare::Mismatch: return t + QStringLiteral(" ⚠");
    case SlotCompare::Rebased: return t + QObject::tr(" rebased");
    default: break;
  }
  return t;
}

inline QString slot_cell_tip(const LineageNode& n) {
  QString tip = qs(slot_tip(n.slot));
  switch (slot_compare(n)) {
    case SlotCompare::Mismatch:
      tip += "\n" + QObject::tr("Its base came from another or an unknown slot and was not rebased: "
                                "a small delta can be the render-state offset, not the change.");
      break;
    case SlotCompare::Rebased:
      tip += "\n" + QObject::tr("Compared against a re-render of the base on this slot (%1).").arg(qs(n.base_rebased));
      break;
    default: break;
  }
  return tip;
}

inline QString seeds_tip(const LineageNode& n) {
  switch (seed_class(n)) {
    case SeedClass::Standard: return QObject::tr("Scored on the standard seeds 101 and 202");
    case SeedClass::Other:
      return QObject::tr("Scored on other seeds (%1): not comparable 1:1 with 101/202 runs")
          .arg(qs(seeds_text(n)));
    case SeedClass::Unknown: break;
  }
  return QObject::tr("No workflow_defaults.seeds in the run's config");
}


}  // namespace detail_research_insights_panels

}  // namespace rp::dashboard::research
