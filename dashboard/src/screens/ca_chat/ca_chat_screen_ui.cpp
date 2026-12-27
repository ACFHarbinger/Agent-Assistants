// Chat: the widget layout.

#include "ca_chat_screen.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QShortcut>
#include <QSplitter>
#include <QUuid>
#include <QVBoxLayout>

#include "core/json/json_util.hpp"
#include "net/api_client.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::agents {

namespace {

QLabel* card_title(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  QFont f = label->font();
  f.setBold(true);
  label->setFont(f);
  return label;
}

}  // namespace

void CaChatWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { refresh(); });
  layout->addWidget(status_strip_);

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setObjectName("caChatSplitter");

  // --- Channels --------------------------------------------------------------
  auto* side = new QFrame(splitter);
  side->setObjectName("statCard");
  auto* side_layout = new QVBoxLayout(side);
  side_layout->addWidget(card_title(side, QStringLiteral("Channels")));
  channel_list_ = new QListWidget(side);
  channel_list_->setObjectName("caChatChannelList");
  connect(channel_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0 || row >= static_cast<int>(channels_.size())) return;
    if (channels_[static_cast<size_t>(row)].id != active_channel_) {
      select_channel(channels_[static_cast<size_t>(row)].id);
    }
  });
  side_layout->addWidget(channel_list_, 1);
  new_channel_edit_ = new QLineEdit(side);
  new_channel_edit_->setObjectName("caChatNewChannelEdit");
  new_channel_edit_->setPlaceholderText(QStringLiteral("New channel name"));
  side_layout->addWidget(new_channel_edit_);
  auto* channel_buttons = new QHBoxLayout();
  create_channel_btn_ = new QPushButton(QStringLiteral("Create"), side);
  create_channel_btn_->setObjectName("caChatCreateChannelButton");
  connect(create_channel_btn_, &QPushButton::clicked, this, [this] { create_channel(); });
  connect(new_channel_edit_, &QLineEdit::returnPressed, this, [this] { create_channel(); });
  delete_channel_btn_ = new QPushButton(QStringLiteral("Delete"), side);
  delete_channel_btn_->setObjectName("caChatDeleteChannelButton");
  delete_channel_btn_->setToolTip(QStringLiteral("Built-in channels cannot be deleted"));
  connect(delete_channel_btn_, &QPushButton::clicked, this, [this] { delete_channel(); });
  channel_buttons->addWidget(create_channel_btn_);
  channel_buttons->addWidget(delete_channel_btn_);
  side_layout->addLayout(channel_buttons);

  // --- Conversation ----------------------------------------------------------
  auto* main = new QFrame(splitter);
  main->setObjectName("statCard");
  auto* main_layout = new QVBoxLayout(main);
  auto* head = new QHBoxLayout();
  auto* titles = new QVBoxLayout();
  channel_title_ = card_title(main, QStringLiteral("#general"));
  channel_title_->setObjectName("caChatChannelTitle");
  channel_topic_ = new QLabel(main);
  channel_topic_->setObjectName("mutedLabel");
  channel_topic_->setWordWrap(true);
  titles->addWidget(channel_title_);
  titles->addWidget(channel_topic_);
  head->addLayout(titles, 1);
  search_edit_ = new QLineEdit(main);
  search_edit_->setObjectName("caChatSearchEdit");
  search_edit_->setPlaceholderText(QStringLiteral("Search this channel"));
  search_edit_->setClearButtonEnabled(true);
  connect(search_edit_, &QLineEdit::textChanged, this, [this] { rebuild_message_list(); });
  head->addWidget(search_edit_);
  sort_box_ = new QComboBox(main);
  sort_box_->setObjectName("caChatSortBox");
  sort_box_->addItem(QStringLiteral("Newest first"), true);
  sort_box_->addItem(QStringLiteral("Oldest first"), false);
  connect(sort_box_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this] { rebuild_message_list(); });
  head->addWidget(sort_box_);
  refresh_btn_ = new QPushButton(QStringLiteral("Refresh"), main);
  refresh_btn_->setObjectName("caChatRefreshButton");
  connect(refresh_btn_, &QPushButton::clicked, this, [this] { refresh(); });
  head->addWidget(refresh_btn_);
  main_layout->addLayout(head);

  message_list_ = new QListWidget(main);
  message_list_->setObjectName("caChatMessageList");
  message_list_->setWordWrap(true);
  ui::theme_list_gap(message_list_, "space_xs");
  message_list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  message_list_->setSelectionMode(QAbstractItemView::SingleSelection);
  connect(message_list_, &QListWidget::itemSelectionChanged, this,
          [this] { reply_btn_->setEnabled(!message_list_->selectedItems().isEmpty()); });
  main_layout->addWidget(message_list_, 1);

  auto* reply_row = new QHBoxLayout();
  reply_banner_ = new QLabel(main);
  reply_banner_->setObjectName("mutedLabel");
  reply_banner_->setWordWrap(true);
  reply_row->addWidget(reply_banner_, 1);
  reply_btn_ = new QPushButton(QStringLiteral("Reply in thread"), main);
  reply_btn_->setObjectName("caChatReplyButton");
  reply_btn_->setEnabled(false);
  connect(reply_btn_, &QPushButton::clicked, this, [this] { start_reply(); });
  reply_row->addWidget(reply_btn_);
  cancel_reply_btn_ = new QPushButton(QStringLiteral("Cancel reply"), main);
  cancel_reply_btn_->setVisible(false);
  connect(cancel_reply_btn_, &QPushButton::clicked, this, [this] { clear_reply(); });
  reply_row->addWidget(cancel_reply_btn_);
  main_layout->addLayout(reply_row);

  auto* compose_row = new QHBoxLayout();
  composer_ = new QPlainTextEdit(main);
  composer_->setObjectName("caChatComposer");
  composer_->setPlaceholderText(QStringLiteral("Message the channel (Ctrl+Enter sends)"));
  composer_->setMaximumHeight(90);
  compose_row->addWidget(composer_, 1);
  auto* send_col = new QVBoxLayout();
  recipient_box_ = new QComboBox(main);
  recipient_box_->setObjectName("caChatRecipientBox");
  recipient_box_->addItem(QStringLiteral("team"));
  recipient_box_->setToolTip(QStringLiteral("Recipient: the whole team or one agent"));
  send_col->addWidget(recipient_box_);
  send_btn_ = new QPushButton(QStringLiteral("Send"), main);
  send_btn_->setObjectName("caChatSendButton");
  connect(send_btn_, &QPushButton::clicked, this, [this] { send_message(); });
  send_col->addWidget(send_btn_);
  compose_row->addLayout(send_col);
  main_layout->addLayout(compose_row);
  auto* send_shortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), composer_);
  send_shortcut->setContext(Qt::WidgetShortcut);
  connect(send_shortcut, &QShortcut::activated, this, [this] { send_message(); });

  splitter->addWidget(side);
  splitter->addWidget(main);
  splitter->setStretchFactor(0, 0);
  splitter->setStretchFactor(1, 1);
  splitter->setSizes({240, 760});
  layout->addWidget(splitter, 1);
}

}  // namespace rp::dashboard::agents
