#pragma once

// 4px Per-Workspace Identity Accent Rail (Option B / Hybrid chrome).
// Paints a fixed-width vertical accent strip (with an optional compact
// workspace monogram badge strip) whose colour tracks the active repository
// so multi-repo sessions are distinguishable at a glance.

#include <QColor>
#include <QString>
#include <QWidget>

#include <string>

class QPaintEvent;

namespace rp::dashboard::ui {

// Pure Qt-free workspace -> accent hex mapping:
//   Agent-Assistants / "aa"          -> "#10b981" (Emerald)
//   Project-Rogue-Play / "rp"        -> "#e11d48" (Rose-Copper)
//   Image-Toolkit / "it"             -> "#38bdf8" (Cyan)
//   Fallback / unknown               -> "#6366f1" (Indigo)
std::string workspace_accent_hex(const std::string& workspace_id);

class WorkspaceAccentRail : public QWidget {
  Q_OBJECT

 public:
  static constexpr int kRailWidth = 4;
  static constexpr int kBadgeStripWidth = 28;

  explicit WorkspaceAccentRail(QWidget* parent = nullptr);

  void set_workspace(const QString& id, const QString& label = QString());

  QString workspace_id() const { return workspace_id_; }
  QString workspace_label() const { return workspace_label_; }
  QColor workspace_color() const { return color_; }
  QString workspace_accent() const { return accent_hex_; }

  bool show_badge() const { return show_badge_; }
  void set_show_badge(bool show);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void workspace_changed(const QString& id, const QColor& color);

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  QString badge_monogram() const;
  void update_geometry_constraints();

  QString workspace_id_;
  QString workspace_label_;
  QString accent_hex_;
  QColor color_;
  bool show_badge_ = false;
};

}  // namespace rp::dashboard::ui
