// Agents Home: CA control health and the live Agents screens.

#include "ca_home_screen.hpp"

#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include "core/ca_control.hpp"
#include "net/api_client.hpp"

namespace rp::dashboard::agents {

namespace {

QLabel* card_title(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  QFont f = label->font();
  f.setBold(true);
  label->setFont(f);
  return label;
}

QLabel* muted(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  label->setObjectName("mutedLabel");
  label->setWordWrap(true);
  return label;
}

}  // namespace

CaHomeWidget::CaHomeWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void CaHomeWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { refresh(); });
  layout->addWidget(status_strip_);

  // --- Health card ---------------------------------------------------------
  auto* health_card = new QFrame(this);
  health_card->setObjectName("statCard");
  auto* health_layout = new QVBoxLayout(health_card);
  auto* title_row = new QHBoxLayout();
  title_row->addWidget(card_title(health_card, QStringLiteral("CA control: GET /health")), 1);
  refresh_btn_ = new QPushButton(QStringLiteral("Check now"), health_card);
  refresh_btn_->setObjectName("caHomeRefreshButton");
  connect(refresh_btn_, &QPushButton::clicked, this, [this] { refresh(); });
  title_row->addWidget(refresh_btn_);
  health_layout->addLayout(title_row);
  health_label_ = new QLabel(QStringLiteral("Not checked yet"), health_card);
  health_label_->setObjectName("caHomeHealthLabel");
  health_layout->addWidget(health_label_);
  endpoint_label_ = muted(health_card, QString());
  endpoint_label_->setObjectName("caHomeEndpointLabel");
  health_layout->addWidget(endpoint_label_);
  health_table_ = new QTableWidget(0, 2, health_card);
  health_table_->setObjectName("caHomeHealthTable");
  health_table_->setHorizontalHeaderLabels({QStringLiteral("Key"), QStringLiteral("Value")});
  health_table_->horizontalHeader()->setStretchLastSection(true);
  health_table_->verticalHeader()->setVisible(false);
  health_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  health_table_->setMaximumHeight(160);
  health_layout->addWidget(health_table_);
  health_layout->addWidget(muted(health_card, QStringLiteral(
      "Start or attach CA control on the Server screen. The dashboard only attaches to "
      "a server whose /health says \"service\": \"ca-control\" or asks for sign-in; the port "
      "is one setting (default 8878).")));
  layout->addWidget(health_card);

  // --- Live Agents screens -------------------------------------------------
  auto* screens_card = new QFrame(this);
  screens_card->setObjectName("statCard");
  auto* screens_layout = new QVBoxLayout(screens_card);
  screens_layout->addWidget(card_title(screens_card, QStringLiteral("Agents screens")));
  screens_layout->addWidget(muted(screens_card, QStringLiteral(
      "All live Agents screens available in the sidebar. Double-click any screen to open it.")));
  screens_tree_ = new QTreeWidget(screens_card);
  screens_tree_->setObjectName("caHomeScreensTree");
  screens_tree_->setRootIsDecorated(false);
  screens_tree_->setColumnCount(3);
  screens_tree_->setHeaderLabels(
      {QStringLiteral("Screen"), QStringLiteral("Id"), QStringLiteral("Description")});
  for (const LiveAgentScreen& screen : live_agent_screens()) {
    auto* item = new QTreeWidgetItem(screens_tree_);
    item->setText(0, QString::fromStdString(screen.label));
    item->setText(1, QString::fromStdString(screen.id));
    item->setText(2, QString::fromStdString(screen.summary));
  }
  for (int col = 0; col < 2; ++col) screens_tree_->resizeColumnToContents(col);
  connect(screens_tree_, &QTreeWidget::itemDoubleClicked, this,
          [this](QTreeWidgetItem* item, int) {
            if (!item || !navigate_) return;
            const std::string id = item->text(1).toStdString();
            if (!id.empty()) {
              navigate_(rp::dashboard::NavigationRequest{id, {}});
            }
          });
  screens_layout->addWidget(screens_tree_);
  layout->addWidget(screens_card, 1);
}

void CaHomeWidget::set_api(rp::dashboard::ApiClient* api) { api_ = api; }

void CaHomeWidget::set_navigate(
    std::function<void(const rp::dashboard::NavigationRequest&)> navigate) {
  navigate_ = std::move(navigate);
}

void CaHomeWidget::refresh() {
  if (!api_ || in_flight_) return;
  in_flight_ = true;
  const auto& url = api_->base_url();
  endpoint_label_->setText(QString::fromStdString(url.origin) + QStringLiteral("/health"));
  status_strip_->set_loading(QStringLiteral("Checking CA control..."));
  api_->send(rp::dashboard::ApiRequest{"GET", QStringLiteral("/health"), {}, {}, {}, 3000, false},
             this, [this](const rp::dashboard::ApiResponse& res) {
               in_flight_ = false;
               show_health(describe_health(res.status, res.raw_body.toStdString(),
                                           res.transport_error.toStdString()));
             });
}

void CaHomeWidget::show_health(const HealthView& view) {
  health_label_->setText(QString::fromStdString(view.headline));
  health_label_->setProperty("healthState", static_cast<int>(view.state));
  health_table_->setRowCount(static_cast<int>(view.fields.size()));
  int row = 0;
  for (const auto& [key, value] : view.fields) {
    health_table_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(key)));
    health_table_->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(value)));
    ++row;
  }
  // The card above carries the result. The shared strip's error hint names Rogue Play's
  // `just app control`, so it is only used here while a check is in flight.
  status_strip_->clear();
}

CaHomeScreen::CaHomeScreen(QWidget* parent) { widget_ = new CaHomeWidget(parent); }

rp::dashboard::ScreenDescriptor CaHomeScreen::descriptor() const {
  return {ca::kHomeScreenId, "Agents Home", "Agents",
          "CA control health and the live Agents screens"};
}

void CaHomeScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
  widget_->set_navigate(ctx.navigate);
}

void CaHomeScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->refresh(); }

std::vector<rp::dashboard::ScreenCommand> CaHomeScreen::commands() {
  return {{"ca-home.refresh", "Check CA control health", "Agents", "F5 / Ctrl+R",
           "health control ca agents refresh", [w = widget_]() { w->refresh(); }}};
}

}  // namespace rp::dashboard::agents
