#include "screens/server_path/server_path_dialog.hpp"

#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

namespace rp::dashboard::server_path {

namespace {

constexpr int kPathRole = Qt::UserRole;
constexpr int kFolderRole = Qt::UserRole + 1;

QString join(const QString& folder, const QString& name) {
  return folder.endsWith('/') ? folder + name : folder + '/' + name;
}

std::string list_route(const QString& path) {
  return "/fs/list?path=" + QUrl::toPercentEncoding(path).toStdString();
}

QJsonObject object_of(const QByteArray& body) { return QJsonDocument::fromJson(body).object(); }

}  // namespace

ServerPathDialog::ServerPathDialog(ca_overview_ops::CaTransport& transport, Pick pick, const QString& start,
                                   QWidget* parent)
    : QDialog(parent), transport_(transport), pick_(pick), start_(start.trimmed()) {
  setObjectName("serverPathDialog");
  setWindowTitle(pick == Pick::Folder ? QStringLiteral("Choose a folder on the server")
                                      : QStringLiteral("Choose from the server's files"));
  resize(560, 440);
  auto* root = new QVBoxLayout(this);

  auto* top = new QHBoxLayout();
  up_ = new QPushButton(QStringLiteral("Up"), this);
  up_->setObjectName("serverPathUp");
  up_->setAutoDefault(false);
  roots_ = new QComboBox(this);
  roots_->setObjectName("serverPathRoots");
  top->addWidget(up_);
  top->addWidget(roots_, 1);
  root->addLayout(top);

  where_ = new QLabel(this);
  where_->setObjectName("serverPathWhere");
  where_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  where_->setWordWrap(true);
  where_->setTextFormat(Qt::PlainText);
  root->addWidget(where_);
  list_ = new QListWidget(this);
  list_->setObjectName("serverPathList");
  root->addWidget(list_, 1);
  notice_ = new QLabel(this);
  notice_->setObjectName("serverPathNotice");
  notice_->setWordWrap(true);
  notice_->setTextFormat(Qt::PlainText);
  root->addWidget(notice_);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
  choose_ = buttons->addButton(QStringLiteral("Choose"), QDialogButtonBox::AcceptRole);
  choose_->setObjectName("serverPathChoose");
  choose_->setText(QStringLiteral("Choose this folder"));  // the widest of its labels
  choose_->setMinimumWidth(choose_->sizeHint().width());
  root->addWidget(buttons);

  connect(buttons, &QDialogButtonBox::accepted, this, [this] { choose(); });
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(up_, &QPushButton::clicked, this, [this] {
    if (!parent_.isEmpty()) open(parent_);
  });
  connect(roots_, &QComboBox::activated, this, [this](int index) { open(roots_->itemData(index).toString()); });
  connect(list_, &QListWidget::currentRowChanged, this, [this] { sync_choose(); });
  connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    if (item->data(kFolderRole).toBool()) {
      open(item->data(kPathRole).toString());
    } else {
      choose();
    }
  });

  sync_choose();
  load_roots();
}

void ServerPathDialog::load_roots() {
  notice_->setText(QStringLiteral("Asking the server…"));
  QPointer<ServerPathDialog> self(this);
  transport_.send("GET", "/fs/roots", "", [self](const ca_overview_ops::CaReply& reply) {
    if (!self) return;
    if (reply.status != 200) {
      self->say_error(reply);
      return;
    }
    const QJsonArray roots = object_of(QByteArray::fromStdString(reply.body)).value("roots").toArray();
    for (const auto& value : roots) {
      const QJsonObject one = value.toObject();
      self->roots_->addItem(one.value("label").toString(), one.value("path").toString());
    }
    if (self->start_.startsWith('/')) {
      self->open(self->start_, true);
    } else if (self->roots_->count() > 0) {
      self->open(self->roots_->itemData(0).toString());
    } else {
      self->notice_->setText(QStringLiteral("The server offered no folders to start from."));
    }
  });
}

void ServerPathDialog::open(const QString& path, bool fall_back_to_parent) {
  const uint64_t generation = ++generation_;
  notice_->setText(QStringLiteral("Loading…"));
  QPointer<ServerPathDialog> self(this);
  transport_.send("GET", list_route(path), "", [self, generation, path, fall_back_to_parent](
                                                   const ca_overview_ops::CaReply& reply) {
    if (!self || generation != self->generation_) return;
    if (reply.status == 200) {
      self->show_listing(QByteArray::fromStdString(reply.body));
      return;
    }
    // A starting value that is a file, or no longer there: open the folder around it.
    const int slash = path.lastIndexOf('/');
    if (fall_back_to_parent && (reply.status == 400 || reply.status == 404) && slash >= 0 && path.size() > 1) {
      self->open(slash == 0 ? QStringLiteral("/") : path.left(slash), true);
      return;
    }
    self->say_error(reply);
  });
}

void ServerPathDialog::show_listing(const QByteArray& body) {
  const QJsonObject listing = object_of(body);
  folder_ = listing.value("path").toString();
  parent_ = listing.value("parent").toString();
  list_->clear();
  const auto add = [this](const QString& name, bool is_folder) {
    auto* item = new QListWidgetItem(
        style()->standardIcon(is_folder ? QStyle::SP_DirIcon : QStyle::SP_FileIcon), name, list_);
    item->setData(kPathRole, join(folder_, name));
    item->setData(kFolderRole, is_folder);
  };
  for (const auto& value : listing.value("dirs").toArray()) add(value.toObject().value("name").toString(), true);
  if (pick_ != Pick::Folder) {
    for (const auto& value : listing.value("files").toArray()) add(value.toObject().value("name").toString(), false);
  }
  where_->setText(folder_);
  notice_->setText(listing.value("truncated").toBool()
                       ? QStringLiteral("Too many entries to show them all.")
                       : list_->count() == 0 ? QStringLiteral("Nothing to choose here.") : QString());
  sync_choose();
}

void ServerPathDialog::say_error(const ca_overview_ops::CaReply& reply) {
  QString text = object_of(QByteArray::fromStdString(reply.body)).value("error").toString();
  if (reply.status == 403) {
    text = QStringLiteral("The server would not list this (only overseer accounts may browse its files).");
  } else if (reply.status == 0) {
    text = QStringLiteral("The server cannot be reached: %1").arg(QString::fromStdString(reply.transport_error));
  } else if (text.isEmpty()) {
    text = QStringLiteral("The server answered HTTP %1.").arg(reply.status);
  }
  notice_->setText(text);
}

QString ServerPathDialog::selected_path(bool* is_folder) const {
  const auto* item = list_->currentItem();
  *is_folder = item && item->data(kFolderRole).toBool();
  return item ? item->data(kPathRole).toString() : QString();
}

void ServerPathDialog::sync_choose() {
  bool is_folder = false;
  const QString selected = selected_path(&is_folder);
  // With nothing selected, "Choose" takes the folder being shown, where folders are wanted.
  const bool here = !folder_.isEmpty() && pick_ == Pick::Folder;
  choose_->setEnabled(selected.isEmpty() ? here : true);
  up_->setEnabled(!parent_.isEmpty());
  choose_->setText(!selected.isEmpty() && is_folder && pick_ == Pick::File ? QStringLiteral("Open")
                   : selected.isEmpty() && here                          ? QStringLiteral("Choose this folder")
                                                                         : QStringLiteral("Choose"));
}

void ServerPathDialog::choose() {
  bool is_folder = false;
  const QString selected = selected_path(&is_folder);
  if (is_folder && pick_ == Pick::File) {
    open(selected);
    return;
  }
  chosen_ = selected.isEmpty() ? (pick_ == Pick::File ? QString() : folder_) : selected;
  if (!chosen_.isEmpty()) accept();
}

QAction* add_server_browse(QLineEdit* edit, ca_overview_ops::CaTransport* transport, Pick pick,
                           std::function<void()> done) {
  QAction* action = edit->addAction(edit->style()->standardIcon(QStyle::SP_DirOpenIcon), QLineEdit::TrailingPosition);
  action->setObjectName("serverBrowse");
  action->setText(QStringLiteral("Browse the server…"));
  action->setToolTip(QStringLiteral("Browse the files on the server"));
  QObject::connect(action, &QAction::triggered, edit, [edit, transport, pick, done = std::move(done)] {
    // open(), not exec(): the window under the dialog may be torn down while it is up.
    auto* dialog = new ServerPathDialog(*transport, pick, edit->text(), edit->window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    // The window may outlive the screen that owns the field and the transport.
    QObject::connect(edit, &QObject::destroyed, dialog, [dialog] { delete dialog; });
    QObject::connect(dialog, &QDialog::accepted, edit, [edit, dialog, done] {
      edit->setText(dialog->chosen());
      if (done) done();
    });
    dialog->QDialog::open();
  });
  return action;
}

}  // namespace rp::dashboard::server_path
