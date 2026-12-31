// Qt Classroom view for Agent Traces. Theme roles only; sprites load from one folder.

#include "agent_traces_classroom.hpp"
#include "agent_traces_tab.hpp"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QLayoutItem>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QVBoxLayout>
#include <QtGlobal>

#include <algorithm>
#include <functional>

#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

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

QString first_existing(const QStringList& candidates) {
  for (const QString& path : candidates) {
    if (QFileInfo::exists(path)) return path;
  }
  return {};
}

QPixmap paint_placeholder_silhouette(const QWidget* theme_source, ClassroomSpriteState state) {
  const int h = ui::theme_px(theme_source, QStringLiteral("space_xxxl")) * 3;
  const int w = ui::theme_px(theme_source, QStringLiteral("space_xxxl")) * 2;
  QPixmap pm(std::max(w, 1), std::max(h, 1));
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  const char* tone = "muted";
  if (state == ClassroomSpriteState::Working) tone = "ok";
  else if (state == ClassroomSpriteState::Free) tone = "info";
  else if (state == ClassroomSpriteState::Flagged) tone = "error";
  p.setBrush(ui::theme_color(theme_source, QString::fromLatin1(tone)));
  p.setPen(Qt::NoPen);
  const int cx = pm.width() / 2;
  const int head = std::max(pm.width() / 5, 1);
  p.drawEllipse(QPoint(cx, head + pm.height() / 12), head, head);
  p.drawRoundedRect(cx - head, head * 2 + pm.height() / 10, head * 2, pm.height() / 2, head / 2,
                    head / 2);
  p.drawRoundedRect(cx - head - head / 2, pm.height() - head * 2, head, head * 2, 2, 2);
  p.drawRoundedRect(cx + head / 2, pm.height() - head * 2, head, head * 2, 2, 2);
  return pm;
}

class ClickableDesk : public ClassroomDeskWidget {
 public:
  using ClassroomDeskWidget::ClassroomDeskWidget;
  std::function<void()> on_click;

 protected:
  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton && on_click) on_click();
    ClassroomDeskWidget::mousePressEvent(event);
  }
};

}  // namespace

QString classroom_sprite_dir() {
  const QByteArray env = qgetenv("RP_CLASSROOM_SPRITE_DIR");
  if (!env.isEmpty() && QDir(QString::fromUtf8(env)).exists()) {
    return QString::fromUtf8(env);
  }
#ifdef RP_CLASSROOM_SPRITE_DIR
  const QString compiled = QString::fromUtf8(RP_CLASSROOM_SPRITE_DIR);
  if (QDir(compiled).exists()) return compiled;
#endif
  const QString app = QCoreApplication::applicationDirPath();
  const QString found = first_existing({
      app + QStringLiteral("/assets/classroom"),
      app + QStringLiteral("/../assets/classroom"),
      app + QStringLiteral("/../../assets/classroom"),
  });
  return found;
}

QPixmap load_classroom_sprite(const QWidget* theme_source, const std::string& agent,
                              ClassroomSpriteState state) {
  const QString dir = classroom_sprite_dir();
  const QString keyed = QString::fromStdString(classroom_sprite_filename(agent, state));
  const QString fallback =
      QStringLiteral("default_%1.svg").arg(QString::fromLatin1(classroom_sprite_state_name(state)));
  const QString keyed_png =
      QString::fromStdString(classroom_sprite_key(agent, state)) + QStringLiteral(".png");
  const QString fallback_png =
      QStringLiteral("default_%1.png").arg(QString::fromLatin1(classroom_sprite_state_name(state)));
  if (!dir.isEmpty()) {
    const QString path = first_existing({
        dir + QLatin1Char('/') + keyed,
        dir + QLatin1Char('/') + keyed_png,
        dir + QLatin1Char('/') + fallback,
        dir + QLatin1Char('/') + fallback_png,
    });
    if (!path.isEmpty()) {
      QImageReader reader(path);
      QImage img = reader.read();
      if (!img.isNull()) {
        img = img.convertToFormat(QImage::Format_ARGB32);
        const char* tone = "muted";
        if (state == ClassroomSpriteState::Working) tone = "ok";
        else if (state == ClassroomSpriteState::Free) tone = "info";
        else if (state == ClassroomSpriteState::Flagged) tone = "error";
        const QColor fill = ui::theme_color(theme_source, QString::fromLatin1(tone));
        for (int y = 0; y < img.height(); ++y) {
          auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
          for (int x = 0; x < img.width(); ++x) {
            const int alpha = qAlpha(line[x]);
            line[x] = qRgba(fill.red(), fill.green(), fill.blue(), alpha);
          }
        }
        return QPixmap::fromImage(img);
      }
    }
  }
  return paint_placeholder_silhouette(theme_source, state);
}

ClassroomDeskWidget::ClassroomDeskWidget(const ClassroomDesk& desk, QWidget* parent)
    : QFrame(parent), desk_(desk) {
  setObjectName(QStringLiteral("statCard"));
  setProperty("classroomAgent", QString::fromStdString(desk.tile.agent));
  setProperty("classroomDesk", true);
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"space_md"});

  speech_ = new QLabel(this);
  speech_->setObjectName(QStringLiteral("classroomSpeech"));
  speech_->setWordWrap(true);
  speech_->setProperty("classroomSpeech", true);
  speech_->setMaximumHeight(speech_->fontMetrics().lineSpacing() * 2);
  if (desk.speech.empty()) {
    speech_->setVisible(false);
  } else {
    speech_->setText(QString::fromStdString(desk.speech));
    ui::set_boxed_tone(speech_, "info");
  }
  root->addWidget(speech_);

  sprite_ = new QLabel(this);
  sprite_->setObjectName(QStringLiteral("classroomSprite"));
  sprite_->setAlignment(Qt::AlignCenter);
  sprite_->setProperty("classroomSpriteKey", QString::fromStdString(desk.sprite_key));
  const QPixmap sprite = load_classroom_sprite(this, desk.tile.agent, desk.sprite_state);
  sprite_->setPixmap(sprite);
  root->addWidget(sprite_, 0, Qt::AlignHCenter);

  auto* card = new QVBoxLayout();
  ui::theme_gaps(this, card, "space_xs", {"0"});

  auto* name = new QLabel(QString::fromStdString(desk.tile.agent), this);
  ui::set_text_role(name, "section");
  card->addWidget(name);

  if (!desk.model.empty()) {
    auto* model = new QLabel(QString::fromStdString(desk.model), this);
    ui::set_caption(model, "secondary");
    card->addWidget(model);
  }
  if (!desk.tile.branch.empty()) {
    auto* branch = new QLabel(QString::fromStdString(desk.tile.branch), this);
    ui::set_caption(branch, "secondary");
    card->addWidget(branch);
  }

  auto* meta = new QLabel(
      QStringLiteral("%1 events · %2 · %3")
          .arg(desk.tile.event_count)
          .arg(QString::fromStdString(desk.age_label),
               QString::fromLatin1(classroom_activity_name(desk.activity))),
      this);
  ui::set_caption(meta, "muted");
  card->addWidget(meta);

  flag_badge_ = new QLabel(QString::fromStdString(desk.max_severity), this);
  flag_badge_->setObjectName(QStringLiteral("classroomFlag"));
  ui::set_chip_tone(flag_badge_, severity_tone(desk.max_severity));
  card->addWidget(flag_badge_, 0, Qt::AlignLeft);

  fill_bar_ = new QProgressBar(this);
  fill_bar_->setObjectName(QStringLiteral("classroomFill"));
  fill_bar_->setRange(0, 100);
  fill_bar_->setTextVisible(true);
  fill_bar_->setFormat(QStringLiteral("chat %p%"));
  if (desk.has_context_fill) {
    fill_bar_->setValue(static_cast<int>(desk.context_fill * 100.0 + 0.5));
    fill_bar_->setVisible(true);
  } else {
    fill_bar_->setVisible(false);
  }
  card->addWidget(fill_bar_);
  root->addLayout(card);
}

ClassroomView::ClassroomView(QWidget* parent) : QScrollArea(parent) {
  setObjectName(QStringLiteral("classroomView"));
  setWidgetResizable(true);
  setFrameShape(QFrame::NoFrame);
  body_ = new QWidget(this);
  auto* lay = new QVBoxLayout(body_);
  ui::theme_gaps(this, lay, "space_md", {"space_sm"});
  setWidget(body_);
}

void ClassroomView::set_rooms(const std::vector<ClassroomRoom>& rooms) {
  rooms_ = rooms;
  rebuild();
}

ClassroomDeskWidget* ClassroomView::desk_for(const std::string& agent) const {
  const QString want = QString::fromStdString(agent).toLower();
  for (auto* desk : findChildren<ClassroomDeskWidget*>()) {
    if (desk->property("classroomAgent").toString().toLower() == want) return desk;
  }
  return nullptr;
}

void ClassroomView::rebuild() {
  auto* lay = qobject_cast<QVBoxLayout*>(body_->layout());
  clear_layout(lay);
  desk_count_ = 0;
  if (rooms_.empty()) {
    auto* empty = new QLabel(QStringLiteral("No agent sessions to seat yet."), body_);
    ui::set_caption(empty, "muted");
    lay->addWidget(empty);
    lay->addStretch(1);
    return;
  }
  for (const auto& room : rooms_) {
    auto* band = new QFrame(body_);
    band->setObjectName(QStringLiteral("classroomRoom"));
    band->setProperty("classroomRoom", QString::fromStdString(room.title));
    auto* band_lay = new QVBoxLayout(band);
    ui::theme_gaps(this, band_lay, "space_sm", {"space_sm"});
    auto* title = new QLabel(QString::fromStdString(room.title), band);
    ui::set_text_role(title, "section");
    band_lay->addWidget(title);

    auto* desks = new QHBoxLayout();
    ui::theme_gaps(this, desks, "space_md", {"0"});
    for (const auto& desk : room.desks) {
      auto* widget = new ClickableDesk(desk, band);
      const QString agent = QString::fromStdString(desk.tile.agent);
      const QString session = QString::fromStdString(desk.tile.session_id);
      widget->on_click = [this, agent, session] { emit desk_activated(agent, session); };
      desks->addWidget(widget);
      ++desk_count_;
    }
    desks->addStretch(1);
    band_lay->addLayout(desks);
    lay->addWidget(band);
  }
  lay->addStretch(1);
}

void AgentTracesTab::set_classroom_mode(bool on) {
  classroom_mode_ = on;
  if (classroom_view_) classroom_view_->setVisible(on);
  if (main_split_) main_split_->setVisible(!on);
  if (agent_tiles_strip_ && on) agent_tiles_strip_->setVisible(false);
  render_classroom();
  if (!on) render_agent_tiles();
}

void AgentTracesTab::set_classroom_now_unix(int64_t now_unix) {
  classroom_now_unix_ = now_unix;
  render_classroom();
}

int AgentTracesTab::classroom_desk_count() const {
  return classroom_view_ ? classroom_view_->desk_count() : 0;
}

void AgentTracesTab::render_classroom() {
  if (!classroom_view_) return;
  const int64_t now = classroom_now_unix_ > 0 ? classroom_now_unix_ : classroom_now_unix();
  classroom_view_->set_rooms(compute_classroom_rooms(snapshot_, now));
  classroom_view_->setVisible(classroom_mode_);
  if (main_split_) main_split_->setVisible(!classroom_mode_);
}

}  // namespace rp::dashboard::telemetry
