#pragma once

// Choosing a file or folder on the machine the control server runs on, which need not be this
// one. Reads GET /fs/roots and GET /fs/list (names, sizes and dates only; overseer accounts).

#include <QDialog>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>

#include "screens/ca_overview/ca_common.hpp"

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace rp::dashboard::server_path {

enum class Pick { Folder, File };

class ServerPathDialog : public QDialog {
  Q_OBJECT

 public:
  // Only for fields whose value goes to the server. A path this computer opens itself (the
  // Extract source, a terminal's folder) must not be chosen here.
  // `start` is opened first: a folder, or a file whose folder is opened. Empty starts at the
  // server's first root. `transport` must outlive the dialog.
  ServerPathDialog(ca_overview_ops::CaTransport& transport, Pick pick, const QString& start, QWidget* parent = nullptr);

  QString chosen() const { return chosen_; }  // set once accepted
  QString folder() const { return folder_; }  // the folder being shown

 private:
  void load_roots();
  void open(const QString& path, bool fall_back_to_parent = false);
  void show_listing(const QByteArray& body);
  void say_error(const ca_overview_ops::CaReply& reply);
  QString selected_path(bool* is_folder) const;
  void sync_choose();
  void choose();

  ca_overview_ops::CaTransport& transport_;
  Pick pick_;
  QString folder_;
  QString parent_;
  QString start_;
  QString chosen_;
  uint64_t generation_ = 0;

  QComboBox* roots_ = nullptr;
  QLabel* where_ = nullptr;
  QLabel* notice_ = nullptr;
  QListWidget* list_ = nullptr;
  QPushButton* up_ = nullptr;
  QPushButton* choose_ = nullptr;
};

// Adds a "browse the server" button inside `edit`. A choice replaces the text, then runs `done`.
QAction* add_server_browse(QLineEdit* edit, ca_overview_ops::CaTransport* transport, Pick pick,
                           std::function<void()> done = {});

}  // namespace rp::dashboard::server_path
