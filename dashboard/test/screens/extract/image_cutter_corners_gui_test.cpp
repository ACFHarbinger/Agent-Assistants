// Panel corners moved by hand in Image Sheet are kept: when the reading order or arrangement
// changes, when another page is opened, in every export and after a restart. "Find Panels Again"
// is the way to drop them.

#include "screens/extract/image_cutter/image_cutter_panel.hpp"
#include "support/hold_jobs.hpp"
#include "support/isolated_settings.hpp"
#include "support/stall_meter.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>
#include <memory>

using namespace rp::dashboard::extract;
using rp::dashboard::test::HoldJobs;
using rp::dashboard::test::StallMeter;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

// Two by two panels on white, in the given colour.
QImage page(const QColor& colour, int side = 200) {
  QImage image(2 * side + 60, 2 * side + 60, QImage::Format_RGB32);
  image.fill(Qt::white);
  QPainter painter(&image);
  for (int row = 0; row < 2; ++row)
    for (int column = 0; column < 2; ++column)
      painter.fillRect(20 + column * (side + 20), 20 + row * (side + 20), side, side, colour);
  return image;
}

void save(const QImage& image, const QString& path) {
  if (!image.save(path)) qFatal("cannot write %s", qPrintable(path));
}

// The Image Sheet panel as a user drives it.
class Cutter {
 public:
  Cutter(const QString& page, const QString& out, const char* order = "ltr") {
    ImageCutterConfig config;
    config.source_path = page.toStdString();
    config.out_dir = out.toStdString();
    config.arrangement = SheetArrangement::AutoPanels;
    config.reading_order = order;
    QObject::connect(&panel, &ImageCutterPanel::batch_finished,
                     [this](const BatchPanelExportResult& result) { batch = result; });
    QObject::connect(&panel, &ImageCutterPanel::cut_completed,
                     [this](const std::vector<GalleryItem>& items) { cut_files = items.size(); });
    panel.set_config(config);
  }

  bool ready(size_t panels = 4) {
    return meter.pump_until([&] { return cut()->isEnabled() && panel.detected_panels().size() == panels; });
  }
  void open(const QString& path) {
    panel.load_image_file(path);
    meter.pump_until([&] { return panel.config().source_path == path.toStdString(); });
  }
  void choose(QComboBox* box, const QVariant& value) { box->setCurrentIndex(box->findData(value)); }
  void read_as(const char* order) {
    choose(panel.findChild<QComboBox*>("imageCutterReadingOrder"), QString(order));
  }
  void arrange(SheetArrangement arrangement) {
    for (auto* box : panel.findChildren<QComboBox*>())
      if (box->objectName() != "imageCutterReadingOrder") choose(box, static_cast<int>(arrangement));
  }
  void write_to(const QString& out) {
    for (auto* edit : panel.findChildren<QLineEdit*>())
      if (edit->placeholderText().startsWith("Default:")) edit->setText(out);
  }
  QPushButton* button(const QString& text) {
    for (auto* button : panel.findChildren<QPushButton*>())
      if (button->text() == text) return button;
    return nullptr;
  }
  QPushButton* cut() { return button("Cut Frames"); }
  bool says(const QString& text) const {
    const auto labels = panel.findChildren<QLabel*>();
    return std::any_of(labels.begin(), labels.end(), [&](const QLabel* label) { return label->text().contains(text); });
  }
  void find_again() {
    if (auto* again = button("Find Panels Again")) again->click();
  }

  // Moves the first corner of the first panel there.
  void move_corner(const QPoint& to) { panel.overlay_canvas()->move_panel_vertex(0, 0, to); }
  // The number of the panel with this corner, or 0.
  int has(const QPoint& corner) const {
    for (const auto& found : panel.detected_panels())
      if (found.polygon.contains(corner)) return found.index;
    return 0;
  }
  bool shows(const QPoint& corner) const {
    const auto& drawn = panel.overlay_canvas()->panels();
    return std::any_of(drawn.begin(), drawn.end(), [&](const auto& p) { return p.polygon.contains(corner); });
  }
  // Which side of the page panel number one is on.
  bool starts_on_the_right() const {
    const auto& panels = panel.detected_panels();
    return !panels.empty() && panels[0].index == 1 &&
           panels[0].polygon.boundingRect().center().x() > panels[1].polygon.boundingRect().center().x();
  }

  bool export_folder(const QString& pages, const QString& out) {
    batch = {};
    panel.export_batch_folder(pages, out);
    return meter.pump_until([&] { return !panel.is_running(); }) && batch.ok;
  }
  bool cut_page() {
    cut_files = 0;
    panel.start_cut_now();
    return meter.pump_until([&] { return !panel.is_running(); }) && cut_files > 0;
  }

  ImageCutterPanel panel;
  BatchPanelExportResult batch;
  size_t cut_files = 0;
  StallMeter meter;
};

// True when the last batch export cut a panel of `entry` with this corner.
bool exported(const QString& out, const QString& entry, const QPoint& corner) {
  QFile file(QDir(out).filePath("panel_provenance.json"));
  if (!file.open(QIODevice::ReadOnly)) return false;
  for (const auto& page : QJsonDocument::fromJson(file.readAll()).object().value("pages").toArray()) {
    if (page.toObject().value("entry").toString() != entry) continue;
    for (const auto& panel : page.toObject().value("panels").toArray())
      if (panel.toObject().value("polygon").toArray().contains(QJsonArray{corner.x(), corner.y()})) return true;
  }
  return false;
}

const QPoint kFirst(31, 33), kSecond(41, 37);

void corners_survive_settings(const QDir& root) {
  const auto one = root.filePath("pages/001.png"), out = root.filePath("settings");
  Cutter cutter(one, out);
  check(cutter.ready(), "the page's panels are found");
  cutter.move_corner(kFirst);
  cutter.read_as("rtl");
  check(cutter.ready() && cutter.has(kFirst) == 2 && cutter.shows(kFirst) && cutter.starts_on_the_right(),
        "the other reading order renumbers the panels and keeps the corner");
  cutter.read_as("ltr");
  check(cutter.ready() && cutter.has(kFirst) == 1 && !cutter.starts_on_the_right(), "and back again");

  cutter.arrange(SheetArrangement::Grid);
  check(cutter.panel.planned_rect_count() > 0 && cutter.panel.overlay_canvas()->panels().empty(),
        "another arrangement shows its frames, not the panels");
  check(cutter.cut_page() && cutter.cut_files == cutter.panel.planned_rect_count(), "and cuts only its frames");
  cutter.read_as("rtl");
  cutter.arrange(SheetArrangement::AutoPanels);
  check(cutter.ready() && cutter.has(kFirst) == 2 && cutter.shows(kFirst) && cutter.starts_on_the_right(),
        "Auto Panels still has the corner, in the order chosen meanwhile");
}

void order_can_change_during_the_search(const QDir& root) {
  std::unique_ptr<Cutter> cutter;
  {
    HoldJobs hold(HoldJobs::Kind::Process);
    cutter = std::make_unique<Cutter>(root.filePath("pages/001.png"), root.filePath("during"));
    check(cutter->meter.pump_until([&] { return cutter->says("Finding panels"); }) && !cutter->cut()->isEnabled(),
          "the search is running");
    cutter->read_as("rtl");
  }
  check(cutter->ready() && cutter->starts_on_the_right(), "panels found meanwhile get the new order");
}

void corners_survive_other_pages_and_restarts(const QDir& root) {
  const auto pages = root.filePath("pages"), out = root.filePath("batch");
  const auto one = root.filePath("pages/001.png"), two = root.filePath("pages/002.png");
  {
    Cutter cutter(one, out);
    cutter.ready();
    cutter.move_corner(kFirst);
    cutter.open(two);
    check(cutter.ready() && !cutter.has(kFirst), "another page has its own panels");
    cutter.move_corner(kSecond);
    cutter.open(one);
    check(cutter.ready() && cutter.has(kFirst) == 1, "the first page still has its corner");
    check(cutter.export_folder(pages, out), "both pages are exported");
    check(exported(out, "001.png", kFirst) && exported(out, "002.png", kSecond),
          "the export uses the corners of every page, not only the open one");
  }
  {
    Cutter cutter(two, out);
    check(cutter.ready() && cutter.has(kSecond) == 1 && cutter.shows(kSecond), "after a restart the corner is back");
    check(cutter.export_folder(pages, out) && exported(out, "001.png", kFirst) && exported(out, "002.png", kSecond),
          "exporting again keeps both");
    const auto elsewhere = root.filePath("elsewhere");
    check(cutter.export_folder(pages, elsewhere) && exported(elsewhere, "002.png", kSecond),
          "what is on screen is also what another folder gets");
  }
  {
    Cutter cutter(one, out, "rtl");
    check(cutter.ready() && cutter.has(kFirst) == 2 && cutter.starts_on_the_right(),
          "a restart in the other reading order keeps the corner");
  }
  {
    Cutter cutter(one, root.filePath("nothing here"));
    check(cutter.ready() && !cutter.has(kFirst), "an output folder without the page gives found panels");
    cutter.write_to(out);
    check(cutter.meter.pump_until([&] { return cutter.has(kFirst) == 1; }) && cutter.shows(kFirst),
          "choosing the folder of an earlier export brings its corners");
    cutter.move_corner(kSecond);
    cutter.write_to(root.filePath("nothing here"));
    cutter.write_to(out);
    cutter.meter.pump_for(300);
    check(cutter.has(kSecond) == 1, "but never over a corner moved since");
  }
}

void cut_frames_remembers_the_page(const QDir& root) {
  const auto one = root.filePath("pages/001.png"), out = root.filePath("single");
  {
    Cutter cutter(one, out);
    cutter.ready();
    cutter.move_corner(kFirst);
    check(cutter.cut_page() && cutter.cut_files == 4, "one page is cut");
  }
  Cutter cutter(one, out);
  check(cutter.ready() && cutter.has(kFirst) == 1, "after a restart its corner is back too");
  check(cutter.export_folder(root.filePath("pages"), out) && exported(out, "001.png", kFirst),
        "and a batch export into that folder uses it");
  check(QFileInfo::exists(QDir(out).filePath("001/001_p001.png")), "with the page in its own folder");
}

void find_again_drops_the_corners(const QDir& root) {
  const auto pages = root.filePath("pages"), out = root.filePath("again");
  const auto one = root.filePath("pages/001.png");
  {
    Cutter cutter(one, out);
    cutter.ready();
    cutter.move_corner(kFirst);
    check(cutter.export_folder(pages, out) && exported(out, "001.png", kFirst), "a corner is exported");
    {
      HoldJobs hold(HoldJobs::Kind::Process);
      cutter.find_again();
      check(!cutter.cut()->isEnabled(), "Find Panels Again starts a search");
      cutter.arrange(SheetArrangement::Grid);
      check(cutter.cut()->isEnabled(), "another arrangement stops the search");
      cutter.arrange(SheetArrangement::AutoPanels);
    }
    check(cutter.ready() && !cutter.has(kFirst) && !cutter.shows(kFirst), "Find Panels Again drops the corner");
    check(cutter.export_folder(pages, out) && !exported(out, "001.png", kFirst), "also from the next export");
  }
  Cutter cutter(one, out);
  check(cutter.ready() && !cutter.has(kFirst), "nor from the record that export left");
}

// The panels on screen belong to the open image, also while another arrangement hides them.
void another_page_never_gets_these_panels(const QDir& root) {
  const auto pages = root.filePath("pages"), out = root.filePath("stale");
  {
    Cutter cutter(root.filePath("pages/001.png"), out);
    cutter.ready();
    cutter.move_corner(kFirst);
    cutter.export_folder(pages, out);
  }
  Cutter cutter(root.filePath("pages/001.png"), out);
  check(cutter.ready() && cutter.has(kFirst) == 1, "a recorded page is open");
  cutter.arrange(SheetArrangement::Grid);
  cutter.open(root.filePath("pages/002.png"));
  check(cutter.export_folder(pages, out) && exported(out, "001.png", kFirst) && !exported(out, "002.png", kFirst),
        "a page opened in another arrangement is not cut with the panels of the page before it");
  cutter.arrange(SheetArrangement::AutoPanels);
  check(cutter.ready() && !cutter.has(kFirst), "and shows its own");

  root.mkpath("replaced");
  const auto path = root.filePath("replaced/page.png"), kept = root.filePath("kept");
  save(page(Qt::darkBlue), path);
  {
    Cutter first(path, kept);
    first.ready();
    first.move_corner(kFirst);
    first.export_folder(root.filePath("replaced"), kept);
  }
  Cutter again(path, kept);
  check(again.ready() && again.has(kFirst) == 1, "a recorded page is open again");
  again.arrange(SheetArrangement::Grid);
  save(page(Qt::darkGreen, 150), path);
  again.panel.load_image_file(path);
  again.meter.pump_until([&] { return again.cut()->isEnabled(); });
  check(again.export_folder(root.filePath("replaced"), kept) && !exported(kept, "page.png", kFirst),
        "nor is a replaced image cut with the panels of the old one");

  Cutter late(root.filePath("pages/001.png"), root.filePath("no records"));
  late.ready();
  {
    HoldJobs hold(HoldJobs::Kind::Process);
    late.write_to(out);  // the folder records this page, and reading that has to wait
    late.arrange(SheetArrangement::Grid);
    late.open(root.filePath("pages/002.png"));
  }
  { HoldJobs ended(HoldJobs::Kind::Process); }  // whatever was waiting has run by now
  QCoreApplication::processEvents();
  check(late.export_folder(pages, out) && !exported(out, "002.png", kFirst),
        "nor do recorded panels that were still being read land on the next page");
}

// Records go by file name, so two pages of one name cannot both be recorded in a folder.
void a_page_of_the_same_name(const QDir& root) {
  for (const char* folder : {"first", "second", "third"}) root.mkpath(folder);
  const auto first = root.filePath("first/page.png"), second = root.filePath("second/page.png");
  const auto third = root.filePath("third/page.png");
  const auto kept = root.filePath("twin kept"), copied = root.filePath("twin copied"), gone = root.filePath("twin gone");
  save(page(Qt::darkBlue), first);
  save(page(Qt::darkMagenta, 150), second);
  QFile::copy(first, third);
  {
    Cutter cutter(first, kept);
    cutter.ready();
    cutter.move_corner(kFirst);
    for (const auto& out : {kept, copied, gone}) cutter.export_folder(root.filePath("first"), out);
  }
  const auto cut_moved = [&](const QString& path, const QString& out, const QPoint& corner = kSecond) {
    Cutter cutter(path, out);
    cutter.ready();
    cutter.move_corner(corner);
    return cutter.cut_page() && !cutter.says("not recorded") && exported(out, "page.png", corner);
  };
  {
    Cutter cutter(second, kept);
    check(cutter.ready() && !cutter.has(kFirst), "a page of the same name in another folder has its own panels");
    cutter.move_corner(kSecond);
    check(cutter.cut_page() && cutter.says("another page named page.png"),
          "cutting it says that its panels are not recorded");
    check(exported(kept, "page.png", kFirst) && !exported(kept, "page.png", kSecond),
          "and the exported page keeps its record");
  }
  const auto flat = root.filePath("twin flat");
  check(cut_moved(first, flat, kFirst) && cut_moved(second, flat) && !exported(flat, "page.png", kFirst),
        "of two pages cut on their own, the one cut last is recorded");
  check(cut_moved(third, copied), "the same image from another folder is recorded");
  save(page(Qt::darkGreen, 150), first);
  check(cut_moved(first, kept), "so is the exported page itself once its image has changed");
  QFile::remove(first);
  check(cut_moved(second, gone), "and a page whose namesake no longer exists");
}

void a_changed_image_starts_over(const QDir& root) {
  root.mkpath("changing");
  const auto path = root.filePath("changing/page.png"), out = root.filePath("changed");
  save(page(Qt::darkBlue), path);
  Cutter cutter(path, out);
  cutter.ready();
  cutter.move_corner(kFirst);
  check(cutter.export_folder(root.filePath("changing"), out), "the page is exported");
  save(page(Qt::darkGreen, 150), path);
  QFile file(path);
  if (!file.open(QIODevice::ReadWrite) ||
      !file.setFileTime(QDateTime::currentDateTime().addSecs(60), QFileDevice::FileModificationTime))
    qFatal("cannot date the page");
  file.close();
  check(cutter.export_folder(root.filePath("changing"), out) && !exported(out, "page.png", kFirst),
        "corners of the old image are not used for a new one");
  cutter.panel.load_image_file(path);
  cutter.meter.pump_for(300);
  check(cutter.ready() && !cutter.has(kFirst), "nor shown on it");
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  if (!tmp.isValid()) return 1;
  const QDir root(tmp.path());
  root.mkpath("pages");
  save(page(Qt::darkRed), root.filePath("pages/001.png"));
  save(page(Qt::darkCyan), root.filePath("pages/002.png"));

  corners_survive_settings(root);
  order_can_change_during_the_search(root);
  corners_survive_other_pages_and_restarts(root);
  cut_frames_remembers_the_page(root);
  find_again_drops_the_corners(root);
  another_page_never_gets_these_panels(root);
  a_page_of_the_same_name(root);
  a_changed_image_starts_over(root);
  return failures ? 1 : 0;
}
