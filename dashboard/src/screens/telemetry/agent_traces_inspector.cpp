// Agent Traces v1.1 inspector & agent-tiles helpers:
// - Scannable per-agent summary tiles with two-part color-coded status pills and pin toggles
// - Inline visual artifact thumbnails inside the trace inspector with async ApiClient loading
//   and a native themed lightbox dialog (zero style literals).

#include "agent_traces_tab.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QImageReader>
#include <QLayoutItem>
#include <QPixmap>
#include <QPointer>
#include <QSize>
#include <QVBoxLayout>

#include <fstream>

#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::telemetry {

namespace {

constexpr const char* kPinnedWatchKey = "pinned_watch_agents";
constexpr int kThumbWidth = 112;
constexpr int kThumbHeight = 68;

void clear_box_layout(QLayout* layout) {
  while (QLayoutItem* item = layout->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }
    if (QLayout* child = item->layout()) clear_box_layout(child);
    delete item;
  }
}

QString expand_local_path(const std::string& raw) {
  QString q = QString::fromStdString(raw);
  if (q.startsWith(QStringLiteral("~/"))) return QDir::homePath() + q.mid(1);
  return q;
}

void apply_thumb_pixmap(QPushButton* btn, const QImage& img) {
  if (!btn || img.isNull()) return;
  const QPixmap pm =
      QPixmap::fromImage(img).scaled(kThumbWidth, kThumbHeight, Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
  btn->setIcon(QIcon(pm));
  btn->setIconSize(pm.size());
  btn->setText(QString());
}

}  // namespace

void AgentTracesTab::load_pinned_agents() {
  const QStringList saved =
      rp::dashboard::common::LayoutStore::load_filter_list("telemetry", kPinnedWatchKey);
  pinned_agents_.clear();
  for (const QString& item : saved) {
    const std::string s = item.trimmed().toStdString();
    if (!s.empty() && pinned_agents_.size() < 2) pinned_agents_.push_back(s);
  }
}

void AgentTracesTab::set_pinned_agents(const std::vector<std::string>& agents, bool persist) {
  pinned_agents_.clear();
  for (const auto& a : agents) {
    if (!a.empty() && pinned_agents_.size() < 2) pinned_agents_.push_back(a);
  }
  if (persist) {
    QStringList list;
    for (const auto& a : pinned_agents_) list.push_back(QString::fromStdString(a));
    rp::dashboard::common::LayoutStore::save_filter_list("telemetry", kPinnedWatchKey, list);
  }
  render_agent_tiles();
  emit watch_tiles_updated(watch_tiles());
}

void AgentTracesTab::toggle_pin_agent(const std::string& agent) {
  set_pinned_agents(toggle_pinned_agent(pinned_agents_, agent, 2), true);
}

std::vector<PinnedWatchTile> AgentTracesTab::watch_tiles() const {
  return compute_watch_tiles(snapshot_, pinned_agents_);
}

void AgentTracesTab::focus_agent_session(const std::string& agent, const std::string& session_id) {
  if (agent_combo_) {
    const int idx = agent_combo_->findData(QString::fromStdString(agent));
    if (idx >= 0) {
      const QSignalBlocker quiet(agent_combo_);
      agent_combo_->setCurrentIndex(idx);
    }
  }
  if (!api_) render_sessions();
  if (!session_id.empty()) {
    load_session_events(session_id);
    for (int r = 0; r < sessions_table_->rowCount(); ++r) {
      const auto* item = sessions_table_->item(r, 0);
      if (item && item->data(Qt::UserRole).toString().toStdString() == session_id) {
        const QSignalBlocker quiet(sessions_table_);
        sessions_table_->selectRow(r);
        break;
      }
    }
  } else if (api_) {
    reload();
  }
}

void AgentTracesTab::reload_watch_sessions() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || pinned_agents_.empty()) return;
  const QString path = QString::fromStdString(build_agent_traces_sessions_path({}, 50));
  api_->get_json(path, this, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    parse_agent_traces_sessions(root, snapshot_);
    render_agent_tiles();
    render_classroom();
    emit watch_tiles_updated(watch_tiles());
    load_classroom_last_events();
  });
#endif
}

void AgentTracesTab::render_agent_tiles() {
  if (!agent_tiles_layout_ || !agent_tiles_strip_) return;
  clear_box_layout(agent_tiles_layout_);
  const auto tiles = compute_agent_tiles(snapshot_, pinned_agents_);
  rendered_agent_tiles_ = static_cast<int>(tiles.size());
  agent_tiles_strip_->setVisible(!classroom_mode_ && !tiles.empty());
  if (classroom_mode_ || tiles.empty()) return;

  for (const auto& tile : tiles) {
    auto* card = new QFrame(agent_tiles_strip_);
    card->setObjectName(QStringLiteral("statCard"));
    auto* lay = new QHBoxLayout(card);

    auto* name_btn = new QPushButton(QString::fromStdString(tile.agent), card);
    name_btn->setFlat(true);
    QFont f = name_btn->font();
    f.setBold(true);
    name_btn->setFont(f);
    const std::string agent_s = tile.agent;
    const std::string sid_s = tile.session_id;
    connect(name_btn, &QPushButton::clicked, this,
            [this, agent_s, sid_s] { focus_agent_session(agent_s, sid_s); });
    lay->addWidget(name_btn);

    auto* pill = new QLabel(QString::fromStdString(tile.pill.label), card);
    ui::set_chip_tone(pill, tile.pill.tone.c_str());
    lay->addWidget(pill);

    auto* pin_btn = new QPushButton(tile.pinned ? QStringLiteral("Pinned") : QStringLiteral("Pin"),
                                    card);
    pin_btn->setObjectName(QStringLiteral("statusPill"));
    pin_btn->setProperty("tilePinAgent", QString::fromStdString(tile.agent));
    ui::set_style_property(pin_btn, "pillTone",
                           tile.pinned ? QStringLiteral("info") : QStringLiteral("muted"));
    connect(pin_btn, &QPushButton::clicked, this, [this, agent_s] { toggle_pin_agent(agent_s); });
    lay->addWidget(pin_btn);

    agent_tiles_layout_->addWidget(card);
  }
  agent_tiles_layout_->addStretch(1);
}

void AgentTracesTab::render_artifacts_for_selection() {
  if (!artifacts_layout_ || !artifacts_strip_ || !artifacts_empty_) return;
  clear_box_layout(artifacts_layout_);
  rendered_artifact_cards_ = 0;

  std::vector<TraceArtifactRef> list;
  const int row = timeline_table_ ? timeline_table_->currentRow() : -1;
  if (row >= 0 && row < static_cast<int>(snapshot_.events.size())) {
    list = snapshot_.events[static_cast<std::size_t>(row)].artifacts;
  }
  if (list.empty()) list = snapshot_.session_artifacts;

  if (list.empty()) {
    artifacts_empty_->setVisible(true);
    artifacts_scroll_->setVisible(false);
    return;
  }
  artifacts_empty_->setVisible(false);
  artifacts_scroll_->setVisible(true);

  for (const auto& art : list) {
    auto* card = new QFrame(artifacts_strip_);
    card->setObjectName(QStringLiteral("statCard"));
    auto* lay = new QVBoxLayout(card);

    auto* thumb = new QPushButton(QString::fromStdString(art.name.empty() ? art.display_path : art.name),
                                  card);
    thumb->setProperty("artifactPath", QString::fromStdString(art.display_path));
    thumb->setMinimumSize(QSize(kThumbWidth, kThumbHeight));
    thumb->setToolTip(QString::fromStdString(art.display_path));
    const TraceArtifactRef art_copy = art;
    connect(thumb, &QPushButton::clicked, this,
            [this, art_copy] { open_artifact_preview(art_copy); });
    lay->addWidget(thumb);

    auto* verdict = new QLabel(QString::fromStdString(art.verdict.empty() ? art.name : art.verdict),
                               card);
    verdict->setWordWrap(true);
    ui::set_caption(verdict, art.tone.empty() ? "secondary" : art.tone.c_str());
    lay->addWidget(verdict);

    artifacts_layout_->addWidget(card);
    ++rendered_artifact_cards_;
    request_artifact_image(art, thumb);
  }
  artifacts_layout_->addStretch(1);
}

void AgentTracesTab::request_artifact_image(const TraceArtifactRef& artifact,
                                            QPushButton* thumb_btn) {
  if (!thumb_btn || artifact.path.empty()) return;
  const QString key = QString::fromStdString(artifact.path);
  if (const QImage* cached = image_cache_.object(key)) {
    apply_thumb_pixmap(thumb_btn, *cached);
    return;
  }

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_) {
    const std::string url_path = build_agent_traces_artifact_path(artifact.path);
    if (url_path.empty()) return;
    ApiRequest req;
    req.verb = "GET";
    req.path = QString::fromStdString(url_path);
    req.parse_json = false;
    QPointer<QPushButton> safe_btn(thumb_btn);
    inflight_images_.insert(key);
    api_->send(req, this, [this, key, safe_btn](const ApiResponse& resp) {
      inflight_images_.erase(key);
      if (!resp.ok || resp.raw_body.isEmpty()) return;
      QImage img;
      if (!img.loadFromData(resp.raw_body)) return;
      image_cache_.insert(key, new QImage(img));
      if (safe_btn) apply_thumb_pixmap(safe_btn.data(), img);
    });
    return;
  }
#endif

  // Offline non-API snapshot mode (e.g. unit tests / local preview capture).
  const QString local_path = expand_local_path(artifact.path);
  if (QFileInfo::exists(local_path)) {
    QImageReader reader(local_path);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (!img.isNull()) {
      image_cache_.insert(key, new QImage(img));
      apply_thumb_pixmap(thumb_btn, img);
    }
  }
}

void AgentTracesTab::open_artifact_preview_path(const std::string& path,
                                                const std::string& verdict) {
  for (const auto& art : snapshot_.session_artifacts) {
    if (art.path == path || art.display_path == path) {
      open_artifact_preview(art);
      return;
    }
  }
  TraceArtifactRef ref;
  ref.path = path;
  ref.display_path = path;
  const auto slash = path.find_last_of('/');
  ref.name = slash == std::string::npos ? path : path.substr(slash + 1);
  ref.verdict = verdict.empty() ? ("CAPTURED · " + ref.name) : verdict;
  ref.tone = "info";
  open_artifact_preview(ref);
}

void AgentTracesTab::open_artifact_preview(const TraceArtifactRef& artifact) {
  auto* dlg = new QDialog(this);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  dlg->setWindowTitle(
      QStringLiteral("Artifact Preview · %1")
          .arg(QString::fromStdString(artifact.name.empty() ? artifact.display_path : artifact.name)));
  auto* lay = new QVBoxLayout(dlg);

  auto* verdict_lbl = new QLabel(QString::fromStdString(artifact.verdict), dlg);
  ui::set_boxed_tone(verdict_lbl, artifact.tone.empty() ? "info" : artifact.tone.c_str());
  verdict_lbl->setWordWrap(true);
  lay->addWidget(verdict_lbl);

  auto* path_lbl = new QLabel(QString::fromStdString(artifact.display_path), dlg);
  ui::set_caption(path_lbl, "secondary");
  path_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
  lay->addWidget(path_lbl);

  auto* img_lbl = new QLabel(QStringLiteral("Loading preview…"), dlg);
  img_lbl->setAlignment(Qt::AlignCenter);
  lay->addWidget(img_lbl, 1);

  const QString key = QString::fromStdString(artifact.path);
  if (const QImage* cached = image_cache_.object(key)) {
    img_lbl->setPixmap(QPixmap::fromImage(*cached).scaled(
        900, 620, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  } else {
    const QString local_path = expand_local_path(artifact.path);
    if (!api_ && QFileInfo::exists(local_path)) {
      QImage img(local_path);
      if (!img.isNull()) {
        image_cache_.insert(key, new QImage(img));
        img_lbl->setPixmap(QPixmap::fromImage(img).scaled(
            900, 620, Qt::KeepAspectRatio, Qt::SmoothTransformation));
      }
    }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
    else if (api_) {
      ApiRequest req;
      req.verb = "GET";
      req.path = QString::fromStdString(build_agent_traces_artifact_path(artifact.path));
      req.parse_json = false;
      QPointer<QLabel> safe_lbl(img_lbl);
      api_->send(req, dlg, [this, key, safe_lbl](const ApiResponse& resp) {
        if (!safe_lbl) return;
        if (!resp.ok || resp.raw_body.isEmpty()) {
          safe_lbl->setText(QStringLiteral("Preview unavailable"));
          return;
        }
        QImage img;
        if (!img.loadFromData(resp.raw_body)) {
          safe_lbl->setText(QStringLiteral("Unsupported image bytes"));
          return;
        }
        image_cache_.insert(key, new QImage(img));
        safe_lbl->setPixmap(QPixmap::fromImage(img).scaled(
            900, 620, Qt::KeepAspectRatio, Qt::SmoothTransformation));
      });
    }
#endif
  }

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dlg);
  connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::close);
  lay->addWidget(buttons);
  dlg->resize(760, 560);
  dlg->show();
}

void AgentTracesTab::render_banner() {
  auto show = [&](const QString& text, const char* tone) {
    status_banner_->setText(text);
    ui::set_boxed_tone(status_banner_, tone);
    status_banner_->setVisible(true);
  };
  if (!transport_error_.isEmpty()) return show(transport_error_, "error");
  if (!snapshot_.loaded) {
    return show(QStringLiteral("Waiting for Agent Traces data (/api/telemetry/agent-traces/sessions)…"),
                "info");
  }
  if (!snapshot_.db_exists || !snapshot_.schema_ready) {
    const QString msg = snapshot_.notice.empty()
        ? QStringLiteral("No agent_traces.db ingested yet. Run 'just telemetry ingest' to populate local CLI traces.")
        : QString::fromStdString(snapshot_.notice);
    return show(msg, "warn");
  }
  status_banner_->setVisible(false);
}

std::string AgentTracesTab::csv_for(const std::string& section) const {
  return agent_traces_to_csv(snapshot_, section);
}

void AgentTracesTab::export_csv_dialog() {
  const QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("Export Agent Traces CSV"),
      QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/agent_traces.csv"),
      QStringLiteral("CSV (*.csv)"));
  if (path.isEmpty()) return;
  std::ofstream(path.toStdString(), std::ios::binary) << csv_for("sessions");
}

}  // namespace rp::dashboard::telemetry
