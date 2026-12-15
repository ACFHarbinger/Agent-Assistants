// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
#include "review_screen.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QChildEvent>
#include <QColor>
#include <QDateTime>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QFileInfo>
#include <QPalette>
#include <QSettings>
#include <QSizePolicy>
#include <QTimer>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "meta_panel_widget.hpp"

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
#include "clip_player_widget.hpp"
#define RP_REVIEW_CLIP_PLAYERS 1
#else
#define RP_REVIEW_CLIP_PLAYERS 0
#endif

#include "review_screen_detail.hpp"

namespace rp::dashboard::review {

ReviewWidget::ReviewWidget(QWidget* parent) : QWidget(parent) {
  setFocusPolicy(Qt::StrongFocus);
  thumbs_ = new ThumbnailProvider(this);
  QObject::connect(thumbs_, &ThumbnailProvider::thumbReady, this,
                   &ReviewWidget::on_thumb_ready);
  build_ui();
  restore_session();
}

void ReviewWidget::apply_nav_string(const std::string& hash) { apply_nav(parse_review_nav(hash)); }

void ReviewWidget::apply_nav(const ReviewNav& nav) {
  if (nav.library.has_value()) library_ = *nav.library;
  if (nav.type.has_value()) type_filter_ = *nav.type;
  dir_ = nav.dir;
  unreviewed_only_ = nav.unreviewed_only;
  linked_worktrees_ = nav.worktrees;
  linked_.clear();
  for (const std::string& path : nav.paths) linked_.push_back(parse_linked_path(path, library_));
  open_key_.clear();
  query_.clear();
  if (search_edit_) search_edit_->setText(QString());
  refresh_all();
}

}  // namespace rp::dashboard::review
