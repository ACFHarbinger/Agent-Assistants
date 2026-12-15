#pragma once

#include "bench_widgets.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <map>
#include "bench_annotate.hpp"
#include "bench_inspect.hpp"
#include "bench_web.hpp"
#include "screens/research/research_net.hpp"

namespace rp::dashboard::research::bench {

namespace detail_bench_widgets {

constexpr int kThumb = 200;
inline constexpr const char* kMuted = "color: #8f9bb3;";

inline QString q(const std::string& s) { return QString::fromStdString(s); }

inline QString score_text(const ScoreMap& scores) {
  QStringList parts;
  for (const auto& [key, metrics] : scores) {
    const auto it = metrics.find("dino_style_cos");
    if (it != metrics.end()) parts << QStringLiteral("%1 style %2").arg(q(key), QString::number(it->second, 'f', 3));
  }
  return parts.join("  ");
}

}  // namespace detail_bench_widgets

}  // namespace rp::dashboard::research::bench
