#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "screens/server_path/server_path_dialog.hpp"

using namespace rp::dashboard;
using server_path::Pick;
using server_path::ServerPathDialog;

namespace {

void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "FAIL: %s\n", what);
  std::exit(1);
}

// A server with /srv/work (one folder "alpha", one file "model.gguf") and /srv.
class FakeServer : public ca_overview_ops::CaTransport {
 public:
  int refuse = 0;  // answer every request with this status
  std::vector<std::string> asked;

  void send(const std::string& verb, const std::string& path, const std::string&,
            ca_overview_ops::CaReplyFn done) override {
    check(verb == "GET", "the picker only reads");
    asked.push_back(path);
    if (refuse) return done({refuse, R"({"error": "no"})", ""});
    if (path == "/fs/roots") return done({200, R"({"roots": [{"label": "Work", "path": "/srv/work"}]})", ""});
    if (path == "/fs/list?path=%2Fsrv%2Fwork") {
      return done({200, R"({"path": "/srv/work", "parent": "/srv", "dirs": [{"name": "alpha"}],
                             "files": [{"name": "model.gguf"}], "truncated": false})", ""});
    }
    if (path == "/fs/list?path=%2Fsrv%2Fwork%2Falpha") {
      return done({200, R"({"path": "/srv/work/alpha", "parent": "/srv/work", "dirs": [], "files": []})", ""});
    }
    if (path == "/fs/list?path=%2Fsrv%2Fwork%2Fmodel.gguf") return done({400, R"({"error": "a file"})", ""});
    done({404, R"({"error": "path not found"})", ""});
  }
};

struct Parts {
  QListWidget* list;
  QPushButton* choose;
  QPushButton* up;
  QLabel* notice;
  explicit Parts(QWidget& d)
      : list(d.findChild<QListWidget*>("serverPathList")), choose(d.findChild<QPushButton*>("serverPathChoose")),
        up(d.findChild<QPushButton*>("serverPathUp")), notice(d.findChild<QLabel*>("serverPathNotice")) {
    check(list && choose && up && notice, "widgets exist");
  }
};

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);

  {  // Folder: files are not offered; nothing selected chooses the folder shown.
    FakeServer server;
    ServerPathDialog dialog(server, Pick::Folder, {});
    Parts ui(dialog);
    check(dialog.folder() == "/srv/work" && ui.list->count() == 1, "starts at the first root, folders only");
    check(ui.choose->isEnabled() && ui.choose->text() == "Choose this folder", "the shown folder can be chosen");
    emit ui.list->itemActivated(ui.list->item(0));
    check(dialog.folder() == "/srv/work/alpha", "opening a folder");
    ui.up->click();
    check(dialog.folder() == "/srv/work", "and back up");
    ui.list->setCurrentRow(0);
    ui.choose->click();
    check(dialog.result() == QDialog::Accepted && dialog.chosen() == "/srv/work/alpha", "a selected folder");
  }
  {  // File: a folder opens, only a file can be chosen; a file as the start opens its folder.
    FakeServer server;
    ServerPathDialog dialog(server, Pick::File, "/srv/work/model.gguf");
    Parts ui(dialog);
    check(dialog.folder() == "/srv/work" && ui.list->count() == 2, "the folder around the starting file");
    check(!ui.choose->isEnabled(), "a folder is not a file");
    ui.list->setCurrentRow(0);
    check(ui.choose->text() == "Open", "a selected folder opens");
    ui.choose->click();
    check(dialog.folder() == "/srv/work/alpha" && dialog.result() != QDialog::Accepted, "opened, not chosen");
    ui.up->click();
    ui.list->setCurrentRow(1);
    ui.choose->click();
    check(dialog.chosen() == "/srv/work/model.gguf", "the file");
  }
  {  // A partner account is told why nothing shows.
    FakeServer server;
    server.refuse = 403;
    ServerPathDialog dialog(server, Pick::Folder, {});
    Parts ui(dialog);
    check(ui.notice->text().contains("overseer") && !ui.choose->isEnabled(), "refused");
  }
  {  // The button inside a field opens the picker and writes the choice back.
    FakeServer server;
    QWidget window;
    auto* edit = new QLineEdit(&window);
    int done = 0;
    QAction* action = server_path::add_server_browse(edit, &server, Pick::Folder, [&done] { ++done; });
    action->trigger();
    auto* dialog = window.findChild<ServerPathDialog*>();
    check(dialog != nullptr && dialog->isVisible(), "the picker opened");
    Parts(*dialog).choose->click();
    check(edit->text() == "/srv/work" && done == 1, "the field has the choice and was told once");
  }
  {  // The picker goes with its field: it keeps a reference to the transport the field's screen owns.
    FakeServer server;
    QWidget window;
    auto* screen = new QWidget(&window);
    auto* edit = new QLineEdit(screen);
    server_path::add_server_browse(edit, &server, Pick::Folder)->trigger();
    check(window.findChild<ServerPathDialog*>() != nullptr, "the picker opened");
    delete screen;
    check(window.findChild<ServerPathDialog*>() == nullptr, "no picker is left once its field is gone");
  }
  std::puts("server_path_dialog_test: PASS");
  return 0;
}
