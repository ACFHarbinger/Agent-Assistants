#include <QApplication>
#include <QColor>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QWidget>

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "ui/frame/inspector_drawer.hpp"
#include "ui/frame/workspace_accent_rail.hpp"
#include "ui/theme/theme_studio_widget.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "HYBRID CHROME TEST FAIL: " << msg << "\n";
    ++g_failures;
  }
}

void test_workspace_accent_hex() {
  using rp::dashboard::ui::workspace_accent_hex;

  // Agent-Assistants -> Emerald (#10b981)
  check(workspace_accent_hex("aa") == "#10b981", "aa maps to Emerald #10b981");
  check(workspace_accent_hex("AA") == "#10b981", "AA (uppercase) maps to Emerald #10b981");
  check(workspace_accent_hex("Agent-Assistants") == "#10b981",
        "Agent-Assistants maps to Emerald #10b981");
  check(workspace_accent_hex("agent_assistants") == "#10b981",
        "agent_assistants maps to Emerald #10b981");
  check(workspace_accent_hex("/home/user/Repositories/Repo/Agent-Assistants/") == "#10b981",
        "path ending in Agent-Assistants maps to Emerald #10b981");

  // Project-Rogue-Play -> Rose-Copper (#e11d48)
  check(workspace_accent_hex("rp") == "#e11d48", "rp maps to Rose-Copper #e11d48");
  check(workspace_accent_hex("RP") == "#e11d48", "RP (uppercase) maps to Rose-Copper #e11d48");
  check(workspace_accent_hex("rogue-play") == "#e11d48",
        "rogue-play maps to Rose-Copper #e11d48");
  check(workspace_accent_hex("Project-Rogue-Play") == "#e11d48",
        "Project-Rogue-Play maps to Rose-Copper #e11d48");
  check(workspace_accent_hex("/home/user/Repositories/Repo/Project-Rogue-Play") == "#e11d48",
        "path ending in Project-Rogue-Play maps to Rose-Copper #e11d48");

  // Image-Toolkit -> Cyan (#38bdf8)
  check(workspace_accent_hex("it") == "#38bdf8", "it maps to Cyan #38bdf8");
  check(workspace_accent_hex("IT") == "#38bdf8", "IT (uppercase) maps to Cyan #38bdf8");
  check(workspace_accent_hex("Image-Toolkit") == "#38bdf8",
        "Image-Toolkit maps to Cyan #38bdf8");
  check(workspace_accent_hex("image_toolkit") == "#38bdf8",
        "image_toolkit maps to Cyan #38bdf8");

  // Fallback & false-positive substring guards -> Indigo (#6366f1)
  check(workspace_accent_hex("") == "#6366f1", "empty id maps to Indigo fallback #6366f1");
  check(workspace_accent_hex("unknown-repo") == "#6366f1",
        "unknown repo maps to Indigo fallback #6366f1");
  check(workspace_accent_hex("data") == "#6366f1",
        "data does not falsely match aa");
  check(workspace_accent_hex("git") == "#6366f1",
        "git does not falsely match it");
  check(workspace_accent_hex("arp") == "#6366f1",
        "arp does not falsely match rp");
}

void test_workspace_accent_rail() {
  using rp::dashboard::ui::WorkspaceAccentRail;

  WorkspaceAccentRail rail;
  check(rail.width() == WorkspaceAccentRail::kRailWidth ||
            rail.minimumWidth() == WorkspaceAccentRail::kRailWidth,
        "rail starts at 4px fixed width");
  check(rail.maximumWidth() == WorkspaceAccentRail::kRailWidth,
        "rail max width starts at 4px");
  check(rail.workspace_color() == QColor(QStringLiteral("#6366f1")),
        "rail defaults to Indigo #6366f1");

  std::vector<QColor> emitted_colors;
  QObject::connect(&rail, &WorkspaceAccentRail::workspace_changed,
                   [&](const QString&, const QColor& c) { emitted_colors.push_back(c); });

  rail.set_workspace(QStringLiteral("aa"), QStringLiteral("Agent-Assistants"));
  check(rail.workspace_color() == QColor(QStringLiteral("#10b981")),
        "rail updates to Emerald for aa");
  check(rail.workspace_id() == QStringLiteral("aa"), "rail stores workspace id");
  check(rail.workspace_label() == QStringLiteral("Agent-Assistants"),
        "rail stores workspace label");
  check(rail.toolTip().contains(QStringLiteral("Agent-Assistants")),
        "rail tooltip includes workspace label");

  rail.set_workspace(QStringLiteral("rogue-play"), QStringLiteral("Project-Rogue-Play"));
  check(rail.workspace_color() == QColor(QStringLiteral("#e11d48")),
        "rail updates to Rose-Copper for rogue-play");

  rail.set_workspace(QStringLiteral("it"), QStringLiteral("Image-Toolkit"));
  check(rail.workspace_color() == QColor(QStringLiteral("#38bdf8")),
        "rail updates to Cyan for it");

  rail.set_workspace(QStringLiteral("sandbox"), QStringLiteral("Sandbox"));
  check(rail.workspace_color() == QColor(QStringLiteral("#6366f1")),
        "rail falls back to Indigo for unknown workspace");

  check(emitted_colors.size() == 4, "workspace_changed emitted once per update");

  // Exercise badge strip toggle + offscreen paintEvent.
  rail.set_show_badge(true);
  check(rail.show_badge(), "badge mode enabled");
  check(rail.minimumWidth() == WorkspaceAccentRail::kBadgeStripWidth,
        "badge mode widens rail to kBadgeStripWidth");
  rail.resize(WorkspaceAccentRail::kBadgeStripWidth, 200);
  const QPixmap px = rail.grab();
  check(!px.isNull() && px.width() == WorkspaceAccentRail::kBadgeStripWidth,
        "offscreen grab succeeds in badge mode");

  rail.set_show_badge(false);
  check(!rail.show_badge(), "badge mode disabled");
  check(rail.maximumWidth() == WorkspaceAccentRail::kRailWidth,
        "disabling badge mode restores 4px width");
}

void test_inspector_drawer() {
  using rp::dashboard::ui::InspectorDrawer;
  using DrawerTab = InspectorDrawer::DrawerTab;

  // Dock inside a parent container to mimic MainWindow side-by-side layout.
  QWidget host;
  auto* row = new QHBoxLayout(&host);
  auto* content = new QLabel(QStringLiteral("Main screen"), &host);
  auto* drawer = new InspectorDrawer(&host);
  row->addWidget(content, 1);
  row->addWidget(drawer);
  host.resize(1024, 640);
  host.show();

  // Default collapsed state & card styling property.
  check(!drawer->is_expanded(), "drawer defaults to collapsed");
  check(drawer->isHidden(), "collapsed drawer is hidden by default");
  check(drawer->property("card").toBool(), "drawer sets card=true property");
  check(drawer->title() == QStringLiteral("Inspector"), "drawer title defaults to Inspector");

  // 4 named tabs in order: Tasks | Timeline | Inspector | Theme.
  QTabWidget* tabs = drawer->tabs();
  check(tabs != nullptr && tabs->count() == 4, "drawer has 4 tabs");
  check(tabs->tabText(0) == QStringLiteral("Tasks"), "tab 0 is Tasks");
  check(tabs->tabText(1) == QStringLiteral("Timeline"), "tab 1 is Timeline");
  check(tabs->tabText(2) == QStringLiteral("Inspector"), "tab 2 is Inspector");
  check(tabs->tabText(3) == QStringLiteral("Theme"), "tab 3 is Theme");

  std::vector<bool> expanded_events;
  QObject::connect(drawer, &InspectorDrawer::expanded_changed,
                   [&](bool expanded) { expanded_events.push_back(expanded); });

  std::vector<DrawerTab> tab_events;
  QObject::connect(drawer, &InspectorDrawer::active_tab_changed,
                   [&](DrawerTab tab) { tab_events.push_back(tab); });

  // Expand / idempotent / toggle / close button.
  drawer->set_expanded(true);
  check(drawer->is_expanded(), "set_expanded(true) expands drawer");
  check(!drawer->isHidden(), "expanded drawer is visible");
  check(expanded_events.size() == 1 && expanded_events.back() == true,
        "expanded_changed(true) emitted once");

  drawer->set_expanded(true);
  check(expanded_events.size() == 1, "repeated set_expanded(true) does not re-emit");

  drawer->toggle_expanded();
  check(!drawer->is_expanded(), "toggle_expanded collapses drawer");
  check(drawer->isHidden(), "toggled-off drawer is hidden");
  check(expanded_events.size() == 2 && expanded_events.back() == false,
        "expanded_changed(false) emitted on collapse");

  drawer->open_tab(DrawerTab::Theme);
  check(drawer->is_expanded(), "open_tab expands collapsed drawer");
  check(drawer->active_tab() == DrawerTab::Theme, "open_tab selects requested tab");
  check(expanded_events.size() == 3 && expanded_events.back() == true,
        "open_tab emits expanded_changed(true)");

  // Close button collapses drawer.
  drawer->close_button()->click();
  check(!drawer->is_expanded(), "close button collapses drawer");
  check(expanded_events.size() == 4 && expanded_events.back() == false,
        "close button emits expanded_changed(false)");

  // Tab switching.
  drawer->set_active_tab(DrawerTab::Timeline);
  check(drawer->active_tab() == DrawerTab::Timeline, "set_active_tab switches to Timeline");
  check(!tab_events.empty() && tab_events.back() == DrawerTab::Timeline,
        "active_tab_changed emitted for Timeline");

  // Tab widget injection, replacement, and clearing.
  check(drawer->tab_widget(DrawerTab::Theme) == nullptr,
        "Theme tab starts without injected widget");
  auto* theme_stub = new QLabel(QStringLiteral("Theme Studio Stub"));
  drawer->set_tab_widget(DrawerTab::Theme, theme_stub);
  check(drawer->tab_widget(DrawerTab::Theme) == theme_stub,
        "Theme tab returns injected widget");
  check(theme_stub->parentWidget() != nullptr,
        "injected widget is reparented into drawer tab host");

  auto* theme_stub_2 = new QLabel(QStringLiteral("Theme Studio v2"));
  drawer->set_tab_widget(DrawerTab::Theme, theme_stub_2);
  check(drawer->tab_widget(DrawerTab::Theme) == theme_stub_2,
        "Theme tab replaces previously injected widget");

  drawer->set_tab_widget(DrawerTab::Theme, nullptr);
  check(drawer->tab_widget(DrawerTab::Theme) == nullptr,
        "set_tab_widget(nullptr) clears injected widget");
}

void test_theme_studio_persistence() {
  using rp::dashboard::ThemeOptions;
  using rp::dashboard::UiDensity;
  using rp::dashboard::ui::ThemeStudioWidget;

  QTemporaryDir tmp_dir;
  check(tmp_dir.isValid(), "isolated temp dir created for ThemeStudio persistence test");
  const QString ini_path = QDir(tmp_dir.path()).filePath(QStringLiteral("theme_persist.ini"));

  // Session 1: persist all 4 QSettings keys (theme, density, font_scale, accent).
  {
    ThemeStudioWidget studio(nullptr, ini_path);
    ThemeOptions saved;
    saved.theme_id = "velvet";
    saved.density = UiDensity::Spacious;
    saved.font_scale = 1.25;
    saved.accent_override = "#10b981";
    studio.set_options(saved, /*persist*/ true, /*emit_signal*/ false);
  }

  // Verify raw QSettings keys exist in the isolated INI file.
  {
    QSettings raw(ini_path, QSettings::IniFormat);
    check(raw.value(QString::fromLatin1(ThemeStudioWidget::kKeyTheme)).toString() == "velvet",
          "QSettings stores ui/theme");
    check(raw.value(QString::fromLatin1(ThemeStudioWidget::kKeyDensity)).toString() == "spacious",
          "QSettings stores ui/density");
    check(std::fabs(raw.value(QString::fromLatin1(ThemeStudioWidget::kKeyFontScale)).toDouble() -
                    1.25) < 1e-4,
          "QSettings stores ui/font_scale");
    check(raw.value(QString::fromLatin1(ThemeStudioWidget::kKeyAccent)).toString() == "#10b981",
          "QSettings stores ui/accent");
  }

  // Session 2 (simulated restart): fresh widget reloads all 4 keys intact.
  {
    ThemeStudioWidget reloaded(nullptr, ini_path);
    const ThemeOptions opts = reloaded.current_options();
    check(opts.theme_id == "velvet", "reloaded theme_id survives restart");
    check(opts.density == UiDensity::Spacious, "reloaded density survives restart");
    check(std::fabs(opts.font_scale - 1.25) < 1e-4, "reloaded font_scale survives restart");
    check(opts.accent_override == "#10b981", "reloaded accent_override survives restart");

    // Update to Parchment + Compact + custom hex + 0.90 scale and persist.
    ThemeOptions next;
    next.theme_id = "parchment";
    next.density = UiDensity::Compact;
    next.font_scale = 0.90;
    next.accent_override = "FF8800";
    reloaded.set_options(next, /*persist*/ true, /*emit_signal*/ false);
  }

  // Session 3 (second simulated restart): verify normalized custom hex & compact density.
  {
    const ThemeOptions loaded = ThemeStudioWidget::load_saved_options(ini_path);
    check(loaded.theme_id == "parchment", "second restart keeps parchment theme");
    check(loaded.density == UiDensity::Compact, "second restart keeps compact density");
    check(std::fabs(loaded.font_scale - 0.90) < 1e-4, "second restart keeps 0.90 font_scale");
    check(loaded.accent_override == "#ff8800", "second restart keeps normalized custom hex accent");

    ThemeStudioWidget reset_studio(nullptr, ini_path);
    reset_studio.reset_to_defaults();
  }

  // Session 4: defaults survive restart after reset_to_defaults().
  {
    const ThemeOptions after_reset = ThemeStudioWidget::load_saved_options(ini_path);
    check(after_reset.theme_id == rp::dashboard::kDefaultThemeId, "reset restores the default theme");
    check(after_reset.density == UiDensity::Comfortable, "reset restores comfortable density");
    check(std::fabs(after_reset.font_scale - 1.0) < 1e-4, "reset restores 1.0 font_scale");
    check(after_reset.accent_override.empty(), "reset clears accent override");
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  test_workspace_accent_hex();
  test_workspace_accent_rail();
  test_inspector_drawer();
  test_theme_studio_persistence();

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed.\n";
    return 1;
  }
  std::cout << "hybrid_chrome_test: all checks passed.\n";
  return 0;
}
