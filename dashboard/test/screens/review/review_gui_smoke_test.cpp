// Offscreen GUI smoke for the native dashboard Review screen (#219).
// Runs with QT_QPA_PLATFORM=offscreen. It exercises construction, deep-link
// application and the model-facing accessors without a server (the base URL
// points at a closed port; network failures must surface as the error label,
// not a crash). Awaits qt6-base-dev on hosts without Qt 6 Widgets headers.
#include "screens/review/review_screen.hpp"
#include "screens/review/model_preview.hpp"
#include "../figure_lab/view3d/synthetic_figure.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "screens/review/png_fixture.hpp"
#include "screens/review/review_screen_detail.hpp"

#include <QApplication>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QComboBox>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>

#include <cassert>
#include <iostream>
#include <string>
#include "support/isolated_settings.hpp"

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
#include "screens/review/clip_player_widget.hpp"
#endif

using namespace rp::dashboard::review;
using rp::dashboard::test::FakeControl;

namespace {

template <typename Predicate>
bool until(Predicate done) {
  QElapsedTimer clock;
  clock.start();
  while (!done() && clock.elapsed() < 5000)
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return done();
}

GridItem grid_item(Library library, Kind kind, const std::string& rel) {
  GridItem item;
  item.library = library;
  item.kind = kind;
  item.name = item.rel = rel;
  item.seen = true;
  return item;
}

// What made the open image, read from the bytes Review fetched to show it.
void test_image_graph() {
  FakeControl control;
  const auto file = [&control](const GridItem& item, const std::string& bytes) {
    const auto url = is_pack_root(item.library)
                         ? gallery_image_url(item.rel, item.worktree, 0)
                         : media_file_url(item.library, item.rel, item.worktree);
    control.reply("GET " + QByteArray::fromStdString(url), 200, QByteArray::fromStdString(bytes));
    return item;
  };
  const auto image = [&file](const std::string& name, const std::string& bytes) {
    return file(grid_item(Library::Concepts, Kind::Image, name), bytes);
  };
  const std::string made = png_fixture::comfy_png(png_fixture::kTwoAdapters);
  ReviewWidget widget;
  widget.set_api_client(control.make_client(&widget));
  widget.resize(1280, 900);
  widget.show();
  widget.show_grid_items({image("made.png", made), image("plain.png", png_fixture::png()),
                          image("note.png", png_fixture::comfy_png("a lighthouse, dusk")),
                          image("broken.png", made.substr(0, 200)),
                          file(grid_item(Library::Packs, Kind::Image, "pack.png"), made),
                          grid_item(Library::ArtModels, Kind::Model, "lamp/lamp.glb")});
  auto* note = widget.findChild<QLabel*>(QStringLiteral("reviewGraphNote"));
  auto* view = widget.findChild<QPlainTextEdit*>(QStringLiteral("reviewGraph"));
  assert(note && view && view->isReadOnly());
  assert(note->textFormat() == Qt::PlainText && note->wordWrap());

  widget.open_filtered_index(1);
  assert(!view->isVisible() && !note->isVisible());  // nothing is said before the bytes are here
  assert(until([&] { return view->isVisible(); }));
  assert(!note->isVisible());
  const QString text = view->toPlainText();
  for (const char* part :
       {"Checkpoint: paper-lantern.safetensors", "ink-wash.safetensors (model 0.8, text encoder 0.7)",
        "sub/soft-rim.safetensors (model 0, text encoder 1.0)", "Sampler: euler", "Scheduler: karras",
        "Steps: 30", "CFG: 5.5", "Seed: 1700000997, also 42", "a lighthouse, dusk, calm sea", "fog"})
    if (!text.contains(QLatin1String(part))) {
      std::cerr << "missing \"" << part << "\" in:\n" << text.toStdString() << "\n";
      assert(false);
    }

  widget.open_filtered_index(2);
  assert(!view->isVisible());  // the last image's graph is gone at once
  assert(until([&] { return note->isVisible(); }));
  assert(note->text() == "No graph recorded" && !view->isVisible());
  widget.open_filtered_index(3);
  assert(until([&] { return note->isVisible(); }));
  assert(note->text().contains("not a ComfyUI graph") && !view->isVisible());

  auto* figure = widget.findChild<QPushButton*>(QStringLiteral("reviewFigureLab"));
  widget.open_filtered_index(4);
  assert(until([&] {
    for (auto* label : widget.findChildren<QLabel*>())
      if (label->text().contains("could not decode")) return true;
    return false;
  }));
  assert(!note->isVisible() && !view->isVisible());
  widget.open_filtered_index(5);  // a pack may be judged blind
  assert(until([&] { return figure->isVisible(); }));
  assert(!view->isVisible() && note->isVisible() && note->text().contains("blind"));
  widget.open_filtered_index(6);
  assert(!note->isVisible() && !view->isVisible());
}

// A character's model opens that character in Figure Lab; other models say they have none.
void test_model_figure_link() {
  FakeControl control;
  const auto mesh = figlab_test::make_glb(figlab_test::mannequin(1.7));
  const QByteArray glb(reinterpret_cast<const char*>(mesh.data()), static_cast<int>(mesh.size()));
  const auto item = [&](Library library, Kind kind, const std::string& rel, const QByteArray& bytes) {
    control.reply("GET " + QByteArray::fromStdString(media_file_url(library, rel, std::nullopt)), 200, bytes);
    GridItem out = grid_item(library, kind, rel);
    out.name = rel.substr(rel.rfind('/') + 1);
    return out;
  };
  const QByteArray subjects = "GET /figure-lab/subjects";
  control.reply(subjects, 200, R"({"subjects": [{"id": "alder", "concepts": [], "models": []},
                                                {"id": "birch", "concepts": [], "models": []}]})");
  ReviewScreen screen;
  auto* widget = qobject_cast<ReviewWidget*>(screen.widget());
  std::vector<rp::dashboard::NavigationRequest> sent;
  rp::dashboard::ScreenContext ctx;
  ctx.api = control.make_client(widget);
  ctx.navigate = [&sent](const auto& request) { sent.push_back(request); };
  screen.attach(ctx);
  widget->resize(1280, 900);
  widget->show();
  widget->show_grid_items(
      {item(Library::ArtModels, Kind::Model, "characters/alder/maker-a/alder.glb", glb),
       item(Library::ArtModels, Kind::Model, "characters/nobody/maker-a/nobody.glb", glb),
       item(Library::ArtModels, Kind::Model, "lamp/maker-a/lamp.glb", glb),
       item(Library::ArtModels, Kind::Model, "characters/birch/loose.glb", glb),
       item(Library::Models, Kind::Model, "characters/birch/maker-a/draft.glb", glb),
       item(Library::Concepts, Kind::Image, "still.png", QByteArray::fromStdString(png_fixture::png())),
       item(Library::ArtModels, Kind::Model, "characters/birch/maker-a/birch.glb", glb)});
  auto* button = widget->findChild<QPushButton*>(QStringLiteral("reviewFigureLab"));
  auto* none = widget->findChild<QLabel*>(QStringLiteral("reviewFigureNote"));
  auto* notice = widget->findChild<QLabel*>(QStringLiteral("reviewNotice"));
  assert(button && none && notice);

  widget->open_filtered_index(1);
  assert(button->isVisible() && !none->isVisible());
  button->click();
  assert(until([&] { return !sent.empty(); }));
  assert(sent.size() == 1 && sent[0].screen_id == "figure_lab" && sent[0].params.at("id") == "alder");

  // An id without a card: said on the screen, and nothing opens.
  widget->open_filtered_index(2);
  assert(button->isVisible());
  button->click();
  assert(until([&] { return notice->isVisible() && notice->text().contains("nobody"); }));
  assert(sent.size() == 1 && control.count("GET", "/figure-lab/subjects") == 2);

  // A prop, a model that is in no maker's folder, and a render outside the art library.
  for (int index : {3, 4, 5}) {
    widget->open_filtered_index(index);
    assert(!button->isVisible() && none->isVisible());
    assert(none->text() == "No character link");
  }
  widget->open_filtered_index(6);
  assert(!none->isVisible());
  assert(until([&] { return button->isVisible(); }));

  // An image opened after a character's model is not taken for that character.
  widget->open_filtered_index(1);
  widget->open_filtered_index(6);
  assert(until([&] { return button->isVisible(); }));
  button->click();
  assert(until([&] { return notice->isVisible() && notice->text().contains("No unique character link"); }));
  assert(sent.size() == 1);

  // An answer that arrives after the next item opened moves nobody.
  control.delay(subjects, 80);
  widget->open_filtered_index(1);
  button->click();
  const int asked = control.count("GET", "/figure-lab/subjects");
  assert(until([&] { return control.count("GET", "/figure-lab/subjects") > asked; }));
  widget->open_filtered_index(7);  // another listed character, who could be opened
  QElapsedTimer clock;
  clock.start();
  until([&] { return clock.elapsed() > 200; });
  assert(sent.size() == 1);
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  // Same floor and scale across revisions, including the nominally taller revision.
  auto glb = [](double h) {
    auto bytes = figlab_test::make_glb(figlab_test::mannequin(h));
    return QByteArray(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  };
  auto heights = [](const QImage& image) {
    int first = image.height(), last = -1;
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
        if (image.pixel(x, y) != image.pixel(0, 0)) {
          first = std::min(first, y);
          last = std::max(last, y);
        }
    return std::pair{first, last};
  };
  auto pair = preview_models(glb(1.6), glb(1.9), 320, 0);
  assert(!pair.first.isNull() && !pair.second.isNull());
  assert(heights(pair.first).first > heights(pair.second).first + 30);
  assert(heights(pair.first).second == heights(pair.second).second);
  assert(preview_models({}, {}, 128, 0).status.contains("Missing"));
  assert(preview_models("bad", {}, 128, 0).status.contains("Unsupported"));
  assert(!model_thumbnail(glb(1.9), 96).isNull());
  assert(!model_thumbnail({}, 96).isNull());

  test_image_graph();
  test_model_figure_link();

  // Selected worktree is passed on packs, unreviewed, listing, and expand.
  {
    FakeControl control;
    control.reply("GET /media", 200, R"({"roots":[{"id":"concepts","present":true}]})");
    control.reply("GET /media/unreviewed?worktree=art-lab", 200,
                  R"({"total":1,"by_root":{"concepts":1}})");
    control.reply("GET /media/list?root=concepts&worktree=art-lab", 200,
                  R"({"root":"concepts","path":"","dirs":["batch-1"],"files":[{"name":"a.png","kind":"image","size":10,"mtime":5,"revision":"v","has_record":false,"reviewed":false,"seen":false,"worktree":"art-lab"}],"truncated":false,"worktree":"art-lab"})");
    control.reply("GET /media/verdicts?root=concepts&worktree=art-lab", 200, R"({"verdicts":[]})");
    control.reply("GET /media/meta/list?root=concepts&worktree=art-lab", 200, R"({"items":[]})");
    control.reply("GET /gallery?worktree=art-lab", 200,
                  R"({"path":"","dirs":["pack_01"],"images":[],"truncated":false,"worktree":"art-lab"})");
    ReviewWidget widget;
    widget.set_api_client(control.make_client(&widget));
    widget.resize(1280, 800);
    widget.show();
    widget.apply_nav_string("#/review?library=concepts&worktree=art-lab");
    assert(until([&] { return control.count("GET", "/media/unreviewed?worktree=art-lab") >= 1; }));
    assert(until([&] { return control.count("GET", "/media/list?root=concepts&worktree=art-lab") >= 1; }));
    widget.apply_nav_string("#/review?library=packs&worktree=art-lab");
    assert(until([&] { return control.count("GET", "/gallery?worktree=art-lab") >= 1; }));
  }

  // closed port: error path only
  rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
  ReviewWidget widget;
  widget.set_api_client(&api);
  widget.resize(1280, 800);
  widget.show();

  widget.apply_nav_string("#/review?library=concepts&dir=a/b&unreviewed=1");
  assert(widget.current_library() == Library::Concepts);
  assert(widget.current_dir() == "a/b");
  assert(widget.filtered_items().empty());
  assert(widget.open_key().empty());

  // Type-tab switch follows the web default-library jumps.
  widget.apply_nav_string("#/review?library=clips&type=image");
  // (library stays clips until the user confirms; apply_nav only sets what's present)

  // Thumbnail slider clamps to the model bounds.
  widget.findChild<QSlider*>()->setValue(99999);
  assert(widget.thumb_px() == kThumbMax);
  widget.findChild<QSlider*>()->setValue(1);
  assert(widget.thumb_px() == kThumbMin);

  // Keyboard review flow: Esc with nothing open is a no-op, arrows navigate only
  // when an item is open (covered by review_core_test); here we only ensure the
  // widget accepts focus for the flow and does not crash on key events.
  widget.setFocus();
  QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&widget, &esc);
  assert(widget.open_key().empty());

  assert(widget.position_text() == "0 of 0");
  assert(widget.keyboard_hint_text().contains("K keep"));
  assert(widget.keyboard_hint_text().contains("M maybe"));
  assert(widget.keyboard_hint_text().contains("R reject"));
  assert(widget.keyboard_hint_text().contains("F5 reload"));
  assert(widget.keyboard_hint_text().contains("Esc close"));
  assert(!widget.keyboard_hint_text().contains("J "));
  assert(widget.minimumSizeHint().width() < 1100);
  assert(widget.layout()->minimumSize().width() < 1100);

  bool found_muted = false;
  bool error_wraps = false;
  bool notice_wraps = false;
  bool hint_wraps = false;
  for (auto* label : widget.findChildren<QLabel*>()) {
    const QString sheet = label->styleSheet();
    assert(!sheet.contains("#8f9bb3", Qt::CaseInsensitive));
    assert(!sheet.contains("#9aa7bd", Qt::CaseInsensitive));
    assert(!sheet.contains("#7d8aa3", Qt::CaseInsensitive));
    assert(!sheet.contains("#8a7f70", Qt::CaseInsensitive));
    assert(!sheet.contains("#b0a090", Qt::CaseInsensitive));
    if (label->objectName() == "mutedLabel") {
      found_muted = true;
      assert(label->wordWrap());
    }
    if (label->objectName() == "reviewError") {
      error_wraps = label->wordWrap();
    }
    if (label->objectName() == "reviewNotice") {
      notice_wraps = label->wordWrap();
    }
    if (label->text() == widget.keyboard_hint_text()) hint_wraps = label->wordWrap();
  }
  assert(found_muted);
  assert(error_wraps);
  assert(notice_wraps);
  assert(hint_wraps);

  std::vector<GridItem> items(12);
  for (int i = 0; i < 12; ++i) {
    items[static_cast<size_t>(i)].library = Library::Concepts;
    items[static_cast<size_t>(i)].name = "shot-" + std::to_string(i) + ".png";
    items[static_cast<size_t>(i)].kind = Kind::Image;
    items[static_cast<size_t>(i)].rel = items[static_cast<size_t>(i)].name;
  }
  widget.show_grid_items(items);
  assert(widget.position_text() == "0 of 12");
  widget.open_filtered_index(3);
  assert(widget.position_text() == "3 of 12");
  assert(widget.open_key() == item_key(items[2]));
  assert(widget.minimumSizeHint().width() < 1100);
  assert(widget.layout()->minimumSize().width() < 1100);

  widget.setFocus();
  QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
  QApplication::sendEvent(&widget, &right);
  assert(widget.position_text() == "4 of 12");
  QKeyEvent left(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
  QApplication::sendEvent(&widget, &left);
  assert(widget.position_text() == "3 of 12");

  QPlainTextEdit* note = nullptr;
  for (auto* edit : widget.findChildren<QPlainTextEdit*>()) {
    if (!edit->isReadOnly() && edit->isVisible()) {
      note = edit;
      break;
    }
  }
  assert(note != nullptr);
  note->setFocus();
  note->setPlainText(QStringLiteral("keep this note"));
  QKeyEvent esc_note(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(note, &esc_note);
  assert(widget.position_text() == "3 of 12");
  assert(widget.open_key() == item_key(items[2]));
  assert(note->toPlainText() == "keep this note");
  assert(QApplication::focusWidget() != note);

  note->setFocus();
  QKeyEvent keep_note(QEvent::KeyPress, Qt::Key_K, Qt::NoModifier, QStringLiteral("k"));
  QApplication::sendEvent(note, &keep_note);
  QApplication::processEvents();
  assert(widget.open_key() == item_key(items[2]));
  assert(widget.position_text() == "3 of 12");

  QLineEdit* search = nullptr;
  for (auto* edit : widget.findChildren<QLineEdit*>()) {
    if (edit->placeholderText().contains(QStringLiteral("filename"))) {
      search = edit;
      break;
    }
  }
  assert(search != nullptr);
  search->setFocus();
  search->setText(QStringLiteral("shot"));
  QKeyEvent esc_search(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(search, &esc_search);
  assert(search->text() == "shot");
  assert(QApplication::focusWidget() != search);
  assert(widget.position_text() == "3 of 12");

  QComboBox* combo = nullptr;
  for (auto* box : widget.findChildren<QComboBox*>()) {
    if (box->findText(QStringLiteral("All verdicts")) >= 0) {
      combo = box;
      break;
    }
  }
  assert(combo != nullptr);
  combo->setFocus();
  QKeyEvent esc_combo(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(combo, &esc_combo);
  assert(QApplication::focusWidget() != combo);
  assert(widget.open_key() == item_key(items[2]));

  widget.setFocus();
  QKeyEvent esc_close(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&widget, &esc_close);
  assert(widget.open_key().empty());
  assert(widget.position_text() == "0 of 12");

  widget.show_grid_items(items);
  widget.open_filtered_index(3);
  widget.setFocus();
  QKeyEvent keep(QEvent::KeyPress, Qt::Key_K, Qt::NoModifier, QStringLiteral("k"));
  QApplication::sendEvent(&widget, &keep);
  QApplication::processEvents();
  assert(widget.position_text() == "4 of 12");
  widget.setFocus();
  QKeyEvent reject(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier, QStringLiteral("r"));
  QApplication::sendEvent(&widget, &reject);
  QApplication::processEvents();
  assert(widget.position_text() == "5 of 12");

  const int tick = widget.reload_tick();
  search->setFocus();
  const QString search_text = search->text();
  QKeyEvent f5(QEvent::KeyPress, Qt::Key_F5, Qt::NoModifier);
  QApplication::sendEvent(search, &f5);
  assert(widget.reload_tick() == tick + 1);
  assert(search->text() == search_text);
  assert(widget.minimumSizeHint().width() < 1100);
  assert(widget.layout()->minimumSize().width() < 1100);

  // Leave the field, then close, so the later "meta starts hidden" check still holds.
  widget.setFocus();
  QKeyEvent esc_done(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&widget, &esc_done);
  assert(widget.open_key().empty());

  // Shell F5 calls on_activated with no params. That reloads; it does not
  // clear the open item the way apply_nav("#/review") would.
  ReviewScreen screen;
  auto* shell_review = qobject_cast<ReviewWidget*>(screen.widget());
  assert(shell_review != nullptr);
  const QString digest(64, 'c');
  const auto cards = QStringLiteral(R"({"subjects":[{"id":"a","concepts":[{"sha256":"%1","path":"game/art/concepts/a.png"}]},{"id":"b","concepts":[{"sha256":"%1","path":"game/art/concepts/b.png"}]}]})").arg(digest);
  assert(figure_subject(cards, digest, "a.png") == "a");
  assert(figure_subject(cards, digest, "").isEmpty());
  assert(figure_subject(cards, QString(64, 'd'), "a.png").isEmpty());
  rp::dashboard::NavigationRequest sent;
  rp::dashboard::ScreenContext ctx;
  ctx.api = &api;
  ctx.navigate = [&sent](const auto& request) { sent = request; };
  screen.attach(ctx);
  shell_review->figure_requested("a");
  assert(sent.screen_id == "figure_lab" && sent.params.at("id") == "a");
  shell_review->set_api_client(&api);  // closed port, or it would ask the default URL
  shell_review->show_grid_items(items);
  shell_review->open_filtered_index(2);
  const std::string kept_key = shell_review->open_key();
  const int shell_tick = shell_review->reload_tick();
  screen.on_activated(rp::dashboard::NavigationRequest{"review", {}});
  assert(shell_review->reload_tick() == shell_tick + 1);
  assert(shell_review->open_key() == kept_key);
  assert(shell_review->position_text() == "2 of 12");

  // #224: MetaPanel starts hidden; no clip player exists until a video item is
  // actually opened; compare selection starts empty.
  auto* meta_panel = widget.findChild<QWidget*>(QStringLiteral("meta_panel"));
  assert(meta_panel == nullptr || !meta_panel->isVisible());
  assert(!widget.has_clip_player());
  assert(widget.compare_key().empty());

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
  // The embedded clip player constructs offscreen, honours the take fps and
  // keeps its transport controls.
  ClipPlayerWidget player;
  player.set_take_fps(24);
  player.show();
  assert(player.take_fps() == 24.0);
  player.set_take_fps(0);  // invalid -> web default 16
  assert(player.take_fps() == 16.0);
#endif

  std::vector<GridItem> large(10001);
  for (int i = 0; i < 10001; ++i) {
    large[i].library = Library::Clips;
    large[i].kind = Kind::Video;
    large[i].name = large[i].rel = std::to_string(i) + ".mp4";
  }
  ReviewWidget viewport;
  viewport.set_api_client(&api);
  viewport.resize(1280, 800);
  viewport.show();
  QApplication::processEvents();
  viewport.show_grid_items(large);
  assert(viewport.filtered_items().size() == large.size());
  auto* scroll = viewport.findChild<QScrollArea*>("reviewViewport");
  QApplication::processEvents();
  QApplication::processEvents();
  assert(scroll->verticalScrollBar()->maximum() > 0);
  scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
  bool found_last = false;
  int shown = 0;
  for (auto* tile : scroll->findChildren<QToolButton*>()) {
    if (tile->isHidden()) continue;
    found_last |= tile->text() == "10000.mp4";
    ++shown;
  }
  if (!found_last || shown >= 300)
    std::cerr << "visible " << shown << ", scroll " << scroll->verticalScrollBar()->value()
              << " of " << scroll->verticalScrollBar()->maximum() << "\n";
  assert(found_last && shown < 300);

  // Task links that list several folders can contain two a.png files. Open/seen/grid
  // must key on the relative path so those files stay distinct.
  {
    GridItem first;
    first.library = Library::Concepts;
    first.kind = Kind::Image;
    first.name = "a.png";
    first.rel = "boss-1/a.png";
    first.seen = true;
    GridItem second = first;
    second.rel = "elite-3/a.png";
    ReviewWidget keyed;
    keyed.set_api_client(&api);
    keyed.resize(1280, 800);
    keyed.show();
    keyed.show_grid_items({first, second});
    assert(item_key(first) != item_key(second));
    keyed.open_filtered_index(2);
    assert(keyed.open_key() == item_key(second));
    assert(keyed.open_key() != item_key(first));
    int checked = 0;
    for (auto* cell : keyed.findChildren<QToolButton*>()) {
      if (cell->objectName() != QLatin1String("reviewCell")) continue;
      if (cell->isChecked()) ++checked;
      if (cell->property("review_key").toString().toStdString() == item_key(first))
        assert(!cell->isChecked());
    }
    assert(checked == 1);
  }

  // Expand-cap truncation must mark the listing, not silently stop.
  {
    FakeControl control;
    control.reply("GET /media", 200, R"({"roots":[{"id":"concepts","present":true}]})");
    control.reply("GET /media/unreviewed", 200, R"({"total":0,"by_root":{}})");
    control.reply("GET /media/list?root=concepts", 200,
                  R"({"root":"concepts","path":"","dirs":["batch-1"],"files":[],"truncated":false})");
    control.reply("GET /media/verdicts?root=concepts", 200, R"({"verdicts":[]})");
    control.reply("GET /media/meta/list?root=concepts", 200, R"({"items":[]})");
    QByteArray files = "[";
    for (int i = 0; i < 501; ++i) {
      if (i) files += ",";
      files += QByteArray("{\"name\":\"f") + QByteArray::number(i) +
               ".png\",\"kind\":\"image\",\"size\":10,\"mtime\":5,\"revision\":\"v\","
               "\"has_record\":false,\"reviewed\":false,\"seen\":false}";
    }
    files += "]";
    control.reply("GET /media/list?root=concepts&dir=batch-1", 200,
                  QByteArray("{\"root\":\"concepts\",\"path\":\"batch-1\",\"dirs\":[],\"files\":") +
                      files + ",\"truncated\":false}");
    control.reply("GET /media/verdicts?root=concepts&dir=batch-1", 200, R"({"verdicts":[]})");
    control.reply("GET /media/meta/list?root=concepts&dir=batch-1", 200, R"({"items":[]})");
    ReviewWidget expand;
    expand.set_api_client(control.make_client(&expand));
    expand.resize(1280, 800);
    expand.show();
    expand.apply_nav_string("#/review?library=concepts");
    assert(until([&] { return expand.filtered_items().size() >= 500; }));
    assert(expand.position_text().contains(QStringLiteral("list truncated")));
    // Drain thumbnail jobs before the widget dies; the provider's pool can
    // otherwise deliver into a destroyed object.
    QApplication::processEvents();
    assert(until([&] {
      const auto perf = expand.last_thumb_perf();
      return perf.thumbs_total > 0 && perf.thumbs_ready >= perf.thumbs_total;
    }));
  }

  // Bulk review (#541): pin a filtered selection, show hidden members, keep single-key triage.
  {
    FakeControl control;
    control.reply("GET /media", 200, R"({"roots":[{"id":"concepts","present":true}]})");
    control.reply("GET /media/unreviewed", 200, R"({"total":0,"by_root":{}})");
    control.reply("GET /media/list?root=concepts", 200,
                  R"({"root":"concepts","path":"","dirs":[],"files":[],"truncated":false})");
    control.reply("GET /media/verdicts?root=concepts", 200, R"({"verdicts":[]})");
    control.reply("GET /media/meta/list?root=concepts", 200, R"({"items":[]})");
    control.reply("POST /media/verdict", 200, R"({"verdict":"keep","path":"a.png","op_id":"x"})");
    ReviewWidget bulk;
    bulk.set_api_client(control.make_client(&bulk));
    bulk.resize(1280, 800);
    bulk.show();
    bulk.apply_nav_string("#/review?library=concepts");
    assert(until([&] { return bulk.current_library() == Library::Concepts; }));
    GridItem a = grid_item(Library::Concepts, Kind::Model, "keep-a.glb");
    GridItem b = grid_item(Library::Concepts, Kind::Model, "hide-b.glb");
    GridItem c = grid_item(Library::Concepts, Kind::Model, "keep-c.glb");
    bulk.show_grid_items({a, b, c});
    bulk.select_item(item_key(a), false, false);
    bulk.select_item(item_key(b), true, false);
    bulk.select_item(item_key(c), true, false);
    QLineEdit* search = nullptr;
    for (auto* edit : bulk.findChildren<QLineEdit*>()) {
      if (edit->placeholderText().contains(QStringLiteral("Filter by filename"))) search = edit;
    }
    assert(search != nullptr);
    search->setText(QStringLiteral("keep-"));
    QApplication::processEvents();
    assert(bulk.filtered_items().size() == 2);
    bulk.request_bulk_verdict("keep");
    const QString preview = bulk.bulk_preview_text();
    assert(preview.contains(QStringLiteral("3 selected")));
    assert(preview.contains(QStringLiteral("hide-b.glb")));
    bulk.confirm_bulk_verdict();
    assert(until([&] { return bulk.bulk_result_text().contains(QStringLiteral("Confirmed:")); }));
    bulk.open_filtered_index(1);
    assert(!bulk.open_key().empty());
    QKeyEvent keep(QEvent::KeyPress, Qt::Key_K, Qt::NoModifier, QStringLiteral("k"));
    QApplication::sendEvent(&bulk, &keep);
    assert(until([&] { return control.count("POST", "/media/verdict") >= 4; }));
  }

  std::cout << "review_gui_smoke_test OK (offscreen)\n";
  return 0;
}
