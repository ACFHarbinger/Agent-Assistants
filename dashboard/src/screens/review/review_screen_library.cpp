// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
#include "review_screen.hpp"

#include "ui/frame/layout_store.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QChildEvent>
#include <QColor>
#include <QDateTime>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QFileInfo>
#include <QPalette>
#include <QSettings>
#include <QSizePolicy>
#include <QTimer>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeWidget>

#include <vector>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "meta_panel_widget.hpp"
#include "model_preview.hpp"

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
#include "clip_player_widget.hpp"
#define RP_REVIEW_CLIP_PLAYERS 1
#else
#define RP_REVIEW_CLIP_PLAYERS 0
#endif

#include "review_screen_detail.hpp"

namespace rp::dashboard::review {

void ReviewWidget::set_repo_root(const QString& dir) {
  repo_root_ = dir;
  std::map<std::string, std::string> env;
  const QStringList names = {QStringLiteral("HOME"), QStringLiteral("ROGUE_PLAY_MEDIA_CLIPS"),
                             QStringLiteral("ROGUE_PLAY_MEDIA_CONCEPTS"),
                             QStringLiteral("ROGUE_PLAY_MEDIA_UI"),
                             QStringLiteral("ROGUE_PLAY_MEDIA_MODELS"),
                             QStringLiteral("ROGUE_PLAY_MEDIA_ART_MODELS"),
                             QStringLiteral("ROGUE_PLAY_MEDIA_OUTFITS"),
                             QStringLiteral("ROGUE_PLAY_PACKS")};
  for (const QString& name : names) {
    const QByteArray value = qgetenv(name.toUtf8().constData());
    if (!value.isEmpty()) env[name.toStdString()] = std::string(value.constData());
  }
  const auto roots = resolve_media_roots(dir.toStdString(), env);
  QMap<QString, QString> qroots;
  for (const auto& [id, path] : roots) {
    qroots.insert(QString::fromStdString(id), QString::fromStdString(path));
  }
  thumbs_->set_local_roots(qroots);
}

void ReviewWidget::reload_meta_index() {
  if (meta_file_.isEmpty()) {
    meta_text_.clear();
    return;
  }
  QFileInfo info(meta_file_);
  const long long mtime = info.exists() ? static_cast<long long>(info.lastModified().toMSecsSinceEpoch())
                                        : 0;
  if (mtime == meta_file_mtime_) return;
  meta_file_mtime_ = mtime;
  meta_text_.clear();
  if (!info.isFile()) return;
  QFile file(meta_file_);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
  std::vector<std::string> lines;
  while (!file.atEnd()) {
    lines.push_back(QString::fromUtf8(file.readLine()).trimmed().toStdString());
  }
  meta_text_ = index_meta_text_lines(lines);
}

void ReviewWidget::save_library_state() {
  if (!session_restored_) return;
  LibraryState& state = library_state_[library_id(library_)];
  state.dir = dir_;
  state.open_key = open_key_;
  state.thumb_px = thumb_px_;
  state.unreviewed_only = unreviewed_only_;
  // Persist for the next app run.
  QSettings settings;
  settings.beginGroup(QStringLiteral("review/positions"));
  settings.setValue(QString::fromStdString(library_id(library_) + "/dir"),
                    QString::fromStdString(state.dir));
  settings.setValue(QString::fromStdString(library_id(library_) + "/open"),
                    QString::fromStdString(state.open_key));
  settings.setValue(QString::fromStdString(library_id(library_) + "/thumb"), state.thumb_px);
  settings.setValue(QString::fromStdString(library_id(library_) + "/unreviewed"),
                    state.unreviewed_only);
  settings.setValue(QStringLiteral("last_library"), QString::fromStdString(library_id(library_)));
}

void ReviewWidget::restore_session() {
  QSettings settings;
  settings.beginGroup(QStringLiteral("review/positions"));
  const QStringList libs = {QStringLiteral("packs"),    QStringLiteral("concepts"),
                            QStringLiteral("ui"),       QStringLiteral("clips"),
                            QStringLiteral("models"),   QStringLiteral("art_models"),
                            QStringLiteral("outfits"),  QStringLiteral("igp")};
  for (const QString& lib : libs) {
    if (!settings.contains(lib + QStringLiteral("/dir"))) continue;
    LibraryState state;
    state.dir = settings.value(lib + QStringLiteral("/dir")).toString().toStdString();
    state.open_key = settings.value(lib + QStringLiteral("/open")).toString().toStdString();
    // The person's default thumbnail size (ui.thumbnail_px) when this library has none saved.
    const int default_thumb =
        rp::dashboard::common::LayoutStore::preference_default("ui.thumbnail_px").value_or("185").toInt();
    state.thumb_px = settings.value(lib + QStringLiteral("/thumb"), default_thumb).toInt();
    state.unreviewed_only = settings.value(lib + QStringLiteral("/unreviewed"), false).toBool();
    library_state_[lib.toStdString()] = state;
  }
  const QString last = settings.value(QStringLiteral("last_library")).toString();
  if (!last.isEmpty()) {
    if (const auto parsed = parse_library(last.toStdString())) library_ = *parsed;
  }
  const auto it = library_state_.find(library_id(library_));
  if (it != library_state_.end()) {
    dir_ = it->second.dir;
    open_key_ = it->second.open_key;
    thumb_px_ = clamp_thumb(it->second.thumb_px);
    unreviewed_only_ = it->second.unreviewed_only;
    thumb_slider_->setValue(thumb_px_);
    unreviewed_check_->setChecked(unreviewed_only_);
  }
  session_restored_ = true;
}

void ReviewWidget::mark_shown_read() {
  if (is_pack_root(library_)) return;
  std::vector<GridItem> targets;
  for (const GridItem& item : filtered_) {
    if (!is_seen(item) && !is_reviewed(item, verdicts_)) targets.push_back(item);
  }
  if (targets.empty()) {
    set_notice(QStringLiteral("Nothing to mark: every shown item is already read."));
    return;
  }
  set_notice(QStringLiteral("Marking %1 shown items read…").arg(targets.size()));
  auto remaining = std::make_shared<int>(static_cast<int>(targets.size()));
  auto marked = std::make_shared<int>(0);
  const int total = static_cast<int>(targets.size());
  for (const GridItem& item : targets) {
    const std::string seen_key = seen_key_of(item);
    seen_local_.insert(seen_key);
    post_json(QStringLiteral("/media/seen"),
              seen_request_json(item.library, item_rel(item, ""), item.worktree),
              [this, remaining, marked, total](const QString&) {
                *marked += 1;
                if (--(*remaining) == 0) {
                  ++tick_;
                  refresh_all();
                  set_notice(QStringLiteral("Marked %1 items read.").arg(total));
                }
              },
              [this, remaining, marked, total](const QString&) {
                if (--(*remaining) == 0) {
                  ++tick_;
                  refresh_all();
                  set_notice(QStringLiteral("Marked %1 of %2 items read (some failed).")
                                 .arg(*marked)
                                 .arg(total));
                }
              });
  }
}

void ReviewWidget::rebuild_folder_tree_with(const std::vector<std::string>& dirs) {
  const QString label = library_ == Library::Packs
                            ? QStringLiteral("art_samples/")
                            : qstr(library_label(library_));
  // Keep the tree when the clicked folder is already in it: refresh only that
  // node's children so the ancestors between it and the library root stay visible.
  if (folder_tree_->topLevelItemCount() == 1 && folder_tree_->topLevelItem(0)->text(0) == label) {
    const QString want = qstr(dir_);
    QTreeWidgetItem* existing = nullptr;
    std::vector<QTreeWidgetItem*> stack{folder_tree_->topLevelItem(0)};
    while (!stack.empty() && !existing) {
      QTreeWidgetItem* node = stack.back();
      stack.pop_back();
      if (node->data(0, Qt::UserRole + 2).toString() != QStringLiteral("__loading__") &&
          node->data(0, Qt::UserRole).toString() == want) {
        existing = node;
        break;
      }
      for (int i = 0; i < node->childCount(); ++i) stack.push_back(node->child(i));
    }
    if (existing) {
      qDeleteAll(existing->takeChildren());
      for (const std::string& name : dirs) {
        auto* child = new QTreeWidgetItem(existing);
        child->setText(0, qstr(name) + QStringLiteral("/"));
        child->setData(0, Qt::UserRole, qstr(dir_.empty() ? name : dir_ + "/" + name));
        child->addChild(new QTreeWidgetItem());
        child->child(0)->setData(0, Qt::UserRole + 2, QStringLiteral("__loading__"));
      }
      for (QTreeWidgetItem* up = existing; up; up = up->parent()) folder_tree_->expandItem(up);
      folder_tree_->setCurrentItem(existing);
      return;
    }
  }
  folder_tree_->clear();
  auto* root_item = new QTreeWidgetItem(folder_tree_);
  root_item->setText(0, label);
  root_item->setData(0, Qt::UserRole, QString());
  for (const std::string& name : dirs) {
    auto* child = new QTreeWidgetItem(root_item);
    child->setText(0, qstr(name) + QStringLiteral("/"));
    // Full rel from the library root, not just the folder name: clicking a
    // subfolder below depth 1 otherwise fetches dir=<name> and 404s
    // ("unknown folder"), which also shifted the layout under the cursor.
    child->setData(0, Qt::UserRole,
                   qstr(dir_.empty() ? name : dir_ + "/" + name));
    child->addChild(new QTreeWidgetItem());
    child->child(0)->setData(0, Qt::UserRole + 2, QStringLiteral("__loading__"));
  }
  folder_tree_->expandItem(root_item);
  // Reveal the current dir inside the tree without emitting clicks.
  if (!dir_.empty()) {
    QTreeWidgetItem* node = root_item;
    const QStringList parts = qstr(dir_).split(QLatin1Char('/'));
    for (const QString& part : parts) {
      QTreeWidgetItem* found = nullptr;
      for (int i = 0; i < node->childCount(); ++i) {
        if (node->child(i)->text(0) == part + QStringLiteral("/")) {
          found = node->child(i);
          break;
        }
      }
      if (!found) break;
      folder_tree_->expandItem(found);
      node = found;
    }
    if (node && node != root_item) folder_tree_->setCurrentItem(node);
  }
}

void ReviewWidget::rebuild_folder_tree() { rebuild_folder_tree_with({}); }

// ---------------------------------------------------------------------------
// Tabs and breadcrumbs

void ReviewWidget::rebuild_library_tabs() {
  // The library set is static, so update buttons in place: deleting and
  // recreating them on every refresh raced real clicks (a button could be
  // destroyed between press and release, crashing the dashboard) — #240.
  QLayout* layout = library_tabs_->layout();
  for (Library lib : all_libraries()) {
    const auto existing = library_buttons_.find(lib);
    QPushButton* button = existing != library_buttons_.end() ? existing->second : nullptr;
    if (button == nullptr) {
      button = new QPushButton(qstr(library_label(lib)), library_tabs_);
      button->setCheckable(true);
      library_buttons_[lib] = button;
      layout->addWidget(button);
      if (lib != Library::Packs) {
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        button->setToolTip(QStringLiteral("Right-click for Mark all as read"));
        connect(button, &QWidget::customContextMenuRequested, this, [this, lib](const QPoint& pos) {
          QMenu menu(this);
          menu.addAction(QStringLiteral("Mark whole library read"), this, [this, lib] {
            post_mark_dir("", true, lib);
          });
          menu.exec(static_cast<QWidget*>(sender())->mapToGlobal(pos));
        });
      }
      connect(button, &QPushButton::clicked, this, [this, lib] { on_library_tab_clicked(lib); });
    }
    button->setChecked(lib == library_);
    long long count = 0;
    if (lib != Library::Packs) {
      const auto it = unreviewed_.by_root.find(library_id(lib));
      if (it != unreviewed_.by_root.end()) count = it->second;
    }
    const auto root_it = std::find_if(roots_.begin(), roots_.end(), [&](const auto& row) {
      return row.first == library_id(lib);
    });
    QString text = qstr(library_label(lib));
    if (root_it != roots_.end() && !root_it->second && lib != Library::Packs) text += QStringLiteral(" (missing)");
    if (count > 0) text += QStringLiteral(" [%1]").arg(count);
    button->setText(text);
  }
  if (auto* box = qobject_cast<QBoxLayout*>(layout)) {
    // Keep exactly one trailing stretch.
    for (int i = 0; i < box->count(); ++i) {
      if (box->itemAt(i)->spacerItem() != nullptr) return;
    }
    box->addStretch(1);
  }
}

void ReviewWidget::on_library_tab_clicked(Library lib) {
  if (lib == library_) return;
  save_library_state();
  library_ = lib;
  dir_.clear();
  open_key_.clear();
  close_item();
  query_.clear();
  search_edit_->setText(QString());
  verdict_filter_ = VerdictFilter::All;
  verdict_combo_->setCurrentIndex(0);
  tag_query_.clear();
  tag_edit_->setText(QString());
  // Restore the remembered position for this library, if any.
  const auto it = library_state_.find(library_id(lib));
  if (it != library_state_.end()) {
    dir_ = it->second.dir;
    open_key_ = it->second.open_key;
    thumb_px_ = clamp_thumb(it->second.thumb_px);
    unreviewed_only_ = it->second.unreviewed_only;
    thumb_slider_->setValue(thumb_px_);
    unreviewed_check_->setChecked(unreviewed_only_);
  }
  refresh_all();
}

void ReviewWidget::rebuild_type_tabs() {
  QLayout* layout = type_tabs_->layout();
  while (QLayoutItem* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  const TypeFilter filters[] = {TypeFilter::All, TypeFilter::Image, TypeFilter::Video, TypeFilter::Model};
  for (TypeFilter filter : filters) {
    auto* button = new QPushButton(qstr(type_filter_label(filter)), type_tabs_);
    button->setCheckable(true);
    button->setChecked(filter == type_filter_);
    long long count = 0;
    if (filter == TypeFilter::All) {
      count = unreviewed_.total;
    } else if (filter == TypeFilter::Image) {
      for (const char* root : {"concepts", "ui", "outfits", "igp"}) {
        const auto it = unreviewed_.by_root.find(root);
        if (it != unreviewed_.by_root.end()) count += it->second;
      }
    } else if (filter == TypeFilter::Video) {
      const auto it = unreviewed_.by_root.find("clips");
      if (it != unreviewed_.by_root.end()) count = it->second;
    } else {
      for (const char* root : {"models", "art_models"}) {
        const auto it = unreviewed_.by_root.find(root);
        if (it != unreviewed_.by_root.end()) count += it->second;
      }
    }
    if (count > 0) button->setText(button->text() + QStringLiteral(" [%1]").arg(count));
    connect(button, &QPushButton::clicked, this, [this, filter] {
      type_filter_ = filter;
      open_key_.clear();
      close_item();
      const Library dest = default_library_for_type(filter, library_);
      if (dest != library_) {
        library_ = dest;
        dir_.clear();
      }
      rebuild_library_tabs();
      rebuild_type_tabs();
      refresh_listing();
    });
    layout->addWidget(button);
  }
  if (auto* box = qobject_cast<QBoxLayout*>(layout)) box->addStretch(1);
}

void ReviewWidget::rebuild_breadcrumbs() { update_position_readout(); }

// ---------------------------------------------------------------------------
// Grid and filtering

void ReviewWidget::apply_filter_and_rebuild() {
  ItemFilter filter;
  filter.type = type_filter_;
  filter.query = query_;
  filter.unreviewed_only = unreviewed_only_;
  filter.linked = linked_;
  filter.verdict = verdict_filter_;
  filter.tag_query = tag_query_;
  filtered_ = filter_items(items_, filter, verdicts_, meta_text_);
  rebuild_breadcrumbs();
  rebuild_grid();
  rebuild_viewer();
  refresh_bulk_bar();
}

void ReviewWidget::rebuild_grid() {
  thumb_cells_.clear();
  thumbs_requested_at_ = QDateTime::currentMSecsSinceEpoch();
  thumbs_->set_http_fallback(api_.client()->target());
  first_thumb_ready_at_ = 0;
  all_thumbs_ready_at_ = 0;
  thumbs_ready_count_ = 0;
  thumbs_total_count_ = 0;  // bumped per image request below
  for (auto* cell : grid_cells_) {
    cell->hide();
    cell->deleteLater();
  }
  grid_cells_.clear();
  render_band();
}

// filtered_ is the full model. Materialize just the viewport and one extra
// row above and below. Retain overlapping cells (including focus) on scroll.
void ReviewWidget::render_band() {
  if (laying_out_) return;
  QScopedValueRollback<bool> guard(laying_out_, true);
  auto* view = grid_scroll_->viewport();
  const int width = thumb_px_ + 30;
  const int height = thumb_px_ + fontMetrics().height() + 26;
  const int columns = std::max(1, view->width() / width);
  const int count = static_cast<int>(filtered_.size());
  const int rows = (count + columns - 1) / columns;
  grid_scroll_->widget()->setMinimumHeight(rows * height);
  const int y = grid_scroll_->verticalScrollBar()->value();
  const int first = std::max(0, y / height - 1) * columns;
  const int last = std::min(count, ((y + view->height()) / height + 2) * columns);
  for (auto it = grid_cells_.begin(); it != grid_cells_.end();) {
    if (it.key() >= first && it.key() < last) {
      ++it;
      continue;
    }
    auto* cell = it.value();
    const QString key = cell->property("thumb_key").toString();
    if (!key.isEmpty()) {
      auto& cells = thumb_cells_[key];
      cells.removeAll(cell);
      if (cells.isEmpty()) thumb_cells_.remove(key);
    }
    cell->hide();
    cell->deleteLater();
    it = grid_cells_.erase(it);
  }
  for (int i = first; i < last; ++i) {
    const QRect box(i % columns * width + 3, i / columns * height + 3, width - 6, height - 6);
    if (auto* existing = grid_cells_.value(i)) {
      existing->setGeometry(box);
      continue;
    }
    const GridItem& item = filtered_[i];
    auto* cell = new QToolButton(grid_scroll_->widget());
    cell->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    cell->setFixedWidth(thumb_px_ + 24);
    cell->setText(qstr(item.name));
    cell->setProperty("review_key", qstr(item_key(item)));
    const bool unreviewed = is_new_item(item, verdicts_);
    const bool open = item_key(item) == open_key_;
    cell->setObjectName(QStringLiteral("reviewCell"));
    cell->setProperty("unreviewed", unreviewed);
    cell->setCheckable(true);
    cell->setChecked(open);
    QString caption = qstr(thumbnail_caption(item, verdicts_));
    const auto badge_it = badges_.find(badge_key(item_rel(item, ""), item.worktree));
    if (badge_it == badges_.end()) {
      const auto bare = badges_.find(item_rel(item, ""));
      if (bare != badges_.end() && !bare->second.tier.empty())
        caption += QStringLiteral("\ntier ") + qstr(bare->second.tier);
    } else if (!badge_it->second.tier.empty()) {
      caption += QStringLiteral("\ntier ") + qstr(badge_it->second.tier);
    }
    if (unreviewed) caption += QStringLiteral("\nNew");
    cell->setToolTip(caption);
    // Placeholder glyph per kind until a thumbnail arrives.
    cell->setIconSize(QSize(thumb_px_, thumb_px_));
    if (item.kind == Kind::Video) {
      cell->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    } else if (item.kind == Kind::Model) {
      const QString state = is_supported_model_extension(qstr(item.name))
                                ? QStringLiteral("Loading model…")
                                : QStringLiteral("Unsupported model extension");
      cell->setIcon(QIcon(QPixmap::fromImage(model_state_thumbnail(state, thumb_px_))));
      cell->setProperty("model_state", state);
    } else {
      cell->setIcon(style()->standardIcon(QStyle::SP_FileDialogContentsView));
    }
    // #240: thumbnails generate off the UI thread via ThumbnailProvider
    // (memory + disk cache); cells stay placeholders until their key resolves.
    const std::string key = item_key(item);
    QString thumb_key;
    if (item.kind == Kind::Image || item.kind == Kind::Model) {
      const QString root_id = QString::fromStdString(library_id(item.library));
      const QString rel = QString::fromStdString(item_rel(item, ""));
      QString worktree;
      if (item.worktree) {
        worktree = QString::fromStdString(*item.worktree);
      } else {
        const auto trees = selected_worktrees();
        if (trees.size() == 1) worktree = QString::fromStdString(trees[0]);
      }
      thumb_key = thumbs_->request(root_id, rel, item.mtime, thumb_px_, worktree);
      thumb_cells_[thumb_key].append(cell);
      thumbs_total_count_ += 1;
    }
    cell->setProperty("thumb_key", thumb_key);
    cell->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(cell, &QWidget::customContextMenuRequested, this, [this, item](const QPoint& pos) {
      if (is_pack_root(item.library)) return;
      QMenu menu(this);
      menu.addAction(QStringLiteral("Mark read"), this, [this, item] { mark_seen_local(item); });
      menu.exec(static_cast<QWidget*>(sender())->mapToGlobal(pos));
    });
    connect(cell, &QToolButton::clicked, this, [this, key] { on_grid_clicked(key); });
    const bool picked = selected_keys_.count(key) != 0;
    cell->setProperty("bulk_selected", picked);
    if (picked && !open) cell->setChecked(true);
    grid_cells_.insert(i, cell);
    cell->setGeometry(box);
    cell->show();
    watch_keys(cell);
  }
}

// ---------------------------------------------------------------------------
// Viewer

const GridItem* find_by_key(const std::vector<GridItem>& items, const std::string& key) {
  for (const GridItem& item : items) {
    if (item_key(item) == key) return &item;
  }
  return nullptr;
}

void ReviewWidget::open_item(const std::string& key) {
  open_key_ = key;
  compare_key_.clear();
  if (compare_combo_) compare_combo_->setCurrentIndex(0);
  for (auto* cell : grid_cells_) cell->setChecked(cell->property("review_key") == qstr(key));
  rebuild_breadcrumbs();
  rebuild_viewer();
  const GridItem* item = find_by_key(filtered_, key);
  if (!item) item = find_by_key(items_, key);
  if (item && !is_pack_root(item->library)) mark_seen_local(*item);
}

}  // namespace rp::dashboard::review
