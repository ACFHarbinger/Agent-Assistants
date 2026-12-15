#include "screens/atlas/shell/atlas_timeline_panel.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

#include "net/api_client.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

constexpr int kEventRole = Qt::UserRole;  // index into timeline_.events

QString qs(const std::string& text) { return QString::fromStdString(text); }

QString heading(TimelineGroup group) {
  switch (group) {
    case TimelineGroup::kSpine: return QStringLiteral("In order");
    case TimelineGroup::kRelative: return QStringLiteral("Placed only before or after another");
    case TimelineGroup::kUnplaced: break;
  }
  return QStringLiteral("Order not stated");
}

}  // namespace

AtlasTimelinePanel::AtlasTimelinePanel(QWidget* parent) : QWidget(parent) {
  setObjectName("atlasTimelinePanel");
  auto* root = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  root->addWidget(status_strip_);
  summary_ = new QLabel(this);
  summary_->setWordWrap(true);
  root->addWidget(summary_);
  list_ = new QListWidget(this);
  list_->setObjectName("atlasTimelineList");
  list_->setWordWrap(true);
  list_->setTextElideMode(Qt::ElideNone);  // a long event is shown whole, never cut to "…"
  list_->setResizeMode(QListView::Adjust);
  list_->setAlternatingRowColors(true);  // row spacing would cut wrapped text short
  list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  root->addWidget(list_, 1);
  auto* buttons = new QHBoxLayout();
  source_btn_ = new QPushButton(QStringLiteral("Open source"), this);
  source_btn_->setObjectName("atlasTimelineSource");
  entity_btn_ = new QPushButton(QStringLiteral("Show who it names"), this);
  entity_btn_->setObjectName("atlasTimelineEntity");
  buttons->addWidget(source_btn_);
  buttons->addWidget(entity_btn_);
  buttons->addStretch(1);
  root->addLayout(buttons);

  const auto open_source = [this] {
    if (const auto* event = current_event()) {
      emit open_source_requested(qs(event->file), qs(event->anchor), event->line);
    }
  };
  connect(source_btn_, &QPushButton::clicked, this, open_source);
  connect(list_, &QListWidget::itemActivated, this, open_source);
  connect(entity_btn_, &QPushButton::clicked, this, [this] {
    const auto* event = current_event();
    if (event && !event->entity_ids.empty()) emit entity_selected(qs(event->entity_ids.front()));
  });
  connect(list_, &QListWidget::currentRowChanged, this, [this] { sync_buttons(); });
  rebuild();
}

void AtlasTimelinePanel::set_api_client(rp::dashboard::ApiClient* api) { api_ = api; }

void AtlasTimelinePanel::set_search_query(const QString& query) {
  if (query == query_) return;
  query_ = query;
  rebuild();
}

void AtlasTimelinePanel::ensure_loaded() {
  if (!loaded_once_) refresh();
}

void AtlasTimelinePanel::refresh() {
  if (!api_) {
    status_strip_->set_error(QStringLiteral("Control API client not attached; cannot fetch /lore/timeline."));
    return;
  }
  loaded_once_ = true;
  const uint64_t generation = ++fetch_generation_;
  status_strip_->set_loading(QStringLiteral("Loading the timeline…"));
  QPointer<AtlasTimelinePanel> self(this);
  api_->get_json(QStringLiteral("/lore/timeline"), [self, generation](const rp::dashboard::ApiResponse& res) {
    if (!self || generation != self->fetch_generation_) return;
    std::string error;
    if (!res.ok) {
      error = format_timeline_fetch_error(res.status, res.transport_error.toStdString(), res.raw_body.toStdString());
    } else if (self->load_timeline_json(res.raw_body.toStdString(), &error)) {
      return;
    }
    self->loaded_once_ = false;  // try again the next time the tab opens
    self->status_strip_->set_error(qs(error));
  });
}

bool AtlasTimelinePanel::load_timeline_json(const std::string& json_text, std::string* error_out) {
  if (!parse_lore_timeline_json(json_text, timeline_, error_out)) return false;
  loaded_once_ = true;
  status_strip_->clear();
  rebuild();
  return true;
}

QString AtlasTimelinePanel::summary_text() const { return summary_->text(); }

const TimelineEvent* AtlasTimelinePanel::current_event() const {
  const auto* item = list_->currentItem();
  if (!item || !item->data(kEventRole).isValid()) return nullptr;
  const int index = item->data(kEventRole).toInt();
  if (index < 0 || index >= static_cast<int>(timeline_.events.size())) return nullptr;
  return &timeline_.events[static_cast<std::size_t>(index)];
}

void AtlasTimelinePanel::sync_buttons() {
  const auto* event = current_event();
  source_btn_->setEnabled(event && !event->file.empty());
  entity_btn_->setEnabled(event && !event->entity_ids.empty());
}

void AtlasTimelinePanel::rebuild() {
  list_->clear();
  const auto shown = filter_timeline(timeline_, query_.toStdString());
  shown_ = static_cast<int>(shown.size());
  bool first = true;
  TimelineGroup group = TimelineGroup::kSpine;
  for (const auto& event : shown) {
    if (first || event.group != group) {
      first = false;
      group = event.group;
      auto* title = new QListWidgetItem(heading(group), list_);
      title->setFlags(Qt::NoItemFlags);
      QFont bold = list_->font();
      bold.setBold(true);
      title->setFont(bold);
    }
    QString text = qs(event.text);
    if (event.number > 0) text = QStringLiteral("%1. %2").arg(event.number).arg(text);
    for (const auto& placement : event.placements) text += QStringLiteral("\n↳ ") + qs(placement);
    auto* item = new QListWidgetItem(text, list_);
    for (std::size_t i = 0; i < timeline_.events.size(); ++i) {
      if (timeline_.events[i].id == event.id) item->setData(kEventRole, static_cast<int>(i));
    }
    item->setToolTip(QStringLiteral("%1:%2").arg(qs(event.file)).arg(event.line));
  }
  const int total = static_cast<int>(timeline_.events.size());
  summary_->setText(total == 0 ? QStringLiteral("No timeline loaded.")
                               : QStringLiteral("%1 of %2 backstory events. The order is only what the lore bible states.")
                                     .arg(shown_)
                                     .arg(total));
  sync_buttons();
}

}  // namespace rp::dashboard::atlas_shell
