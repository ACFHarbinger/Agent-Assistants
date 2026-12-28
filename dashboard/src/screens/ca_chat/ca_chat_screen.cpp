// Chat: channels, the active channel's posts, and a composer that posts as "human".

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

namespace rp::dashboard::agents {

namespace {

constexpr int kPollMs = 5000;
constexpr int kTimeoutMs = 10000;

QString qs(const std::string& text) { return QString::fromStdString(text); }

QString error_text(const rp::dashboard::ApiResponse& res) {
  if (!res.error.isEmpty()) return res.error;
  if (!res.transport_error.isEmpty()) return res.transport_error;
  return QStringLiteral("HTTP %1").arg(res.status);
}

QString message_text(const chat::Message& m, const std::string& channel,
                     const std::vector<chat::ReadMarker>& markers) {
  QString head = qs(m.from_agent) + QStringLiteral("  ") + qs(chat::recipients_label(m)) +
                 QStringLiteral("  ·  ") + qs(chat::short_time(m.created_at));
  const std::string root = chat::thread_root_id(m, channel);
  if (!root.empty()) head += QStringLiteral("  ·  reply to ") + qs(root.substr(0, 8));
  if (!m.status.empty() && m.status != "pending") head += QStringLiteral("  ·  ") + qs(m.status);
  QString text = head + QStringLiteral("\n") + qs(m.body);
  const auto readers = chat::readers_of(m, markers);
  if (!readers.empty()) {
    QStringList names;
    for (const auto& r : readers) names << qs(r);
    text += QStringLiteral("\nread by ") + names.join(QStringLiteral(", "));
  }
  return text;
}

}  // namespace

CaChatWidget::CaChatWidget(QWidget* parent) : QWidget(parent), link_(this) {
  build_ui();
  channels_ = chat::default_channels();
  rebuild_channel_list();
  rebuild_message_list();
  poll_timer_.setInterval(kPollMs);
  connect(&poll_timer_, &QTimer::timeout, this, [this] { refresh(); });
}

void CaChatWidget::set_api(rp::dashboard::ApiClient* api) {
  link_.use(api);
  api_set_ = api != nullptr;
}

bool CaChatWidget::online() { return api_set_ && link_.has_shared(); }

void CaChatWidget::set_polling(bool on) {
  if (on && online()) {
    poll_timer_.start();
  } else {
    poll_timer_.stop();
  }
}

int CaChatWidget::unread_for(const std::string& channel_id) const {
  const auto it = markers_.find(channel_id);
  const std::string watermark = it == markers_.end() ? std::string() : chat::human_watermark(it->second);
  std::vector<chat::Message> pool = all_rows_;
  if (const auto rows = channel_rows_.find(channel_id); rows != channel_rows_.end()) {
    pool.insert(pool.end(), rows->second.begin(), rows->second.end());
  }
  return chat::unread_count(pool, channel_id, watermark);
}

void CaChatWidget::refresh() {
  if (!online()) return;
  const int serial = ++refresh_serial_;
  status_strip_->set_loading(QStringLiteral("Loading channels and messages..."));
  link_.get(QStringLiteral("/ca/channels"), [this, serial](const rp::dashboard::ApiResponse& res) {
    if (serial != refresh_serial_) return;
    if (!res.ok) return show_error(QStringLiteral("Channels: ") + error_text(res));
    std::vector<chat::Channel> channels;
    std::string error;
    if (!chat::parse_channels(res.raw_body.toStdString(), channels, &error)) {
      return show_error(QStringLiteral("Channels: ") + qs(error));
    }
    show_channels(channels);
    for (const chat::Channel& channel : channels_) {
      const std::string id = channel.id;
      link_.get(qs(chat::read_markers_path(id)), [this, id, serial](const rp::dashboard::ApiResponse& r) {
        if (serial != refresh_serial_) return;
        std::vector<chat::ReadMarker> markers;
        if (r.ok && chat::parse_read_markers(r.raw_body.toStdString(), markers)) {
          show_read_markers(id, markers);
        }
      });
    }
    load_active_channel();
  });
  link_.get(QStringLiteral("/ca/agents"), [this, serial](const rp::dashboard::ApiResponse& res) {
    if (serial != refresh_serial_) return;
    std::vector<chat::AgentEntry> agents;
    if (res.ok && chat::parse_agents(res.raw_body.toStdString(), agents)) show_agents(agents);
  });
  link_.get(QStringLiteral("/ca/messages"), [this, serial](const rp::dashboard::ApiResponse& res) {
    if (serial != refresh_serial_) return;
    std::vector<chat::Message> rows;
    if (!res.ok) return show_error(QStringLiteral("Messages: ") + error_text(res));
    std::string error;
    if (!chat::parse_messages(res.raw_body.toStdString(), rows, &error)) {
      return show_error(QStringLiteral("Messages: ") +
                        qs(error.empty() ? "reply is not a JSON array" : error));
    }
    show_all_messages(rows);
  });
}

void CaChatWidget::load_active_channel() {
  if (!online()) return;
  const std::string id = active_channel_;
  const int serial = ++channel_serial_;
  link_.get(qs(chat::channel_messages_path(id)), [this, id, serial](const rp::dashboard::ApiResponse& res) {
    if (serial != channel_serial_ || id != active_channel_) return;
    if (!res.ok) return show_error(QStringLiteral("#") + qs(id) + QStringLiteral(": ") + error_text(res));
    std::vector<chat::Message> rows;
    std::string error;
    if (!chat::parse_messages(res.raw_body.toStdString(), rows, &error)) return show_error(qs(error));
    status_strip_->settle();
    show_channel_messages(id, rows);
  });
  link_.get(qs(chat::read_markers_path(id)), [this, id, serial](const rp::dashboard::ApiResponse& res) {
    if (serial != channel_serial_ || id != active_channel_) return;
    std::vector<chat::ReadMarker> markers;
    if (res.ok && chat::parse_read_markers(res.raw_body.toStdString(), markers)) {
      show_read_markers(id, markers);
    }
  });
}

void CaChatWidget::show_channels(const std::vector<chat::Channel>& channels) {
  channels_ = channels.empty() ? chat::default_channels() : channels;
  bool found = false;
  for (const auto& channel : channels_) found = found || channel.id == active_channel_;
  if (!found) active_channel_ = channels_.front().id;
  rebuild_channel_list();
  rebuild_message_list();
}

void CaChatWidget::show_agents(const std::vector<chat::AgentEntry>& agents) {
  const QString current = recipient_box_->currentText();
  recipient_box_->clear();
  for (const std::string& choice : chat::recipient_choices(agents)) recipient_box_->addItem(qs(choice));
  const int idx = recipient_box_->findText(current);
  recipient_box_->setCurrentIndex(idx >= 0 ? idx : 0);
}

void CaChatWidget::show_all_messages(const std::vector<chat::Message>& rows) {
  all_rows_ = rows;
  rebuild_channel_list();
  rebuild_message_list();
}

void CaChatWidget::show_channel_messages(const std::string& channel_id,
                                         const std::vector<chat::Message>& rows) {
  channel_rows_[channel_id] = rows;
  rebuild_channel_list();
  if (channel_id == active_channel_) {
    rebuild_message_list();
    maybe_mark_read();
  }
}

void CaChatWidget::show_read_markers(const std::string& channel_id,
                                     const std::vector<chat::ReadMarker>& markers) {
  markers_[channel_id] = markers;
  rebuild_channel_list();
  if (channel_id == active_channel_) rebuild_message_list();
}

void CaChatWidget::show_error(const QString& text) { status_strip_->set_error(text); }

void CaChatWidget::select_channel(const std::string& channel_id) {
  if (channel_id.empty()) return;
  if (channel_id != active_channel_) pending_delete_id_.clear();
  active_channel_ = channel_id;
  clear_reply();
  rebuild_channel_list();
  rebuild_message_list();
  load_active_channel();
}

void CaChatWidget::rebuild_channel_list() {
  QSignalBlocker block(channel_list_);
  channel_list_->clear();
  int active_row = -1;
  for (size_t i = 0; i < channels_.size(); ++i) {
    const chat::Channel& channel = channels_[i];
    auto* item = new QListWidgetItem(qs(chat::channel_label(channel, unread_for(channel.id))));
    item->setData(Qt::UserRole, qs(channel.id));
    item->setToolTip(qs(channel.topic));
    channel_list_->addItem(item);
    if (channel.id == active_channel_) active_row = static_cast<int>(i);
  }
  channel_list_->setCurrentRow(active_row);
  bool builtin = true;
  for (const auto& channel : channels_) {
    if (channel.id == active_channel_) {
      builtin = channel.builtin;
      channel_title_->setText(qs(channel.name.empty() ? "#" + channel.id : channel.name));
      channel_topic_->setText(qs(channel.topic));
    }
  }
  delete_channel_btn_->setEnabled(!builtin && online());
  if (pending_delete_id_ != active_channel_) {
    pending_delete_id_.clear();
    delete_channel_btn_->setText(QStringLiteral("Delete"));
    delete_channel_btn_->setToolTip(QStringLiteral("Built-in channels cannot be deleted"));
  } else if (!pending_delete_id_.empty()) {
    delete_channel_btn_->setText(QStringLiteral("Confirm delete"));
    delete_channel_btn_->setToolTip(QStringLiteral("Click again to delete this channel"));
  }
}

void CaChatWidget::rebuild_message_list() {
  const auto rows = channel_rows_.find(active_channel_);
  const std::vector<chat::Message> empty;
  const bool newest_first = sort_box_->currentData().toBool();
  shown_ = chat::visible_messages(rows == channel_rows_.end() ? empty : rows->second, all_rows_,
                                  active_channel_, search_edit_->text().toStdString(), newest_first);
  const auto markers_it = markers_.find(active_channel_);
  const std::vector<chat::ReadMarker> no_markers;
  const auto& markers = markers_it == markers_.end() ? no_markers : markers_it->second;
  const QString selected = message_list_->currentItem()
                               ? message_list_->currentItem()->data(Qt::UserRole).toString()
                               : QString();
  message_list_->clear();
  for (const chat::Message& m : shown_) {
    auto* item = new QListWidgetItem(message_text(m, active_channel_, markers));
    item->setData(Qt::UserRole, qs(m.id));
    message_list_->addItem(item);
    if (qs(m.id) == selected) message_list_->setCurrentItem(item);
  }
  if (shown_.empty()) {
    auto* item = new QListWidgetItem(
        search_edit_->text().isEmpty()
            ? QStringLiteral("No messages in this channel yet. Write one below.")
            : QStringLiteral("No messages match the search."));
    item->setFlags(Qt::NoItemFlags);
    message_list_->addItem(item);
  }
  if (newest_first) {
    message_list_->scrollToTop();
  } else {
    message_list_->scrollToBottom();
  }
  reply_btn_->setEnabled(!message_list_->selectedItems().isEmpty());
}

void CaChatWidget::maybe_mark_read() {
  if (!online()) return;
  const auto rows = channel_rows_.find(active_channel_);
  if (rows == channel_rows_.end()) return;
  const std::string latest = chat::latest_created_at(chat::unique_channel_posts(rows->second, active_channel_));
  const auto markers = markers_.find(active_channel_);
  const std::string watermark =
      markers == markers_.end() ? std::string() : chat::human_watermark(markers->second);
  if (latest.empty() || watermark >= latest) return;
  const std::string id = active_channel_;
  link_.post(QStringLiteral("/ca/messages/read"), QByteArray::fromStdString(chat::mark_read_body(id)),
             [this, id](const rp::dashboard::ApiResponse& res) {
               if (!res.ok) return;
               link_.get(qs(chat::read_markers_path(id)), [this, id](const rp::dashboard::ApiResponse& r) {
                 std::vector<chat::ReadMarker> markers;
                 if (r.ok && chat::parse_read_markers(r.raw_body.toStdString(), markers)) {
                   show_read_markers(id, markers);
                 }
               });
             });
}

void CaChatWidget::start_reply() {
  QListWidgetItem* item = message_list_->currentItem();
  if (!item) return;
  const std::string id = item->data(Qt::UserRole).toString().toStdString();
  for (const chat::Message& m : shown_) {
    if (m.id != id) continue;
    const std::string root = chat::thread_root_id(m, active_channel_);
    reply_root_ = root.empty() ? m.id : root;
    QString preview = qs(m.body).left(80);
    if (m.body.size() > 80) preview += QStringLiteral("...");
    reply_banner_->setText(QStringLiteral("Replying to ") + qs(m.from_agent) + QStringLiteral(": ") + preview);
    cancel_reply_btn_->setVisible(true);
    composer_->setFocus();
    return;
  }
}

void CaChatWidget::clear_reply() {
  reply_root_.clear();
  reply_banner_->clear();
  cancel_reply_btn_->setVisible(false);
}

void CaChatWidget::send_message() {
  const QString text = composer_->toPlainText().trimmed();
  if (text.isEmpty() || !online()) return;
  const std::string uuid = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
  const std::string body = chat::send_body(active_channel_, text.toStdString(),
                                           recipient_box_->currentText().toStdString(), reply_root_, uuid);
  send_btn_->setEnabled(false);
  link_.post(QStringLiteral("/ca/messages"), QByteArray::fromStdString(body),
             [this](const rp::dashboard::ApiResponse& res) {
               send_btn_->setEnabled(true);
               if (!res.ok) return show_error(QStringLiteral("Send failed: ") + error_text(res));
               composer_->clear();
               clear_reply();
               status_strip_->clear();
               refresh();
             });
}

void CaChatWidget::create_channel() {
  const QString name = new_channel_edit_->text().trimmed();
  if (name.isEmpty() || !online()) return;
  link_.post(QStringLiteral("/ca/channels"),
             QByteArray::fromStdString(chat::create_channel_body(name.toStdString())),
             [this](const rp::dashboard::ApiResponse& res) {
               if (!res.ok) return show_error(QStringLiteral("Create channel: ") + error_text(res));
               new_channel_edit_->clear();
               const std::string id = chat::reply_id(res.raw_body.toStdString());
               if (!id.empty()) active_channel_ = id;
               refresh();
             });
}

void CaChatWidget::delete_channel() {
  if (!online()) return;
  for (const auto& channel : channels_) {
    if (channel.id != active_channel_ || channel.builtin) continue;
    if (pending_delete_id_ != channel.id) {
      pending_delete_id_ = channel.id;
      delete_channel_btn_->setText(QStringLiteral("Confirm delete"));
      delete_channel_btn_->setToolTip(QStringLiteral("Click again to delete this channel"));
      return;
    }
    pending_delete_id_.clear();
    delete_channel_btn_->setText(QStringLiteral("Delete"));
    delete_channel_btn_->setToolTip(QStringLiteral("Built-in channels cannot be deleted"));
    rp::dashboard::ApiRequest request;
    request.verb = "DELETE";
    request.path = qs(chat::delete_channel_path(channel.id));
    link_.send(request, [this](const rp::dashboard::ApiResponse& res) {
      if (!res.ok) return show_error(QStringLiteral("Delete channel: ") + error_text(res));
      active_channel_ = "general";
      refresh();
    });
    return;
  }
}

// ---------------------------------------------------------------------------- screen

CaChatScreen::CaChatScreen(QWidget* parent) { widget_ = new CaChatWidget(parent); }

rp::dashboard::ScreenDescriptor CaChatScreen::descriptor() const {
  return {"ca-chat", "Chat", "Agents", "Team channels: read, search, reply and post as human"};
}

void CaChatScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void CaChatScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  if (auto it = request.params.find("channel"); it != request.params.end() && !it->second.empty()) {
    widget_->select_channel(it->second);
  }
  widget_->refresh();
  widget_->set_polling(true);
}

void CaChatScreen::on_deactivated() { widget_->set_polling(false); }

std::vector<rp::dashboard::ScreenCommand> CaChatScreen::commands() {
  return {{"ca-chat.refresh", "Refresh chat", "Chat", "", "chat channels messages reload",
           [w = widget_]() { w->refresh(); }},
          {"ca-chat.send", "Send chat message", "Chat", "Ctrl+Enter", "chat post send",
           [w = widget_]() { w->send_message(); }}};
}

std::vector<rp::dashboard::ShortcutHint> CaChatScreen::shortcuts() const {
  return {{"Ctrl+Enter", "Send the message in the composer", "Chat"}};
}

}  // namespace rp::dashboard::agents
