// Internal helpers and private widgets shared by the atlas_screen*.cpp files.
// Listed in the atlas_shell_qt sources so AUTOMOC runs on the two Q_OBJECT classes.
#pragma once

#include "screens/atlas/shell/atlas_screen.hpp"

#include "screens/atlas/shell/atlas_completeness_card.hpp"
#include "screens/atlas/shell/atlas_connection_panel.hpp"
#include "screens/atlas/shell/atlas_docs_health_panel.hpp"
#include "screens/atlas/shell/atlas_mentions_section.hpp"
#include "screens/atlas/shell/atlas_retired_names_panel.hpp"
#include "screens/atlas/shell/atlas_saved_views_panel.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QDate>
#include <QDesktopServices>
#include <QDialog>
#include <QEasingCurve>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextStream>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <iterator>
#include <cmath>
#include <utility>

#include "net/api_client.hpp"
#include "screens/atlas/graph/atlas_graph_widget.hpp"
#include "screens/atlas/map/atlas_map_widget.hpp"
#include "screens/atlas/shell/atlas_changes_panel.hpp"
#include "screens/atlas/shell/atlas_commit_diff_dialog.hpp"
#include "screens/atlas/shell/atlas_decisions_panel.hpp"
#include "screens/atlas/shell/atlas_timeline_panel.hpp"
#include "screens/atlas/shell/atlas_open_questions_panel.hpp"
#include "screens/atlas/tiles/atlas_poster_export.hpp"
#include "screens/atlas/tiles/atlas_tiles_widget.hpp"
#include "ui/frame/layout_store.hpp"
#ifdef RP_ATLAS_HAS_GRAPH_3D
#include "screens/atlas/graph3d/atlas_graph_3d_window.hpp"
#endif
#ifdef RP_ATLAS_HAS_BUILDING_VIEWER
#include "screens/atlas/buildings/atlas_building_viewer.hpp"
#endif
#ifdef RP_ATLAS_HAS_SCENE_VIEW
#include "screens/atlas/scene/scene_viewport.hpp"
#endif

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_screen {

inline constexpr const char* kScreenId = "atlas";

inline QString chip_style(const QString& bg, const QString& fg, const QString& border,
                   bool dashed = false) {
  return QStringLiteral(
             "QLabel { background: %1; color: %2; border: 1px %4 %3; "
             "border-radius: 9px; padding: 2px 8px; font-weight: bold; font-size: 11px; }")
      .arg(bg, fg, border, dashed ? QStringLiteral("dashed") : QStringLiteral("solid"));
}

inline QString confidence_chip_style(const std::string& raw_conf) {
  std::string c = raw_conf;
  std::transform(c.begin(), c.end(), c.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (c == "overseer" || c == "overseer_reviewed") {
    return chip_style("#3a2b12", "#f6d37b", "#d9a74a", false);
  }
  if (c == "doc") {
    return chip_style("#18332a", "#8ae6c1", "#3e9b78", false);
  }
  if (c == "drafted") {
    return chip_style("#152d36", "#8ee2f7", "#48b6d4", true);
  }
  if (c == "inferred") {
    return chip_style("#3b2312", "#f7ba74", "#e38b3b", true);
  }
  return chip_style("#2d2220", "#d4c3b3", "#8c7565", true);
}

inline QColor confidence_rim_color(const std::string& raw_conf) {
  std::string c = raw_conf;
  std::transform(c.begin(), c.end(), c.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (c == "overseer" || c == "overseer_reviewed") return QColor("#e5b254");
  if (c == "doc") return QColor("#5ed4a4");
  if (c == "drafted") return QColor("#5ac6e4");
  if (c == "inferred") return QColor("#ee9442");
  return QColor("#9e9084");
}

inline bool is_dashed_confidence(const std::string& raw_conf) {
  std::string c = raw_conf;
  std::transform(c.begin(), c.end(), c.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return c == "inferred" || c == "open" || c == "drafted" || c.empty();
}

inline QString pill_button_style(const QString& bg, const QString& fg, const QString& border,
                          const QString& checked_bg, const QString& checked_fg,
                          const QString& checked_border) {
  return QStringLiteral(
             "QPushButton { background: %1; color: %2; border: 1px solid %3; "
             "border-radius: 12px; padding: 4px 9px; font-weight: bold; font-size: 12px; }"
             "QPushButton:hover { border-color: #e5b254; }"
             "QPushButton:checked { background: %4; color: %5; border: 1px solid %6; }")
      .arg(bg, fg, border, checked_bg, checked_fg, checked_border);
}

inline QString normalize_q(const QString& s) { return s.trimmed().toLower(); }

inline bool matches_query(const QString& needle, const std::string& hay) {
  if (needle.isEmpty()) return true;
  return QString::fromStdString(hay).toLower().contains(needle);
}

inline bool region_matches_search(const AtlasRegion& r, const QString& needle) {
  if (needle.isEmpty()) return true;
  if (matches_query(needle, r.id) || matches_query(needle, r.title) ||
      matches_query(needle, r.description)) {
    return true;
  }
  for (const auto& a : r.aliases) {
    if (matches_query(needle, a)) return true;
  }
  for (const auto& c : r.characters) {
    if (matches_query(needle, c.character_id) || matches_query(needle, c.role)) return true;
  }
  return false;
}

inline bool character_matches_search(const AtlasCharacter& c, const QString& needle) {
  if (needle.isEmpty()) return true;
  if (matches_query(needle, c.id) || matches_query(needle, c.name) ||
      matches_query(needle, c.kind)) {
    return true;
  }
  for (const auto& a : c.aliases) {
    if (matches_query(needle, a)) return true;
  }
  return false;
}

inline QImage crop_top_weighted_square(const QImage& src, double top_bias = 0.06) {
  if (src.isNull()) return {};
  // Tall full-body character sheets (height > 1.18 * width) zoom into an upper
  // head-and-shoulders crop for circular portrait framing; medallions (top_bias >= 0.25)
  // and square/landscape portraits keep full-width framing.
  if (top_bias < 0.25 && src.height() > static_cast<int>(std::round(src.width() * 1.18))) {
    const int side = std::max(1, static_cast<int>(std::round(src.width() * 0.62)));
    const int x = (src.width() - side) / 2;
    const int y = static_cast<int>(std::round(src.height() * 0.03));
    return src.copy(x, std::clamp(y, 0, std::max(0, src.height() - side)), side, side);
  }
  const int side = std::min(src.width(), src.height());
  const int x = (src.width() - side) / 2;
  const int y = static_cast<int>(std::round((src.height() - side) * top_bias));
  return src.copy(x, std::clamp(y, 0, src.height() - side), side, side);
}

}  // namespace detail_atlas_screen

using namespace detail_atlas_screen;

class ClickableCardFrame : public QFrame {
  Q_OBJECT

 public:
  explicit ClickableCardFrame(QWidget* parent = nullptr) : QFrame(parent) {
    setCursor(Qt::PointingHandCursor);
  }

 signals:
  void clicked();

 protected:
  void mouseReleaseEvent(QMouseEvent* ev) override {
    if (ev && ev->button() == Qt::LeftButton && rect().contains(ev->position().toPoint())) {
      emit clicked();
      ev->accept();
      return;
    }
    QFrame::mouseReleaseEvent(ev);
  }
};

// ===========================================================================
// Crisp CPU QPainter circular portrait / medallion widget (U0 Mockups 01 & 02).
// Renders all 4 U1 portrait states (T0, T1/T2, T0 MASK, '?') + confidence rims.
// ===========================================================================
class AtlasAvatarWidget : public QWidget {
  Q_OBJECT

 public:
  explicit AtlasAvatarWidget(int diameter_px, QWidget* parent = nullptr)
      : QWidget(parent), diameter_(diameter_px) {
    const int pad = (diameter_ >= 72) ? 14 : 4;
    setFixedSize(diameter_ + pad, diameter_ + pad);
  }

  void set_character_visual(const QString& initials, PortraitVisualState state,
                            const QString& tier_badge, const QColor& rim_color, bool dashed_rim,
                            const QImage& image = QImage()) {
    initials_ = initials;
    state_ = state;
    tier_badge_ = tier_badge;
    rim_color_ = rim_color;
    dashed_rim_ = dashed_rim;
    outer_dashed_cyan_ = false;
    desaturate_ = false;
    top_crop_bias_ = 0.05;
    image_ = image;
    update();
  }

  void set_region_visual(const QString& initials, const QColor& rim_color, bool dashed_rim,
                         bool outer_drafted_cyan, bool inferred_desat,
                         const QImage& medallion = QImage()) {
    initials_ = initials;
    state_ = medallion.isNull() ? PortraitVisualState::Missing : PortraitVisualState::NormalT0;
    tier_badge_.clear();
    rim_color_ = rim_color;
    dashed_rim_ = dashed_rim;
    outer_dashed_cyan_ = outer_drafted_cyan;
    desaturate_ = inferred_desat;
    top_crop_bias_ = 0.5;
    image_ = medallion;
    update();
  }

  void set_image(const QImage& image) {
    image_ = image;
    update();
  }

  PortraitVisualState visual_state() const { return state_; }
  bool has_image() const { return !image_.isNull(); }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const bool draw_bottom_badge =
        (diameter_ >= 72 && !tier_badge_.isEmpty() &&
         !(state_ == PortraitVisualState::SafeMasked && image_.isNull()));
    const qreal cx = width() * 0.5;
    const qreal cy = draw_bottom_badge ? (height() * 0.5 - 4.0) : (height() * 0.5);
    const qreal r = diameter_ * 0.5;
    const QRectF circle(cx - r, cy - r, diameter_, diameter_);

    // Optional cyan dashed outer ring for Overseer + Drafted coordinates (Rule 3).
    if (outer_dashed_cyan_) {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(QColor("#5ac6e4"), 1.8, Qt::DashLine));
      p.drawEllipse(circle.adjusted(-4.0, -4.0, 4.0, 4.0));
    }

    // Clip circular interior.
    QPainterPath clip;
    clip.addEllipse(circle);
    p.save();
    p.setClipPath(clip);

    if (!image_.isNull()) {
      QImage sq = crop_top_weighted_square(image_, top_crop_bias_);
      if (desaturate_) {
        QImage gray = sq.convertToFormat(QImage::Format_Grayscale8)
                          .convertToFormat(QImage::Format_ARGB32);
        QImage blended(sq.size(), QImage::Format_ARGB32);
        QPainter bp(&blended);
        bp.drawImage(0, 0, sq);
        bp.setOpacity(0.50);
        bp.drawImage(0, 0, gray);
        sq = blended;
      }
      p.drawImage(circle, sq);
    } else if (state_ == PortraitVisualState::SafeMasked) {
      // Offline Safe Share mask visual (when live server bytes aren't attached yet).
      p.fillRect(circle, QColor("#2f1d23"));
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(238, 148, 66, 48));
      p.drawEllipse(QPointF(cx, cy - r * 0.16), r * 0.28, r * 0.28);
      p.drawEllipse(QPointF(cx, cy + r * 0.56), r * 0.56, r * 0.44);
      if (diameter_ >= 64) {
        const QRectF pill(cx - r * 0.64, cy - 11.0, r * 1.28, 22.0);
        p.setBrush(QColor(20, 13, 11, 228));
        p.setPen(QPen(QColor("#ee9442"), 1.3, Qt::DashLine));
        p.drawRoundedRect(pill, 6.0, 6.0);
        QFont f = font();
        f.setBold(true);
        f.setPointSize(8);
        p.setFont(f);
        p.setPen(QColor("#ee9442"));
        p.drawText(pill, Qt::AlignCenter, QStringLiteral("T0 MASK"));
      }
    } else {
      // Missing portrait ('?') or monogram placeholder — never invented art (Rule 5).
      const bool missing = (state_ == PortraitVisualState::Missing);
      p.fillRect(circle, missing ? QColor("#2a201d") : QColor("#231c28"));
      if (!missing) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 18));
        p.drawEllipse(QPointF(cx, cy - r * 0.22), r * 0.24, r * 0.24);
        p.drawEllipse(QPointF(cx, cy + r * 0.52), r * 0.52, r * 0.42);
      }
      QFont f = font();
      f.setBold(true);
      f.setPointSize(diameter_ >= 72 ? 22 : 11);
      p.setFont(f);
      p.setPen(missing ? QColor("#9e9084") : QColor("#f2e6d6"));
      p.drawText(circle, Qt::AlignCenter, missing ? QStringLiteral("?") : initials_);
    }
    p.restore();

    // Confidence-coded rim.
    const bool use_dashed =
        dashed_rim_ || state_ == PortraitVisualState::SafeMasked ||
        state_ == PortraitVisualState::Missing;
    const QColor rim = (state_ == PortraitVisualState::SafeMasked)
                           ? QColor("#ee9442")
                           : (state_ == PortraitVisualState::Missing ? QColor("#9e9084")
                                                                     : rim_color_);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(rim, diameter_ >= 72 ? 2.6 : 1.6, use_dashed ? Qt::DashLine : Qt::SolidLine));
    p.drawEllipse(circle);

    // Optional bottom-center tier badge on hero portraits (96 px).
    if (draw_bottom_badge) {
      QFont bf = font();
      bf.setBold(true);
      bf.setPointSize(8);
      p.setFont(bf);
      const QFontMetrics fm(bf);
      const int bw = std::max(34, fm.horizontalAdvance(tier_badge_) + 14);
      const QRectF pill(cx - bw * 0.5, circle.bottom() - 9.0, bw, 17.0);
      const bool masked = (state_ == PortraitVisualState::SafeMasked);
      const bool t0 = (state_ == PortraitVisualState::NormalT0);
      const QColor bg = masked ? QColor("#3c2312") : (t0 ? QColor("#16342a") : QColor("#2a201d"));
      const QColor fg = masked ? QColor("#ee9442") : (t0 ? QColor("#5ed4a4") : QColor("#e5b254"));
      p.setBrush(bg);
      p.setPen(QPen(fg, 1.1, masked ? Qt::DashLine : Qt::SolidLine));
      p.drawRoundedRect(pill, 8.0, 8.0);
      p.setPen(fg);
      p.drawText(pill, Qt::AlignCenter, tier_badge_);
    }
  }

 private:
  int diameter_ = 96;
  QString initials_ = "?";
  PortraitVisualState state_ = PortraitVisualState::Missing;
  QString tier_badge_;
  QColor rim_color_ = QColor("#9e9084");
  bool dashed_rim_ = true;
  bool outer_dashed_cyan_ = false;
  bool desaturate_ = false;
  double top_crop_bias_ = 0.05;
  QImage image_;
};

}  // namespace rp::dashboard::atlas_shell
