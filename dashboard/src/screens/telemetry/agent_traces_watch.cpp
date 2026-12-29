// Compact always-visible pinned agent watch strip (AGENT-TELEMETRY-V1 v1.1 polish).
// Zero style literals: uses theme stylesheet objectNames (statCard, statusPill) and
// ui/theme/theme_colors.hpp helpers exclusively.

#include "agent_traces_watch.hpp"

#include <QFont>
#include <QLabel>
#include <QLayoutItem>
#include <QSizePolicy>

#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::telemetry {

namespace {

void clear_layout(QLayout* layout) {
  while (QLayoutItem* item = layout->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }
    if (QLayout* child = item->layout()) clear_layout(child);
    delete item;
  }
}

QPushButton* make_watch_button(QWidget* parent, const QString& text, const char* tone,
                               const QString& role_key, const QString& agent_key) {
  auto* btn = new QPushButton(text, parent);
  btn->setObjectName(QStringLiteral("statusPill"));
  btn->setProperty("watchRole", role_key);
  btn->setProperty("watchAgent", agent_key);
  if (tone && *tone) ui::set_style_property(btn, "pillTone", QString::fromLatin1(tone));
  return btn;
}

}  // namespace

PinnedAgentWatchStrip::PinnedAgentWatchStrip(QWidget* parent) : QFrame(parent) {
  setObjectName(QStringLiteral("pinnedAgentWatchStrip"));
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
  row_layout_ = new QHBoxLayout(this);
  row_layout_->setContentsMargins(0, 0, 0, 0);
  setVisible(false);
}

void PinnedAgentWatchStrip::set_tiles(const std::vector<PinnedWatchTile>& tiles) {
  tiles_ = tiles;
  rebuild();
}

void PinnedAgentWatchStrip::rebuild() {
  clear_layout(row_layout_);
  if (tiles_.empty()) {
    setVisible(false);
    return;
  }
  setVisible(true);

  auto* heading = new QLabel(QStringLiteral("WATCHING"), this);
  ui::set_caption(heading, "muted");
  row_layout_->addWidget(heading);

  for (const auto& tile : tiles_) {
    auto* card = new QFrame(this);
    card->setObjectName(QStringLiteral("statCard"));
    auto* lay = new QHBoxLayout(card);

    auto* name = new QLabel(QString::fromStdString(tile.agent), card);
    QFont f = name->font();
    f.setBold(true);
    name->setFont(f);
    lay->addWidget(name);

    auto* pill = new QLabel(QString::fromStdString(tile.pill.label), card);
    ui::set_chip_tone(pill, tile.pill.tone.c_str());
    lay->addWidget(pill);

    if (!tile.branch.empty()) {
      auto* branch = new QLabel(QString::fromStdString(tile.branch), card);
      ui::set_caption(branch, "secondary");
      lay->addWidget(branch);
    }

    const QString agent_q = QString::fromStdString(tile.agent);
    const QString session_q = QString::fromStdString(tile.session_id);
    const QString output_q = QString::fromStdString(tile.latest_output);
    const QString artifact_q = QString::fromStdString(tile.latest_artifact);

    auto* jump_btn = make_watch_button(card, QStringLiteral("Jump"), "info",
                                       QStringLiteral("jump"), agent_q);
    connect(jump_btn, &QPushButton::clicked, this,
            [this, agent_q, session_q] { emit jump_requested(agent_q, session_q); });
    lay->addWidget(jump_btn);

    const QuickOpenTarget target = resolve_quick_open_target(tile);
    if (target.kind != QuickOpenTarget::Kind::None) {
      const QString open_label =
          target.kind == QuickOpenTarget::Kind::ArtifactPreview
              ? QStringLiteral("Preview")
              : QStringLiteral("Open %1").arg(QString::fromStdString(target.label));
      auto* open_btn = make_watch_button(card, open_label, "ok", QStringLiteral("open"), agent_q);
      open_btn->setToolTip(output_q);
      connect(open_btn, &QPushButton::clicked, this, [this, agent_q, output_q, artifact_q] {
        emit open_output_requested(agent_q, output_q, artifact_q);
      });
      lay->addWidget(open_btn);
    }

    auto* unpin_btn = make_watch_button(card, QStringLiteral("×"), "muted",
                                        QStringLiteral("unpin"), agent_q);
    unpin_btn->setToolTip(QStringLiteral("Unpin %1").arg(agent_q));
    connect(unpin_btn, &QPushButton::clicked, this,
            [this, agent_q] { emit unpin_requested(agent_q); });
    lay->addWidget(unpin_btn);

    row_layout_->addWidget(card);
  }
  row_layout_->addStretch(1);
}

QPushButton* PinnedAgentWatchStrip::jump_button_for(const std::string& agent) const {
  const QString want = QString::fromStdString(agent).toLower();
  for (auto* btn : findChildren<QPushButton*>()) {
    if (btn->property("watchRole").toString() == QStringLiteral("jump") &&
        btn->property("watchAgent").toString().toLower() == want) {
      return btn;
    }
  }
  return nullptr;
}

QPushButton* PinnedAgentWatchStrip::open_button_for(const std::string& agent) const {
  const QString want = QString::fromStdString(agent).toLower();
  for (auto* btn : findChildren<QPushButton*>()) {
    if (btn->property("watchRole").toString() == QStringLiteral("open") &&
        btn->property("watchAgent").toString().toLower() == want) {
      return btn;
    }
  }
  return nullptr;
}

QPushButton* PinnedAgentWatchStrip::unpin_button_for(const std::string& agent) const {
  const QString want = QString::fromStdString(agent).toLower();
  for (auto* btn : findChildren<QPushButton*>()) {
    if (btn->property("watchRole").toString() == QStringLiteral("unpin") &&
        btn->property("watchAgent").toString().toLower() == want) {
      return btn;
    }
  }
  return nullptr;
}

}  // namespace rp::dashboard::telemetry
