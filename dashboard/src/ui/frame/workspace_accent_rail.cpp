// 4px Per-Workspace Identity Accent Rail (Option B / Hybrid chrome).
#include "ui/frame/workspace_accent_rail.hpp"

#include <QFont>
#include <QPaintEvent>
#include <QPainter>
#include <QSizePolicy>

#include <algorithm>
#include <cctype>
#include <string_view>

namespace rp::dashboard::ui {

namespace {

constexpr const char* kAccentAgentAssistants = "#10b981";
constexpr const char* kAccentRoguePlay = "#e11d48";
constexpr const char* kAccentImageToolkit = "#38bdf8";
constexpr const char* kAccentDefault = "#6366f1";

std::string normalize_workspace_token(std::string_view raw) {
  // Trim leading/trailing ASCII whitespace and trailing slashes.
  while (!raw.empty() &&
         (std::isspace(static_cast<unsigned char>(raw.front())) != 0)) {
    raw.remove_prefix(1);
  }
  while (!raw.empty() &&
         (std::isspace(static_cast<unsigned char>(raw.back())) != 0 ||
          raw.back() == '/' || raw.back() == '\\')) {
    raw.remove_suffix(1);
  }

  // If a filesystem path was supplied, match on its final segment.
  const std::size_t slash = raw.find_last_of("/\\");
  if (slash != std::string_view::npos) {
    raw.remove_prefix(slash + 1);
  }

  std::string out;
  out.reserve(raw.size());
  for (char ch : raw) {
    const unsigned char uch = static_cast<unsigned char>(ch);
    if (ch == '_' || ch == ' ') {
      out.push_back('-');
    } else {
      out.push_back(static_cast<char>(std::tolower(uch)));
    }
  }
  return out;
}

}  // namespace

std::string workspace_accent_hex(const std::string& workspace_id) {
  const std::string token = normalize_workspace_token(workspace_id);
  if (token.empty()) {
    return kAccentDefault;
  }

  if (token == "aa" || token == "agent-assistants" ||
      token.find("agent-assistants") != std::string::npos) {
    return kAccentAgentAssistants;
  }

  if (token == "rp" || token == "rogue-play" || token == "project-rogue-play" ||
      token.find("rogue-play") != std::string::npos) {
    return kAccentRoguePlay;
  }

  if (token == "it" || token == "image-toolkit" ||
      token.find("image-toolkit") != std::string::npos) {
    return kAccentImageToolkit;
  }

  return kAccentDefault;
}

WorkspaceAccentRail::WorkspaceAccentRail(QWidget* parent)
    : QWidget(parent),
      accent_hex_(QString::fromLatin1(kAccentDefault)),
      color_(accent_hex_) {
  setObjectName(QStringLiteral("workspaceAccentRail"));
  setAttribute(Qt::WA_StyledBackground, false);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
  setAccessibleName(QStringLiteral("Workspace identity rail"));
  update_geometry_constraints();
}

void WorkspaceAccentRail::set_workspace(const QString& id, const QString& label) {
  const QString lookup = id.trimmed().isEmpty() ? label : id;
  const std::string hex = workspace_accent_hex(lookup.toStdString());
  const QString next_hex = QString::fromStdString(hex);
  const QColor next_color(next_hex);

  const bool changed = (workspace_id_ != id) || (workspace_label_ != label) ||
                       (color_ != next_color);

  workspace_id_ = id;
  workspace_label_ = label;
  accent_hex_ = next_hex;
  color_ = next_color;

  const QString display =
      !workspace_label_.trimmed().isEmpty() ? workspace_label_.trimmed() : workspace_id_.trimmed();
  if (!display.isEmpty()) {
    const QString tip = QStringLiteral("Workspace: %1").arg(display);
    setToolTip(tip);
    setAccessibleName(tip);
  } else {
    setToolTip(QString());
    setAccessibleName(QStringLiteral("Workspace identity rail"));
  }

  update();
  if (changed) {
    emit workspace_changed(workspace_id_, color_);
  }
}

void WorkspaceAccentRail::set_show_badge(bool show) {
  if (show_badge_ == show) return;
  show_badge_ = show;
  update_geometry_constraints();
  update();
}

QSize WorkspaceAccentRail::sizeHint() const {
  return QSize(show_badge_ ? kBadgeStripWidth : kRailWidth, 240);
}

QSize WorkspaceAccentRail::minimumSizeHint() const {
  return QSize(show_badge_ ? kBadgeStripWidth : kRailWidth, 32);
}

void WorkspaceAccentRail::update_geometry_constraints() {
  const int w = show_badge_ ? kBadgeStripWidth : kRailWidth;
  setFixedWidth(w);
  updateGeometry();
}

QString WorkspaceAccentRail::badge_monogram() const {
  const std::string token = normalize_workspace_token(
      (workspace_id_.trimmed().isEmpty() ? workspace_label_ : workspace_id_).toStdString());
  if (token == "aa" || token.find("agent-assistants") != std::string::npos) {
    return QStringLiteral("AA");
  }
  if (token == "rp" || token.find("rogue-play") != std::string::npos) {
    return QStringLiteral("RP");
  }
  if (token == "it" || token.find("image-toolkit") != std::string::npos) {
    return QStringLiteral("IT");
  }
  const QString source =
      !workspace_label_.trimmed().isEmpty() ? workspace_label_.trimmed() : workspace_id_.trimmed();
  QString letters;
  for (const QChar ch : source) {
    if (ch.isLetterOrNumber()) {
      letters.append(ch.toUpper());
      if (letters.size() == 2) break;
    }
  }
  return letters.isEmpty() ? QStringLiteral("WS") : letters;
}

void WorkspaceAccentRail::paintEvent(QPaintEvent* event) {
  Q_UNUSED(event);
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  // 4px solid per-workspace identity rail along the left edge.
  painter.fillRect(QRect(0, 0, kRailWidth, height()), color_);

  if (show_badge_ && width() > kRailWidth) {
    const QRect strip_rect(kRailWidth, 0, width() - kRailWidth, height());
    QColor tint = color_;
    tint.setAlpha(24);
    painter.fillRect(strip_rect, tint);

    const int pill_size = std::max(16, strip_rect.width() - 4);
    const QRect pill_rect(strip_rect.left() + (strip_rect.width() - pill_size) / 2,
                          8,
                          pill_size,
                          pill_size);
    QColor pill_bg = color_;
    pill_bg.setAlpha(56);
    painter.setPen(Qt::NoPen);
    painter.setBrush(pill_bg);
    painter.drawRoundedRect(pill_rect, 5.0, 5.0);

    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(9);
    painter.setFont(font);
    painter.setPen(color_.lighter(135));
    painter.drawText(pill_rect, Qt::AlignCenter, badge_monogram());
  }
}

}  // namespace rp::dashboard::ui
