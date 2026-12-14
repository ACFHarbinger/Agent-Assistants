#include <QApplication>
#include <QListWidget>
#include <QPushButton>

#include <cstdio>
#include <cstdlib>

#include "atlas_timeline_fixture.hpp"
#include "screens/atlas/shell/atlas_screen.hpp"
#include "screens/atlas/shell/atlas_timeline_panel.hpp"

using namespace rp::dashboard::atlas_shell;

namespace {
void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "FAIL: %s\n", what);
  std::exit(1);
}
}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  AtlasTimelinePanel panel;
  check(panel.load_timeline_json(kTimelineReply), "the reply loads");
  auto* list = panel.findChild<QListWidget*>("atlasTimelineList");
  auto* source = panel.findChild<QPushButton*>("atlasTimelineSource");
  auto* entity = panel.findChild<QPushButton*>("atlasTimelineEntity");
  check(list && source && entity, "widgets exist");
  check(panel.shown_events_count() == 4 && list->count() == 7, "four events under three headings");
  check(!source->isEnabled() && !entity->isEnabled(), "nothing is chosen yet");

  QString file, who;
  int line = 0;
  QObject::connect(&panel, &AtlasTimelinePanel::open_source_requested,
                   [&](const QString& f, const QString&, int l) { file = f, line = l; });
  QObject::connect(&panel, &AtlasTimelinePanel::entity_selected, [&](const QString& id) { who = id; });
  list->setCurrentRow(1);  // the first event, under its heading
  check(source->isEnabled() && entity->isEnabled(), "both apply to an event that names someone");
  source->click();
  entity->click();
  check(file == "docs/lore.md" && line == 10 && who == "harbour", "source line and entity");
  list->setCurrentRow(2);
  check(source->isEnabled() && !entity->isEnabled(), "an event that names no one");

  panel.set_search_query("mara");
  check(panel.shown_events_count() == 1 && list->count() == 2, "search keeps one event and its heading");

  AtlasWidget atlas;
  auto* tab = atlas.findChild<QPushButton*>("atlasTimelineTab");
  check(tab != nullptr, "the Atlas has a Timeline tab");
  tab->click();
  check(atlas.drawer_tab() == DrawerTab::Timeline && tab->isChecked(), "the tab is selected");
  check(atlas.timeline_panel() != nullptr, "the panel is in the drawer");
  std::puts("atlas_timeline_gui_tests: PASS");
  return 0;
}
