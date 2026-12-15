#include "screens/research/graphs/research_graph_editor.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStyleOptionGraphicsItem>
#include <QTabWidget>
#include <QThread>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include "core/server_config.hpp"
#include "research_graph_editor_detail.hpp"





namespace rp::dashboard::research_graphs {
using namespace detail_research_graph_editor;


void ResearchGraphEditor::apply_object_info(std::shared_ptr<ObjectInfo> info, const QString& source) {
  info_ = std::move(*info);
  info_available_ = !info_.empty();
  set_info_status(info_available_ ? tr("object_info: %1 node types (%2)").arg(info_.classes.size()).arg(source)
                                  : kOfflineText);
  if (loaded_) {
    workflow_.apply_categories(info_available_ ? &info_ : nullptr);
    rebuild_scene();
    refresh_issues();
  }
  rebuild_form();
  emit object_info_changed(info_available_);
}

void ResearchGraphEditor::set_offline(const QString& reason) {
  const bool had = info_available_;
  info_ = ObjectInfo{};
  info_available_ = false;
  set_info_status(kOfflineText);
  if (info_label_) info_label_->setToolTip(reason);
  if (loaded_ && had) {
    workflow_.apply_categories(nullptr);
    rebuild_scene();
    refresh_issues();
    rebuild_form();
  }
  emit object_info_changed(false);
}

QWidget* create_research_graph_editor(QWidget* parent) { return new ResearchGraphEditor(parent); }

}  // namespace rp::dashboard::research_graphs
