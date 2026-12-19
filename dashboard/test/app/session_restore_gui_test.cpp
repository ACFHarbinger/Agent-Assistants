// Offscreen GUI test verifying application state save on shutdown and scoped
// restore on startup: whole_app, current_category, current_tab, and off, plus
// lazy unvisited screen preservation and password-field exclusion.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLineEdit>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <unistd.h>

#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

#include "app/main_window.hpp"
#include "app/session_state.hpp"
#include "core/local_account.hpp"
#include "core/settings_store.hpp"
#include "support/isolated_settings.hpp"
#include "ui/frame/layout_store.hpp"

namespace {

using namespace rp::dashboard;

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (cond) {
    std::cout << "ok: " << msg << "\n";
  } else {
    ++g_failures;
    std::cerr << "SESSION RESTORE GUI FAIL: " << msg << "\n";
  }
}

void pump() {
  for (int i = 0; i < 4; ++i) {
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  }
}

class FakeStatefulScreen final : public Screen {
 public:
  FakeStatefulScreen(ScreenDescriptor desc, QString default_text, int default_spin,
                     bool default_check, int default_tab, QWidget* parent = nullptr)
      : desc_(std::move(desc)),
        default_text_(std::move(default_text)),
        default_spin_(default_spin),
        default_check_(default_check),
        default_tab_(default_tab),
        parent_(parent) {}

  ScreenDescriptor descriptor() const override { return desc_; }

  QWidget* widget() override {
    ensure_built();
    return root_;
  }

  void attach(const ScreenContext& ctx) override {
    ctx_ = ctx;
    ensure_built();
    const QString filter_val =
        common::LayoutStore::load_filter_string(desc_.id, "search", default_text_);
    filter_edit_->setText(filter_val);
  }

  QLineEdit* text_edit() {
    ensure_built();
    return text_edit_;
  }
  QLineEdit* secret_edit() {
    ensure_built();
    return secret_edit_;
  }
  QLineEdit* filter_edit() {
    ensure_built();
    return filter_edit_;
  }
  QSpinBox* spin() {
    ensure_built();
    return spin_;
  }
  QCheckBox* toggle() {
    ensure_built();
    return toggle_;
  }
  QComboBox* combo() {
    ensure_built();
    return combo_;
  }
  QTabWidget* tabs() {
    ensure_built();
    return tabs_;
  }

 private:
  void ensure_built() {
    if (root_) return;
    root_ = new QWidget(parent_);
    auto* lay = new QVBoxLayout(root_);
    text_edit_ = new QLineEdit(default_text_, root_);
    text_edit_->setObjectName("noteEdit");
    secret_edit_ = new QLineEdit(root_);
    secret_edit_->setObjectName("secretEdit");
    secret_edit_->setEchoMode(QLineEdit::Password);
    filter_edit_ = new QLineEdit(default_text_, root_);
    filter_edit_->setObjectName("filterEdit");
    spin_ = new QSpinBox(root_);
    spin_->setObjectName("countSpin");
    spin_->setRange(0, 999);
    spin_->setValue(default_spin_);
    toggle_ = new QCheckBox("Enabled", root_);
    toggle_->setObjectName("flagCheck");
    toggle_->setChecked(default_check_);
    combo_ = new QComboBox(root_);
    combo_->setObjectName("modeCombo");
    combo_->addItem("Alpha", "alpha");
    combo_->addItem("Beta", "beta");
    combo_->addItem("Gamma", "gamma");
    tabs_ = new QTabWidget(root_);
    tabs_->setObjectName("subTabs");
    tabs_->addTab(new QWidget(tabs_), "Tab 0");
    tabs_->addTab(new QWidget(tabs_), "Tab 1");
    tabs_->setCurrentIndex(default_tab_);

    lay->addWidget(text_edit_);
    lay->addWidget(secret_edit_);
    lay->addWidget(filter_edit_);
    lay->addWidget(spin_);
    lay->addWidget(toggle_);
    lay->addWidget(combo_);
    lay->addWidget(tabs_);
  }

  ScreenDescriptor desc_;
  QString default_text_;
  int default_spin_;
  bool default_check_;
  int default_tab_;
  QWidget* parent_ = nullptr;
  ScreenContext ctx_{};
  QWidget* root_ = nullptr;
  QLineEdit* text_edit_ = nullptr;
  QLineEdit* secret_edit_ = nullptr;
  QLineEdit* filter_edit_ = nullptr;
  QSpinBox* spin_ = nullptr;
  QCheckBox* toggle_ = nullptr;
  QComboBox* combo_ = nullptr;
  QTabWidget* tabs_ = nullptr;
};

struct TestRig {
  std::filesystem::path data_root;
  std::string layout_ini;
  SettingsStore* prefs;
  std::unique_ptr<MainWindow> window = nullptr;
  FakeStatefulScreen* a1 = nullptr;
  FakeStatefulScreen* a2 = nullptr;
  FakeStatefulScreen* b1 = nullptr;

  void build(bool create_a1 = true, bool create_a2 = true, bool create_b1 = true) {
    window = std::make_unique<MainWindow>(nullptr, prefs, nullptr, data_root.string(),
                                          data_root.string(), std::nullopt, data_root.string(),
                                          layout_ini);
    auto make_factory = [this](ScreenDescriptor desc, QString txt, int spin, bool chk, int tab,
                               FakeStatefulScreen** slot) {
      ScreenDescriptor copy = desc;
      window->register_screen_factory(
          std::move(desc), [this, txt, spin, chk, tab, slot, copy]() mutable {
            auto s = std::make_unique<FakeStatefulScreen>(copy, txt, spin, chk, tab,
                                                          window->centralWidget());
            *slot = s.get();
            return s;
          });
    };
    a1 = nullptr;
    a2 = nullptr;
    b1 = nullptr;
    if (create_a1) {
      make_factory({"alpha_one", "Alpha One", "Cat Alpha", "First alpha tab"}, "def-a1", 10, false,
                   0, &a1);
    }
    if (create_a2) {
      make_factory({"alpha_two", "Alpha Two", "Cat Alpha", "Second alpha tab"}, "def-a2", 20, false,
                   0, &a2);
    }
    if (create_b1) {
      make_factory({"beta_one", "Beta One", "Cat Beta", "Beta tab"}, "def-b1", 30, false, 0, &b1);
    }
    window->resize(1280, 800);
    window->show();
    pump();
  }

  void mutate_all_and_leave_on_a1() {
    window->navigate_to("beta_one");
    pump();
    b1->text_edit()->setText("edited-b1");
    b1->secret_edit()->setText("TOP_SECRET_VALUE_999");
    b1->spin()->setValue(333);
    b1->toggle()->setChecked(true);
    b1->combo()->setCurrentIndex(2);
    b1->tabs()->setCurrentIndex(1);
    b1->filter_edit()->setText("filter-b1");
    common::LayoutStore::save_filter_string("beta_one", "search", "filter-b1");

    window->navigate_to("alpha_two");
    pump();
    a2->text_edit()->setText("edited-a2");
    a2->spin()->setValue(222);
    a2->toggle()->setChecked(true);
    a2->combo()->setCurrentIndex(1);
    a2->tabs()->setCurrentIndex(1);
    a2->filter_edit()->setText("filter-a2");
    common::LayoutStore::save_filter_string("alpha_two", "search", "filter-a2");

    window->navigate_to("alpha_one");
    pump();
    a1->text_edit()->setText("edited-a1");
    a1->spin()->setValue(111);
    a1->toggle()->setChecked(true);
    a1->combo()->setCurrentIndex(2);
    a1->tabs()->setCurrentIndex(1);
    a1->filter_edit()->setText("filter-a1");
    common::LayoutStore::save_filter_string("alpha_one", "search", "filter-a1");
  }

  void close_window() {
    window->close();
    pump();
    window.reset();
    pump();
  }
};

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  const std::filesystem::path root =
      std::filesystem::path("/var/tmp") / ("session-restore-gui-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);

  SettingsStore prefs(SettingsStore::default_path(root));
  prefs.load();
  const std::string layout_ini = (root / "dashboard" / "layout.ini").string();
  const auto session_file = session_state_file_path(root.string(), layout_ini, &prefs);

  // ---- 1. Whole application restore + password exclusion + unvisited lazy retention ------------
  {
    prefs.set_bool("ui.session_restore.enabled", true);
    prefs.set_string("ui.session_restore.scope", "whole_app");
    prefs.save();

    TestRig rig{root, layout_ini, &prefs, nullptr, nullptr, nullptr, nullptr};
    rig.build();
    rig.mutate_all_and_leave_on_a1();
    rig.window->set_nav_filter("Alpha");
    rig.close_window();

    // Security check: secret password line edit must never appear in session_state.json.
    QFile sf(QString::fromStdString(session_file.string()));
    check(sf.open(QIODevice::ReadOnly), "session_state.json exists after shutdown");
    const QByteArray json_bytes = sf.readAll();
    check(!json_bytes.contains("TOP_SECRET_VALUE_999"),
          "password-mode QLineEdit text is excluded from session_state.json");

    // Reopen and close WITHOUT visiting beta_one: its saved state must stay preserved.
    rig.build();
    check(rig.window->nav_filter()->text() == "Alpha", "whole_app restores nav filter");
    rig.window->navigate_to("alpha_one");
    pump();
    check(rig.a1 && rig.a1->text_edit()->text() == "edited-a1" && rig.a1->spin()->value() == 111 &&
              rig.a1->toggle()->isChecked() && rig.a1->combo()->currentIndex() == 2 &&
              rig.a1->tabs()->currentIndex() == 1 &&
              rig.a1->filter_edit()->text() == "filter-a1",
          "whole_app restores active tab widget and filter state");
    check(rig.window->can_go_back(), "whole_app restores navigation history");
    rig.close_window();

    // Reopen again and visit all three tabs.
    rig.build();
    rig.window->navigate_to("alpha_two");
    pump();
    check(rig.a2 && rig.a2->text_edit()->text() == "edited-a2" && rig.a2->spin()->value() == 222 &&
              rig.a2->filter_edit()->text() == "filter-a2",
          "whole_app restores sibling category tab state");
    rig.window->navigate_to("beta_one");
    pump();
    check(rig.b1 && rig.b1->text_edit()->text() == "edited-b1" && rig.b1->spin()->value() == 333 &&
              rig.b1->combo()->currentIndex() == 2 && rig.b1->tabs()->currentIndex() == 1 &&
              rig.b1->filter_edit()->text() == "filter-b1",
          "whole_app restores other-category tab even after unvisited intermediate restart");
    rig.close_window();
  }

  // ---- 2. Current tab category restore ----------------------------------------------------------
  {
    prefs.set_bool("ui.session_restore.enabled", true);
    prefs.set_string("ui.session_restore.scope", "current_category");
    prefs.save();

    TestRig rig{root, layout_ini, &prefs, nullptr, nullptr, nullptr, nullptr};
    rig.build();
    rig.mutate_all_and_leave_on_a1();  // anchor: alpha_one (Cat Alpha)
    rig.close_window();

    rig.build();
    rig.window->navigate_to("alpha_one");
    pump();
    check(rig.a1 && rig.a1->text_edit()->text() == "edited-a1" && rig.a1->spin()->value() == 111 &&
              rig.a1->filter_edit()->text() == "filter-a1",
          "current_category restores active tab");
    rig.window->navigate_to("alpha_two");
    pump();
    check(rig.a2 && rig.a2->text_edit()->text() == "edited-a2" && rig.a2->spin()->value() == 222 &&
              rig.a2->filter_edit()->text() == "filter-a2",
          "current_category restores sibling tab in the same category");
    rig.window->navigate_to("beta_one");
    pump();
    check(rig.b1 && rig.b1->text_edit()->text() == "def-b1" && rig.b1->spin()->value() == 30 &&
              !rig.b1->toggle()->isChecked() && rig.b1->filter_edit()->text() == "def-b1",
          "current_category does NOT restore tab from another category");
    rig.close_window();
  }

  // ---- 3. Current tab only restore --------------------------------------------------------------
  {
    prefs.set_bool("ui.session_restore.enabled", true);
    prefs.set_string("ui.session_restore.scope", "current_tab");
    prefs.save();

    TestRig rig{root, layout_ini, &prefs, nullptr, nullptr, nullptr, nullptr};
    rig.build();
    rig.mutate_all_and_leave_on_a1();  // anchor: alpha_one (Cat Alpha)
    rig.close_window();

    rig.build();
    rig.window->navigate_to("alpha_one");
    pump();
    check(rig.a1 && rig.a1->text_edit()->text() == "edited-a1" && rig.a1->spin()->value() == 111 &&
              rig.a1->filter_edit()->text() == "filter-a1",
          "current_tab restores the active tab");
    rig.window->navigate_to("alpha_two");
    pump();
    check(rig.a2 && rig.a2->text_edit()->text() == "def-a2" && rig.a2->spin()->value() == 20 &&
              rig.a2->filter_edit()->text() == "def-a2",
          "current_tab does NOT restore sibling tab in the same category");
    rig.window->navigate_to("beta_one");
    pump();
    check(rig.b1 && rig.b1->text_edit()->text() == "def-b1" && rig.b1->spin()->value() == 30 &&
              rig.b1->filter_edit()->text() == "def-b1",
          "current_tab does NOT restore tab from another category");
    rig.close_window();
  }

  // ---- 4. Off (disabled) ------------------------------------------------------------------------
  {
    prefs.set_bool("ui.session_restore.enabled", false);
    prefs.save();

    TestRig rig{root, layout_ini, &prefs, nullptr, nullptr, nullptr, nullptr};
    rig.build();
    rig.mutate_all_and_leave_on_a1();
    rig.close_window();

    check(!std::filesystem::exists(session_file),
          "off mode removes session_state.json on shutdown");

    rig.build();
    check(rig.window->active_screen_id() == "overview",
          "off mode opens on overview instead of last screen");
    rig.window->navigate_to("alpha_one");
    pump();
    check(rig.a1 && rig.a1->text_edit()->text() == "def-a1" && rig.a1->spin()->value() == 10 &&
              rig.a1->filter_edit()->text() == "def-a1",
          "off mode leaves active tab at defaults");
    rig.window->navigate_to("alpha_two");
    pump();
    check(rig.a2 && rig.a2->text_edit()->text() == "def-a2" && rig.a2->filter_edit()->text() == "def-a2",
          "off mode leaves sibling tab at defaults");
    rig.close_window();
  }

  std::filesystem::remove_all(root, ec);
  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed.\n";
    return 1;
  }
  std::cout << "session_restore_gui: all checks passed\n";
  return 0;
}
