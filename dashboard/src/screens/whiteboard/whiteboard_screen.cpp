#include "screens/whiteboard/whiteboard_screen.hpp"

#include <QAbstractItemView>
#include <QButtonGroup>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QEvent>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "screens/whiteboard/whiteboard_canvas.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::whiteboard {

namespace {

NoteRecord board_from_summary(const NoteSummary& summary) {
  NoteRecord note;
  note.id = summary.id;
  note.title = summary.title;
  note.path = summary.path;
  note.supertags = summary.supertags;
  return note;
}

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
QJsonObject json_object(const std::string& text) {
  return QJsonDocument::fromJson(QByteArray::fromStdString(text)).object();
}
#endif

void flush_window_layout(QWidget* window) {
  if (!window) return;
  if (auto* inner = window->findChild<WhiteboardWidget*>()) inner->flush_layout();
}

class DetachedWindowCloser : public QObject {
 public:
  using QObject::QObject;

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::Close) {
      flush_window_layout(qobject_cast<QWidget*>(watched));
    }
    return QObject::eventFilter(watched, event);
  }
};

constexpr const char* kCardMime = "application/x-agent-assistants-card";

class HitList : public QListWidget {
 public:
  using QListWidget::QListWidget;

 protected:
  void startDrag(Qt::DropActions) override {
    QListWidgetItem* item = currentItem();
    if (!item) return;
    auto* mime = new QMimeData();
    const std::string payload =
        json_lite::dump(json_lite::Value::object({
            {"noteId", json_lite::Value::string(item->data(Qt::UserRole).toString().toStdString())},
            {"title", json_lite::Value::string(item->text().toStdString())},
        }));
    mime->setData(QString::fromLatin1(kCardMime), QByteArray::fromStdString(payload));
    auto* drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->exec(Qt::CopyAction);
  }
};

}  // namespace

WhiteboardWidget::WhiteboardWidget(QWidget* parent)
    : QWidget(parent), saver_([this](const std::string& text) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
        if (!api_ || board_.id.empty()) return;
        ApiRequest request;
        request.verb = "PUT";
        request.path = QString::fromStdString(layout_path(board_.id));
        request.body = QJsonDocument(json_object(text)).toJson(QJsonDocument::Compact);
        request.content_type = "application/json";
        api_->send(request, this, [this](const ApiResponse& resp) {
          if (!resp.ok) status_label_->setText("Could not save the layout.");
        });
#else
        (void)text;
#endif
      }) {
  save_timer_ = new QTimer(this);
  save_timer_->setSingleShot(true);
  save_timer_->setInterval(kSaveDebounceMs);
  connect(save_timer_, &QTimer::timeout, this, [this] { saver_.advance(kSaveDebounceMs); });
  build_ui();
}

WhiteboardWidget::~WhiteboardWidget() {
  const auto windows = detached_windows_;
  detached_windows_.clear();
  for (auto& [id, window] : windows) {
    (void)id;
    if (!window) continue;
    flush_window_layout(window);
    window->hide();
    delete window;
  }
}

void WhiteboardWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  root->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  stack_ = new QStackedWidget(this);
  root->addWidget(stack_, 1);

  picker_ = new QWidget(this);
  auto* picker_layout = new QVBoxLayout(picker_);
  auto* heading = new QLabel("Whiteboards", picker_);
  heading->setObjectName(QStringLiteral("wb-picker-heading"));
  picker_layout->addWidget(heading);
  board_list_ = new QListWidget(picker_);
  board_list_->setObjectName(QStringLiteral("wb-picker-list"));
  picker_layout->addWidget(board_list_, 1);
  connect(board_list_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
    if (item) open_board(item->data(Qt::UserRole).toString().toStdString());
  });
  auto* new_row = new QHBoxLayout();
  new_title_ = new QLineEdit(picker_);
  new_title_->setPlaceholderText("New board title");
  new_title_->setObjectName(QStringLiteral("wb-new-title"));
  auto* create_btn = new QPushButton("Create board", picker_);
  create_btn->setObjectName(QStringLiteral("wb-create"));
  auto* open_window_btn = new QPushButton("Open in window", picker_);
  open_window_btn->setObjectName(QStringLiteral("wb-open-window"));
  new_row->addWidget(new_title_, 1);
  new_row->addWidget(create_btn);
  new_row->addWidget(open_window_btn);
  picker_layout->addLayout(new_row);
  connect(open_window_btn, &QPushButton::clicked, this, [this] {
    QListWidgetItem* item = board_list_->currentItem();
    if (!item) return;
    open_detached_board(item->data(Qt::UserRole).toString().toStdString());
  });
  connect(create_btn, &QPushButton::clicked, this, [this] {
    const QString title = new_title_->text().trimmed();
    if (title.isEmpty()) return;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
    if (!api_) return;
    api_->post_json(QString::fromStdString(boards_path()),
                    json_object(create_board_body(title.toStdString())), this,
                    [this](const ApiResponse& resp) {
                      if (!resp.ok) {
                        status_strip_->set_error(resp.error);
                        return;
                      }
                      json_lite::Value root;
                      NoteRecord note;
                      if (json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                           root) &&
                          parse_note(root, note)) {
                        new_title_->clear();
                        show_board(note, Snapshot{});
                      }
                    });
#endif
  });
  connect(new_title_, &QLineEdit::returnPressed, create_btn, &QPushButton::click);
  auto* hint = new QLabel(
      "Each board is a note with the #Whiteboard supertag. Its layout lives in the knowledge store.",
      picker_);
  hint->setWordWrap(true);
  picker_layout->addWidget(hint);
  stack_->addWidget(picker_);

  board_page_ = new QWidget(this);
  auto* board_layout = new QVBoxLayout(board_page_);
  auto* header = new QHBoxLayout();
  auto* back = new QPushButton("Boards", board_page_);
  back->setObjectName(QStringLiteral("wb-back"));
  connect(back, &QPushButton::clicked, this, [this] { show_picker(); });
  title_label_ = new QLabel(board_page_);
  title_label_->setObjectName(QStringLiteral("wb-title"));
  header->addWidget(back);
  header->addWidget(title_label_, 1);
  auto* detach_btn = new QPushButton("Open in window", board_page_);
  detach_btn->setObjectName(QStringLiteral("wb-detach"));
  header->addWidget(detach_btn);
  connect(detach_btn, &QPushButton::clicked, this, [this] {
    if (!board_.id.empty()) open_detached_board(board_.id);
  });
  concerns_ = new QComboBox(board_page_);
  concerns_->setObjectName(QStringLiteral("wb-concerns"));
  header->addWidget(new QLabel("Concerns project", board_page_));
  header->addWidget(concerns_);
  auto* group = new QButtonGroup(board_page_);
  related_radio_ = new QRadioButton("Related", board_page_);
  concerns_radio_ = new QRadioButton("Concerns", board_page_);
  unblock_radio_ = new QRadioButton("Might unblock", board_page_);
  related_radio_->setChecked(true);
  group->addButton(related_radio_);
  group->addButton(concerns_radio_);
  group->addButton(unblock_radio_);
  header->addWidget(related_radio_);
  header->addWidget(concerns_radio_);
  header->addWidget(unblock_radio_);
  auto on_kind = [this] {
    if (related_radio_->isChecked()) canvas_model_.kind = RelationKind::Related;
    else if (concerns_radio_->isChecked()) canvas_model_.kind = RelationKind::Concerns;
    else canvas_model_.kind = RelationKind::MightUnblock;
  };
  connect(related_radio_, &QRadioButton::toggled, this, on_kind);
  connect(concerns_radio_, &QRadioButton::toggled, this, on_kind);
  connect(unblock_radio_, &QRadioButton::toggled, this, on_kind);
  auto* export_svg = new QPushButton("Export SVG", board_page_);
  auto* export_png = new QPushButton("Export PNG", board_page_);
  export_svg->setObjectName(QStringLiteral("wb-export-svg"));
  export_png->setObjectName(QStringLiteral("wb-export-png"));
  header->addWidget(export_svg);
  header->addWidget(export_png);
  connect(export_svg, &QPushButton::clicked, this, [this] { export_board(QStringLiteral("svg")); });
  connect(export_png, &QPushButton::clicked, this, [this] { export_board(QStringLiteral("png")); });
  board_layout->addLayout(header);
  status_label_ = new QLabel(board_page_);
  status_label_->setObjectName(QStringLiteral("wb-status"));
  board_layout->addWidget(status_label_);

  auto* body = new QHBoxLayout();
  auto* palette = new QWidget(board_page_);
  palette->setObjectName(QStringLiteral("wb-palette"));
  palette->setFixedWidth(240);
  auto* palette_layout = new QVBoxLayout(palette);
  search_edit_ = new QLineEdit(palette);
  search_edit_->setPlaceholderText("Search notes");
  search_edit_->setObjectName(QStringLiteral("wb-search"));
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString& text) { search_notes(text); });
  hits_list_ = new HitList(palette);
  hits_list_->setObjectName(QStringLiteral("wb-hits"));
  hits_list_->setDragEnabled(true);
  hits_list_->setDragDropMode(QAbstractItemView::DragOnly);
  palette_layout->addWidget(search_edit_);
  palette_layout->addWidget(hits_list_, 1);
  connect(hits_list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
    if (!item) return;
    NoteHit hit;
    hit.id = item->data(Qt::UserRole).toString().toStdString();
    hit.title = item->text().toStdString();
    add_hit_as_card(hit, 40, 40);
  });
  body->addWidget(palette);
  view_ = new WhiteboardCanvas(board_page_);
  view_->setObjectName(QStringLiteral("wb-canvas"));
  view_->set_canvas(&canvas_model_);
  body->addWidget(view_, 1);
  board_layout->addLayout(body, 1);
  stack_->addWidget(board_page_);

  connect(view_, &WhiteboardCanvas::card_moved, this, [this](const QString& id, double x, double y) {
    canvas_model_.move_card(id.toStdString(), x, y);
    persist_layout();
  });
  connect(view_, &WhiteboardCanvas::card_open_requested, this,
          [this](const QString& id) { open_card(id.toStdString()); });
  connect(view_, &WhiteboardCanvas::arrow_requested, this,
          [this](const QString& from, const QString& to) {
            simulate_arrow(from.toStdString(), to.toStdString());
          });
  connect(view_, &WhiteboardCanvas::card_deleted, this, [this](const QString& id) {
    const auto previous = canvas_model_.arrows_on_canvas();
    canvas_model_.delete_shapes({id.toStdString()});
    for (const auto& write : canvas_model_.apply_user_change(previous)) write_relation(write);
    last_arrows_ = canvas_model_.arrows_on_canvas();
    view_->rebuild();
    persist_layout();
  });
  connect(view_, &WhiteboardCanvas::card_dropped, this,
          [this](const QByteArray& payload, QPointF at) {
            json_lite::Value root;
            if (!json_lite::parse(payload.toStdString(), root) || !root.is_object()) return;
            NoteHit hit;
            hit.id = root.string_or("noteId");
            hit.title = root.string_or("title");
            drop_hit_as_card(hit, at.x(), at.y());
          });

  stack_->setCurrentWidget(picker_);
}

void WhiteboardWidget::set_api(rp::dashboard::ApiClient* api) { api_ = api; }

void WhiteboardWidget::set_navigate(
    std::function<void(const rp::dashboard::NavigationRequest&)> navigate) {
  navigate_ = std::move(navigate);
}

void WhiteboardWidget::reload() { show_picker(); }

void WhiteboardWidget::show_picker() {
  saver_.flush();
  board_ = NoteRecord{};
  stack_->setCurrentWidget(picker_);
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading whiteboards…"));
  api_->get_json(QString::fromStdString(boards_path()), this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      return;
    }
    status_strip_->settle();
    json_lite::Value root;
    std::vector<NoteSummary> boards;
    if (json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root) &&
        parse_notes_list(root, boards)) {
      set_boards(boards);
    }
  });
#endif
}

void WhiteboardWidget::set_boards(const std::vector<NoteSummary>& boards) {
  boards_ = boards;
  board_list_->clear();
  for (const auto& board : boards_) {
    auto* item = new QListWidgetItem(QString::fromStdString(board.title), board_list_);
    item->setData(Qt::UserRole, QString::fromStdString(board.id));
  }
}

int WhiteboardWidget::picker_count() const { return board_list_->count(); }

void WhiteboardWidget::open_board(const std::string& board_id) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json(QString::fromStdString(board_path(board_id)), this,
                 [this, board_id](const ApiResponse& resp) {
    if (!resp.ok) {
      status_text_ = "That board note is gone.";
      status_label_->setText(QString::fromStdString(status_text_));
      return;
    }
    json_lite::Value root;
    NoteRecord note;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root) ||
        !parse_note(root, note)) {
      return;
    }
    api_->get_json(QString::fromStdString(layout_path(board_id)), this,
                   [this, note](const ApiResponse& layout_resp) {
      Snapshot snap;
      if (layout_resp.ok) {
        json_lite::Value layout_root;
        bool missing = true;
        if (json_lite::parse(layout_resp.json.toJson(QJsonDocument::Compact).toStdString(),
                             layout_root)) {
          parse_layout_reply(layout_root, snap, &missing);
        }
      }
      show_board(note, snap);
    });
  });
#else
  for (const auto& board : boards_) {
    if (board.id == board_id) {
      show_board(board_from_summary(board), Snapshot{});
      return;
    }
  }
#endif
}

void WhiteboardWidget::show_board(const NoteRecord& board, const Snapshot& snap,
                                 const std::map<std::string, NoteRecord>& notes) {
  board_ = board;
  notes_ = notes;
  title_label_->setText(QString::fromStdString(board.title));
  canvas_model_.load_snapshot(snap);
  if (!notes_.empty()) canvas_model_.render_graph_arrows(notes_);
  last_arrows_ = canvas_model_.arrows_on_canvas();
  view_->set_canvas(&canvas_model_);
  stack_->setCurrentWidget(board_page_);
}

void WhiteboardWidget::set_hits(const std::vector<NoteHit>& hits) {
  hits_list_->clear();
  for (const auto& hit : hits) {
    auto* item = new QListWidgetItem(QString::fromStdString(hit.title), hits_list_);
    item->setData(Qt::UserRole, QString::fromStdString(hit.id));
    item->setToolTip(QStringLiteral("Add as card"));
  }
}

void WhiteboardWidget::set_relation_kind(RelationKind kind) {
  canvas_model_.kind = kind;
  related_radio_->setChecked(kind == RelationKind::Related);
  concerns_radio_->setChecked(kind == RelationKind::Concerns);
  unblock_radio_->setChecked(kind == RelationKind::MightUnblock);
}

void WhiteboardWidget::search_notes(const QString& query) {
  if (query.trimmed().isEmpty()) {
    hits_list_->clear();
    return;
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json(QString::fromStdString(search_path(query.toStdString())), this,
                 [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    std::vector<NoteHit> hits;
    if (json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root) &&
        parse_hits(root, hits)) {
      set_hits(hits);
    }
  });
#endif
}

void WhiteboardWidget::place_card(const NoteRecord& note, double x, double y, const std::string& anchor,
                                 const std::string& excerpt) {
  notes_[note.id] = note;
  canvas_model_.add_card(note, x, y, anchor, excerpt);
  view_->rebuild();
  persist_layout();
}

void WhiteboardWidget::add_hit_as_card(const NoteHit& hit, double x, double y) {
  auto found = notes_.find(hit.id);
  if (found != notes_.end()) {
    canvas_model_.add_card(found->second, x, y);
    view_->rebuild();
    persist_layout();
    return;
  }
  NoteRecord note;
  note.id = hit.id;
  note.title = hit.title;
  canvas_model_.add_card(note, x, y);
  view_->rebuild();
  persist_layout();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json(QString::fromStdString(note_path(hit.id)), this, [this, x, y](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    NoteRecord loaded;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root) ||
        !parse_note(root, loaded)) {
      return;
    }
    notes_[loaded.id] = loaded;
    for (auto& card : canvas_model_.snapshot().cards) {
      if (card.note_id == loaded.id) {
        canvas_model_.delete_shapes({card.id});
        canvas_model_.add_card(loaded, x, y, "", "", card.id);
        break;
      }
    }
    view_->rebuild();
    persist_layout();
  });
#endif
}

void WhiteboardWidget::simulate_drop(const NoteHit& hit, double x, double y) {
  drop_hit_as_card(hit, x, y);
}

void WhiteboardWidget::set_drop_anchor_choice(std::optional<std::string> choice) {
  drop_anchor_choice_ = std::move(choice);
}

std::optional<std::string> WhiteboardWidget::pick_drop_anchor(
    const std::vector<std::pair<std::string, std::string>>& anchors) {
  if (drop_anchor_choice_) return drop_anchor_choice_;

  QDialog dialog(this);
  dialog.setObjectName(QStringLiteral("wb-anchor-picker"));
  dialog.setWindowTitle(QStringLiteral("Pick a block anchor"));
  auto* layout = new QVBoxLayout(&dialog);
  layout->addWidget(new QLabel(QStringLiteral("This note has block anchors. Pick one, or none."),
                               &dialog));
  auto* list = new QListWidget(&dialog);
  list->setObjectName(QStringLiteral("wb-anchor-list"));
  auto* none = new QListWidgetItem(QStringLiteral("No anchor"), list);
  none->setData(Qt::UserRole, QString());
  for (const auto& anchor : anchors) {
    const QString label = QStringLiteral("^") + QString::fromStdString(anchor.first) +
                          (anchor.second.empty()
                               ? QString()
                               : QStringLiteral(" — ") + QString::fromStdString(anchor.second));
    auto* item = new QListWidgetItem(label, list);
    item->setData(Qt::UserRole, QString::fromStdString(anchor.first));
  }
  layout->addWidget(list, 1);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
  layout->addWidget(buttons);
  connect(list, &QListWidget::currentItemChanged, &dialog,
          [buttons](QListWidgetItem* current, QListWidgetItem*) {
            buttons->button(QDialogButtonBox::Ok)->setEnabled(current != nullptr);
          });
  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  connect(list, &QListWidget::itemDoubleClicked, &dialog, [&dialog](QListWidgetItem*) {
    dialog.accept();
  });
  if (dialog.exec() != QDialog::Accepted || !list->currentItem()) return std::nullopt;
  return list->currentItem()->data(Qt::UserRole).toString().toStdString();
}

void WhiteboardWidget::finish_drop(
    const NoteRecord& note, const std::vector<std::pair<std::string, std::string>>& anchors, double x,
    double y) {
  std::string chosen;
  std::string excerpt;
  if (drop_needs_anchor_pick(anchors)) {
    const auto pick = pick_drop_anchor(anchors);
    if (!pick) return;
    chosen = resolve_drop_anchor(anchors, *pick);
    excerpt = excerpt_for_anchor(anchors, chosen);
  }
  place_card(note, x, y, chosen, excerpt);
}

void WhiteboardWidget::drop_hit_as_card(const NoteHit& hit, double x, double y) {
  auto found = notes_.find(hit.id);
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_) {
    api_->get_json(QString::fromStdString(note_path(hit.id)), this,
                   [this, hit, x, y](const ApiResponse& resp) {
      NoteRecord note;
      note.id = hit.id;
      note.title = hit.title;
      if (resp.ok) {
        json_lite::Value root;
        NoteRecord loaded;
        if (json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root) &&
            parse_note(root, loaded)) {
          note = loaded;
        }
      }
      api_->get_json(QString::fromStdString(note_anchors_path(hit.id)), this,
                     [this, note, x, y](const ApiResponse& anchors_resp) {
                       std::vector<std::pair<std::string, std::string>> anchors = note.anchors;
                       if (anchors_resp.ok) {
                         json_lite::Value root;
                         std::vector<std::pair<std::string, std::string>> parsed;
                         if (json_lite::parse(
                                 anchors_resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                 root) &&
                             parse_anchors_reply(root, parsed)) {
                           anchors = std::move(parsed);
                         }
                       }
                       finish_drop(note, anchors, x, y);
                     });
    });
    return;
  }
#endif
  NoteRecord note;
  if (found != notes_.end()) {
    note = found->second;
  } else {
    note.id = hit.id;
    note.title = hit.title;
  }
  finish_drop(note, note.anchors, x, y);
}

void WhiteboardWidget::open_detached_board(const std::string& board_id) {
  if (!allow_detach_ || board_id.empty()) return;
  if (QWidget* existing = detached_board_window(board_id)) {
    existing->show();
    existing->raise();
    existing->activateWindow();
    return;
  }

  auto* window = new QWidget(nullptr, Qt::Window);
  window->setAttribute(Qt::WA_DeleteOnClose);
  window->setObjectName(QString::fromStdString(board_window_name(board_id)));
  window->resize(1100, 700);
  auto* layout = new QVBoxLayout(window);
  layout->setContentsMargins(0, 0, 0, 0);
  auto* inner = new WhiteboardWidget(window);
  inner->set_allow_detach(false);
  inner->set_api(api_);
  inner->set_navigate(navigate_);
  inner->set_boards(boards_);
  layout->addWidget(inner);
  window->setWindowTitle(QString::fromStdString(board_window_name(board_id)));

  NoteSummary summary;
  for (const auto& board : boards_) {
    if (board.id == board_id) {
      summary = board;
      break;
    }
  }

  remember_detached(board_id, window);
  window->installEventFilter(new DetachedWindowCloser(window));
  const bool copied_open_board = board_.id == board_id;
  if (copied_open_board) {
    inner->show_board(board_, canvas_model_.snapshot(), notes_);
  } else if (!summary.id.empty()) {
    inner->show_board(board_from_summary(summary), Snapshot{});
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  // Reloading a missing layout would replace the copied canvas with an empty board.
  if (api_ && !copied_open_board) inner->open_board(board_id);
#endif
  window->show();
}

QWidget* WhiteboardWidget::detached_board_window(const std::string& board_id) const {
  auto it = detached_windows_.find(board_id);
  if (it == detached_windows_.end()) return nullptr;
  return it->second;
}

int WhiteboardWidget::detached_window_count() const {
  return static_cast<int>(detached_windows_.size());
}

void WhiteboardWidget::remember_detached(const std::string& board_id, QWidget* window) {
  detached_windows_[board_id] = window;
  connect(window, &QObject::destroyed, this, [this, board_id] {
    detached_windows_.erase(board_id);
  });
}

void WhiteboardWidget::open_card(const std::string& shape_id) {
  const NoteCard* card = canvas_model_.find_card(shape_id);
  if (!card) return;
  CardOpenSource source{card->note_id, card->title, card->supertag, card->anchor};
  bool has_pdf = false;
  auto found = notes_.find(card->note_id);
  if (found != notes_.end()) has_pdf = !found->second.paper_path.empty();
  last_open_ = resolve_open_target(source, has_pdf);
  if (!navigate_) return;
  rp::dashboard::NavigationRequest req;
  req.screen_id = navigation_screen(last_open_);
  req.params["note"] = last_open_.id;
  if (!last_open_.block.empty()) req.params["block"] = last_open_.block;
  if (last_open_.reader) req.params["paper"] = last_open_.id;
  navigate_(req);
}

void WhiteboardWidget::simulate_title_open(const std::string& shape_id) { open_card(shape_id); }

void WhiteboardWidget::simulate_arrow(const std::string& from_shape, const std::string& to_shape) {
  const auto previous = canvas_model_.arrows_on_canvas();
  canvas_model_.draw_arrow("", from_shape, to_shape, canvas_model_.kind);
  for (const auto& write : canvas_model_.apply_user_change(previous)) write_relation(write);
  last_arrows_ = canvas_model_.arrows_on_canvas();
  view_->rebuild();
  persist_layout();
}

void WhiteboardWidget::write_relation(const RelationWrite& write) {
  auto found = notes_.find(write.note_id);
  NoteRecord note = found != notes_.end() ? found->second : NoteRecord{};
  note.id = write.note_id;
  auto* field = &note.related;
  if (write.kind == RelationKind::Concerns) field = &note.concerns;
  if (write.kind == RelationKind::MightUnblock) field = &note.might_unblock;
  *field = write.add ? add_relation(*field, write.target) : remove_relation(*field, write.target);
  notes_[note.id] = note;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  ApiRequest request;
  request.verb = "PATCH";
  request.path = QString::fromStdString(note_path(write.note_id));
  request.body = QJsonDocument(json_object(patch_relations_body(relation_field(write.kind), *field)))
                     .toJson(QJsonDocument::Compact);
  request.content_type = "application/json";
  api_->send(request, this, [this, note](const ApiResponse& resp) {
                     if (!resp.ok) {
                       status_text_ = "Could not write the " +
                                      relation_label(canvas_model_.kind) + " relation.";
                       status_label_->setText(QString::fromStdString(status_text_));
                       return;
                     }
                     json_lite::Value root;
                     NoteRecord updated;
                     if (json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                          root) &&
                         parse_note(root, updated)) {
                       notes_[updated.id] = updated;
                     }
                   });
#else
  (void)write;
#endif
}

void WhiteboardWidget::persist_layout() {
  if (board_.id.empty()) return;
  saver_.schedule(layout_body(canvas_model_.snapshot()));
  save_timer_->start();
}

QByteArray WhiteboardWidget::render_export(const QString& format) const {
  if (format == QStringLiteral("png")) return view_->render_png();
  if (format == QStringLiteral("svg")) return view_->render_svg();
  return {};
}

void WhiteboardWidget::export_board(const QString& format) {
  const QByteArray data = render_export(format);
  if (data.isEmpty()) {
    status_text_ = "There are no cards to export.";
    status_label_->setText(QString::fromStdString(status_text_));
    return;
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || board_.id.empty()) {
    status_text_ = "Rendered " + format.toUpper().toStdString() + "; no control connection to save it.";
    status_label_->setText(QString::fromStdString(status_text_));
    return;
  }
  status_text_ = "Exporting " + format.toUpper().toStdString() + "…";
  status_label_->setText(QString::fromStdString(status_text_));
  const QJsonObject body{{QStringLiteral("format"), format},
                         {QStringLiteral("data"), QString::fromLatin1(data.toBase64())}};
  api_->post_json(QString::fromStdString(export_path(board_.id)), body, this,
                  [this, format](const ApiResponse& resp) {
                    if (!resp.ok) {
                      status_text_ = "Export failed: " + resp.error.toStdString();
                    } else {
                      status_text_ = "Exported " + format.toUpper().toStdString() + " to " +
                                     resp.json.object().value(QStringLiteral("path")).toString().toStdString();
                    }
                    status_label_->setText(QString::fromStdString(status_text_));
                  });
#else
  status_text_ = "Rendered " + format.toUpper().toStdString() + ".";
  status_label_->setText(QString::fromStdString(status_text_));
#endif
}

void WhiteboardWidget::flush_layout() { saver_.flush(); }

WhiteboardScreen::WhiteboardScreen(QWidget* parent) { widget_ = new WhiteboardWidget(parent); }

rp::dashboard::ScreenDescriptor WhiteboardScreen::descriptor() const {
  return {kScreenId, "Whiteboard", "Agents",
          "Spatial note cards and typed relations on a knowledge-store canvas"};
}

void WhiteboardScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
  widget_->set_navigate(ctx.navigate);
}

void WhiteboardScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  auto it = request.params.find("board");
  if (it != request.params.end() && !it->second.empty()) {
    widget_->open_board(it->second);
    return;
  }
  widget_->reload();
}

void WhiteboardScreen::on_deactivated() { widget_->flush_layout(); }

}  // namespace rp::dashboard::whiteboard
