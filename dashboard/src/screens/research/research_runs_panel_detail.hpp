#pragma once

#include "research_runs_panel.hpp"
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"
#include "research_insights_panels.hpp"
#include "research_net.hpp"

namespace rp::dashboard::research {

namespace detail_research_runs_panel {


constexpr const char* kScreenId = "research";
constexpr int kRoleName = Qt::UserRole + 1;
inline const QSize kThumb(232, 131);

inline QString qs(const std::string& s) { return QString::fromStdString(s); }

// For set_themed_html: a delta that is neither a win nor a loss is muted.
inline QString tone_css(DeltaTone tone) {
  const char* token = delta_tone_token(tone);
  return QStringLiteral("color:@%1").arg(QString::fromLatin1(*token ? token : "muted"));
}

inline QString triple_text(const ScoreTriple& t) {
  if (!t.present || !t.value) return QStringLiteral("—");
  QString s = qs(format_score(*t.value));
  if (t.delta) s += " (" + qs(format_delta(*t.delta)) + ")";
  return s;
}

inline QString short_run(const std::string& name) {
  static const std::string prefix = "_agent_";
  if (name.compare(0, prefix.size(), prefix) == 0) {
    const size_t us = name.find('_', prefix.size());
    if (us != std::string::npos) return qs(name.substr(us + 1));
  }
  return qs(name);
}

inline QString slot_cell(const SlotInfo& slot, SlotCompare cmp) {
  if (!slot.known) return QStringLiteral("–");
  const QString t = slot.index ? QString::number(*slot.index) : QStringLiteral("?");
  if (cmp == SlotCompare::Mismatch) return t + QStringLiteral(" ⚠");
  if (cmp == SlotCompare::Rebased) return t + QObject::tr(" rebased");
  return t;
}

inline QTableWidgetItem* centered(const QString& text) {
  auto* it = new QTableWidgetItem(text);
  it->setTextAlignment(Qt::AlignCenter);
  return it;
}

// Height that shows every row of a small table without its own scroll bar.
inline void fit_table_height(QTableWidget* t) {
  int h = t->horizontalHeader()->sizeHint().height() + 2 * t->frameWidth() + 2;
  for (int r = 0; r < t->rowCount(); ++r) h += t->rowHeight(r);
  t->setFixedHeight(h);
}

// Clickable image tile: thumbnail, caption, optional delta line and T1 box.
class ImageTile : public QFrame {
 public:
  explicit ImageTile(QWidget* parent) : QFrame(parent) {
    setFrameShape(QFrame::StyledPanel);
    setCursor(Qt::PointingHandCursor);
    auto* v = new QVBoxLayout(this);
    ui::theme_gaps(this, v, "space_xxs", {"space_xs"});
    image = new QLabel(this);
    image->setObjectName("researchTileImage");
    image->setFixedSize(kThumb);
    image->setAlignment(Qt::AlignCenter);
    image->setProperty("imageWell", "empty");
    v->addWidget(image);
    caption = new QLabel(this);
    ui::set_caption(caption, "muted");
    caption->setWordWrap(true);
    caption->setMaximumWidth(kThumb.width());
    v->addWidget(caption);
  }
  std::function<void()> on_click;
  QLabel* image = nullptr;
  QLabel* caption = nullptr;

 protected:
  void mouseReleaseEvent(QMouseEvent* e) override {
    if (e->button() == Qt::LeftButton && on_click) on_click();
    QFrame::mouseReleaseEvent(e);
  }
};


}  // namespace detail_research_runs_panel

}  // namespace rp::dashboard::research
