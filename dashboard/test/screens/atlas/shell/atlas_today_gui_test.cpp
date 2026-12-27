// The Atlas takes "today" from one place (screens/atlas/common/atlas_today.hpp), so a test or
// a capture can fix the day. Every part that reads the day is asked here with one day set:
// the two panels' date buttons, the open questions' reference day, the "what's missing" card,
// the character sheet's summary line, and the three export dialogs.
#include <QApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>

#include "screens/atlas/common/atlas_today.hpp"
#include "screens/atlas/map/atlas_map_widget.hpp"
#include "screens/atlas/shell/atlas_changes_panel.hpp"
#include "screens/atlas/shell/atlas_completeness_card.hpp"
#include "screens/atlas/shell/atlas_decisions_panel.hpp"
#include "screens/atlas/shell/atlas_open_questions_panel.hpp"
#include "screens/atlas/shell/atlas_screen.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard;
using namespace rp::dashboard::atlas_shell;

namespace {

void check(bool ok, const std::string& what) {
  if (ok) return;
  std::fprintf(stderr, "FAIL: %s\n", what.c_str());
  std::exit(1);
}

std::string read(const char* path) {
  std::ifstream in(path, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Everything a person can read in `root`.
QString texts(const QWidget* root) {
  QString all;
  for (const auto* w : root->findChildren<QLabel*>()) all += w->text() + QLatin1Char('\n');
  for (const auto* w : root->findChildren<QLineEdit*>()) all += w->text() + QLatin1Char('\n');
  for (const auto* w : root->findChildren<QPlainTextEdit*>()) all += w->toPlainText() + QLatin1Char('\n');
  return all;
}

void press(QWidget* root, const QString& label) {
  for (auto* button : root->findChildren<QPushButton*>()) {
    if (button->text() == label) return button->click();
  }
  check(false, "no button named " + label.toStdString());
}

bool checked(QWidget* root, const QString& label) {
  for (const auto* button : root->findChildren<QPushButton*>()) {
    if (button->text() == label) return button->isChecked();
  }
  return false;
}

// What a modal dialog shows, read from inside its own loop; the dialog is closed again.
QString modal_texts(const std::function<void()>& open) {
  QString seen;
  QTimer::singleShot(0, [&seen] {
    if (QWidget* dialog = QApplication::activeModalWidget()) {
      seen = texts(dialog);
      dialog->close();
    }
  });
  open();
  QApplication::processEvents();
  return seen;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  const QDate before = QDate::currentDate();
  const QDate unset = atlas::today();
  check(unset == before || unset == QDate::currentDate(), "unset, today is the system's day");

  const QString day = QStringLiteral("2026-11-29");
  atlas::set_today(QDate(2026, 11, 29));
  check(atlas::today() == QDate(2026, 11, 29), "a day that is set is the day");

  {
    AtlasDecisionsPanel decisions;
    press(&decisions, QStringLiteral("7d"));
    check(decisions.date_from() == QStringLiteral("2026-11-22") && decisions.date_to() == day,
          "Decisions, 7d: the week before the set day, got " + decisions.date_from().toStdString());
    check(checked(&decisions, QStringLiteral("7d")), "Decisions: the 7d button shows as the one chosen");
    press(&decisions, QStringLiteral("30d"));
    check(decisions.date_from() == QStringLiteral("2026-10-30") && decisions.date_to() == day,
          "Decisions, 30d: thirty days before the set day, got " + decisions.date_from().toStdString());
  }
  {
    AtlasChangesPanel changes;
    press(&changes, QStringLiteral("Today"));
    check(changes.since_input() == day, "Changes, Today: got " + changes.since_input().toStdString());
    press(&changes, QStringLiteral("7d"));
    check(changes.since_input() == QStringLiteral("2026-11-22"),
          "Changes, 7d: got " + changes.since_input().toStdString());
  }
  {
    AtlasOpenQuestionsPanel questions;
    check(questions.effective_reference_date() == day, "open questions count their days from the set day");
    questions.set_reference_date_override(QStringLiteral("2026-12-01"));
    check(questions.effective_reference_date() == QStringLiteral("2026-12-01"), "its own override still wins");
  }

  AtlasWidget atlas_widget;
  atlas_widget.resize(1100, 700);
  const std::string index_text = read(RP_ATLAS_LORE_INDEX_FIXTURE);
  std::string error;
  check(!index_text.empty() && atlas_widget.load_index_json(index_text, &error), "the lore index loads: " + error);
  check(atlas_widget.load_open_questions_json(read(RP_ATLAS_OPEN_QUESTIONS_FIXTURE), &error),
        "the open questions load: " + error);
  // The poster dialog wants a plate; a flat one of the plate's size will do.
  const QJsonObject plate = QJsonDocument::fromJson(QByteArray::fromStdString(index_text))
                                .object().value(QStringLiteral("plate")).toObject();
  const QJsonArray size = plate.value(QStringLiteral("size")).toArray();
  QImage grey(size.at(0).toInt(), size.at(1).toInt(), QImage::Format_RGB32);
  grey.fill(Qt::darkGray);
  atlas_widget.map_widget()->load_plate_direct(grey, plate.value(QStringLiteral("sha256")).toString().toStdString());
  atlas_widget.show();
  QApplication::processEvents();

  // The oldest question about this character in the sample is from 2026-11-07.
  const QString who = QStringLiteral("charlotte");
  atlas_widget.select_character(who, false);
  atlas_widget.completeness_card()->set_expanded(true);
  QApplication::processEvents();
  const QString card = texts(atlas_widget.completeness_card());
  check(card.contains(QStringLiteral("oldest 22 days")), "the what's-missing card counts from the set day: " +
                                                             card.toStdString());
  const auto sheet = atlas_widget.capture_character_sheet_snapshot(who);
  check(sheet.data.open_questions_summary.find("oldest 22 days") != std::string::npos,
        "the character sheet counts from the set day: " + sheet.data.open_questions_summary);

  const struct {
    const char* name;
    std::function<void()> open;
  } dialogs[] = {{"poster export", [&] { atlas_widget.open_poster_export_dialog(); }},
                 {"character sheet export", [&] { atlas_widget.open_character_sheet_export_dialog(); }},
                 {"cast export", [&] { atlas_widget.open_cast_export_dialog(); }}};
  for (const auto& dialog : dialogs) {
    const QString seen = modal_texts(dialog.open);
    check(!seen.isEmpty(), std::string("the ") + dialog.name + " dialog opens");
    check(seen.contains(day), std::string("the ") + dialog.name + " dialog is dated the set day: " +
                                  seen.left(400).toStdString());
  }

  atlas::set_today(QDate());
  check(atlas::today() == QDate::currentDate() || atlas::today() == before, "an invalid day gives the system's back");
  std::printf("atlas_today_gui_test: all passed\n");
  return 0;
}
