// Internal helpers shared by the review_screen*.cpp files.
#pragma once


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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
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

#include "review_screen.hpp"
#include "ui/data/png_graph.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::review {


// Defined in review_screen_library.cpp.
const GridItem* find_by_key(const std::vector<GridItem>& items, const std::string& key);

namespace detail_review_screen {

// Join against the bytes shown, even when the reviewed file is a copy.
// A shared lock can be disambiguated by its path. Never guess from a filename.
inline QString figure_subject(const QString& body, const QString& digest,
                              const QString& relative) {
  if (digest.size() != 64) return {};
  QSet<QString> matches, exact;
  const auto rows = QJsonDocument::fromJson(body.toUtf8()).object()["subjects"].toArray();
  for (const auto& value : rows) {
    const auto card = value.toObject();
    const auto id = card["id"].toString();
    if (id.isEmpty()) continue;
    for (const auto& item : card["concepts"].toArray()) {
      const auto lock = item.toObject();
      const auto path = lock["path"].toString();
      const auto hash = lock["sha256"].toString().toLower();
      const bool same_path = !relative.isEmpty() &&
          (path == "game/art/concepts/" + relative || path == "art/concepts/" + relative);
      if (hash == digest || (hash.isEmpty() && same_path)) {
        matches.insert(id);
        if (same_path) exact.insert(id);
      }
    }
  }
  if (exact.size() == 1) return *exact.begin();
  return matches.size() == 1 ? *matches.begin() : QString{};
}

// Whether Figure Lab has a card with this id.
inline bool has_figure_subject(const QString& body, const QString& id) {
  const auto rows = QJsonDocument::fromJson(body.toUtf8()).object()["subjects"].toArray();
  return std::any_of(rows.begin(), rows.end(),
                     [&id](const QJsonValue& row) { return row.toObject()["id"].toString() == id; });
}

inline QString qstr(const std::string& s) { return QString::fromStdString(s); }

inline std::string stdstr(const QString& s) { return s.toStdString(); }

// Maps a QKeyEvent to the key names review_action_for_key understands.
inline QString key_name(const QKeyEvent* event) {
  switch (event->key()) {
    case Qt::Key_Left: return QStringLiteral("Left");
    case Qt::Key_Right: return QStringLiteral("Right");
    case Qt::Key_Escape: return QStringLiteral("Escape");
    case Qt::Key_Plus: return QStringLiteral("+");
    case Qt::Key_Equal: return QStringLiteral("=");
    case Qt::Key_Minus: return QStringLiteral("-");
    case Qt::Key_Underscore: return QStringLiteral("_");
    case Qt::Key_0: return QStringLiteral("0");
    default: return event->text();
  }
}

inline bool escape_leaves(const QWidget* widget) {
  return qobject_cast<const QLineEdit*>(widget) || qobject_cast<const QPlainTextEdit*>(widget) ||
         qobject_cast<const QTextEdit*>(widget) || qobject_cast<const QComboBox*>(widget);
}

inline QString pretty_json(const JsonValue& v, int depth = 0) {
  const QString pad = QStringLiteral("  ").repeated(depth);
  const QString child_pad = QStringLiteral("  ").repeated(depth + 1);
  switch (v.type) {
    case JsonValue::Type::Array: {
      if (v.array.empty()) return QStringLiteral("[]");
      QString out = QStringLiteral("[\n");
      bool first = true;
      for (const JsonValue& item : v.array) {
        if (!first) out += QStringLiteral(",\n");
        first = false;
        out += child_pad + pretty_json(item, depth + 1);
      }
      out += QStringLiteral("\n") + pad + QStringLiteral("]");
      return out;
    }
    case JsonValue::Type::Object: {
      if (v.object.empty()) return QStringLiteral("{}");
      QString out = QStringLiteral("{\n");
      bool first = true;
      for (const auto& [key, value] : v.object) {
        if (!first) out += QStringLiteral(",\n");
        first = false;
        out += child_pad + QStringLiteral("\"") + qstr(key) + QStringLiteral("\": ") +
               pretty_json(value, depth + 1);
      }
      out += QStringLiteral("\n") + pad + QStringLiteral("}");
      return out;
    }
    default:
      return qstr(json_stringify(v));
  }
}

// Why an image shows no graph; empty when there is nothing to say.
inline QString graph_note(png_graph::State state) {
  switch (state) {
    case png_graph::State::None: return QStringLiteral("No graph recorded");
    case png_graph::State::NotGraph:
      return QStringLiteral("The recorded prompt is not a ComfyUI graph");
    case png_graph::State::Compressed:
      return QStringLiteral("The recorded prompt is compressed, which Review does not read");
    case png_graph::State::Damaged: return QStringLiteral("The recorded prompt is damaged");
    case png_graph::State::TooLarge: return QStringLiteral("The recorded graph is too large to read");
    case png_graph::State::NotPng:
    case png_graph::State::Graph: break;
  }
  return {};
}

inline QString graph_text(const png_graph::Summary& graph) {
  const auto found = [](const std::string& value) {
    return value.empty() ? QStringLiteral("not found") : qstr(value);
  };
  const auto lines = [](const QString& title, const std::vector<std::string>& values) {
    QStringList out;
    for (const auto& value : values) out << qstr(value);
    return title + (out.isEmpty() ? QStringLiteral("not found") : out.join(QStringLiteral("\n")));
  };
  QStringList out{lines(QStringLiteral("Checkpoint: "), graph.checkpoints)};
  for (const auto& adapter : graph.adapters) {
    QString strength = QStringLiteral("model ") + found(adapter.model);
    if (!adapter.model_only) strength += QStringLiteral(", text encoder ") + found(adapter.clip);
    out << QStringLiteral("Adapter: %1 (%2)").arg(found(adapter.name), strength);
  }
  if (graph.adapters.empty()) out << QStringLiteral("Adapter: none found");
  out << QStringLiteral("Sampler: ") + found(graph.sampler) + QStringLiteral(" · Scheduler: ") +
             found(graph.scheduler) + QStringLiteral(" · Steps: ") + found(graph.steps) +
             QStringLiteral(" · CFG: ") + found(graph.cfg);
  QStringList seeds{found(graph.seed)};
  for (const auto& seed : graph.seeds)
    if (!seeds.contains(qstr(seed))) seeds << qstr(seed);
  out << QStringLiteral("Seed: ") + seeds.takeFirst();
  if (!seeds.isEmpty()) out.last() += QStringLiteral(", also ") + seeds.join(QStringLiteral(", "));
  out << lines(QStringLiteral("Positive prompt: "), graph.positive)
      << lines(QStringLiteral("Negative prompt: "), graph.negative);
  if (graph.cut) out << QStringLiteral("This graph is too large to read in full; parts are missing.");
  return out.join(QStringLiteral("\n"));
}

inline QString mark_for(const Verdict& verdict) {
  if (verdict.verdict == "keep") return QStringLiteral("keep");
  if (verdict.verdict == "reject") return QStringLiteral("reject");
  return QStringLiteral("maybe");
}

}  // namespace detail_review_screen
using namespace detail_review_screen;

}  // namespace rp::dashboard::review

#pragma GCC diagnostic pop
