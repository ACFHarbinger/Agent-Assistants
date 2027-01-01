// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
#include "review_screen.hpp"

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
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTableWidget>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>

#include "meta_panel_widget.hpp"

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
#include "clip_player_widget.hpp"
#define RP_REVIEW_CLIP_PLAYERS 1
#else
#define RP_REVIEW_CLIP_PLAYERS 0
#endif

#include "review_screen_detail.hpp"

namespace rp::dashboard::review {

void ReviewWidget::set_notice(const QString& msg) {
  notice_label_->setText(msg);
  notice_label_->setVisible(!msg.isEmpty());
}

// ---------------------------------------------------------------------------
// Network helpers (loopback control server)

void ReviewWidget::get_json(const QString& path, std::function<void(const QString&)> on_ok,
                            std::function<void(const QString&)> on_fail) {
  // Snapshot the base: the Server screen can retarget the client while a request is in
  // flight, and a stale reply must never paint the shared status strip.
  const QString req_base = QString::fromStdString(api_.origin());
  api_.get(path, [this, path, req_base, on_ok = std::move(on_ok), on_fail = std::move(on_fail)](
                     const rp::dashboard::ApiResponse& reply) {
    if (reply.ok) {
      on_ok(QString::fromUtf8(reply.raw_body));
      return;
    }
    const QString err = reply.transport_error;
    // A missing folder (404) is skippable per-tree; anything else — above all
    // connection-level failures — must paint the shared status strip (#252),
    // unless a newer base URL already superseded this request.
    if (reply.status != 404 && req_base == QString::fromStdString(api_.origin())) {
      in_flight_ = 0;
      status_strip_->set_error(QStringLiteral("GET %1 failed: %2").arg(req_base + path, err));
    }
    if (on_fail) {
      on_fail(err);
    } else {
      set_error(QStringLiteral("GET %1 failed: %2").arg(req_base + path, err));
    }
  });
}

void ReviewWidget::post_json(const QString& path, const std::string& body,
                             std::function<void(const QString&)> on_ok,
                             std::function<void(const QString&)> on_fail) {
  api_.post(path, QByteArray::fromStdString(body),
            [this, on_ok = std::move(on_ok),
             on_fail = std::move(on_fail)](const rp::dashboard::ApiResponse& reply) {
              if (reply.ok) {
                if (on_ok) on_ok(QString::fromUtf8(reply.raw_body));
              } else {
                set_error(QStringLiteral("POST failed: %1").arg(reply.transport_error));
                if (on_fail) on_fail(reply.transport_error);
              }
            });
}

// ---------------------------------------------------------------------------
// Refresh orchestration

void ReviewWidget::on_reload() {
  ++tick_;
  refresh_all();
}

std::vector<std::string> ReviewWidget::selected_worktrees() const {
  if (is_shared_root(library_) || linked_worktrees_.empty()) return {};
  return linked_worktrees_;
}

void ReviewWidget::refresh_all() {
  const std::vector<std::string> trees = selected_worktrees();
  if (trees.empty()) {
    get_json(qstr(media_unreviewed_url(std::nullopt)), [this](const QString& body) {
      unreviewed_ = unreviewed_from_json(stdstr(body));
      rebuild_library_tabs();
      rebuild_type_tabs();
    });
  } else {
    auto remaining = std::make_shared<int>(static_cast<int>(trees.size()));
    auto merged = std::make_shared<UnreviewedCount>();
    for (const std::string& tree : trees) {
      get_json(qstr(media_unreviewed_url(tree)),
               [this, remaining, merged](const QString& body) {
                 const UnreviewedCount part = unreviewed_from_json(stdstr(body));
                 merged->total += part.total;
                 for (const auto& [root, count] : part.by_root) merged->by_root[root] += count;
                 if (--(*remaining) == 0) {
                   unreviewed_ = *merged;
                   rebuild_library_tabs();
                   rebuild_type_tabs();
                 }
               },
               [this, remaining, merged](const QString&) {
                 if (--(*remaining) == 0) {
                   unreviewed_ = *merged;
                   rebuild_library_tabs();
                   rebuild_type_tabs();
                 }
               });
    }
  }
  get_json(QStringLiteral("/media"), [this](const QString& body) {
    roots_ = roots_from_json(stdstr(body));
    rebuild_library_tabs();
  });
  refresh_listing();
  load_spaced_queue();
}

void ReviewWidget::show_spaced_queue(const SpacedQueue& queue) {
  spaced_label_->setVisible(!queue.items.empty());
  spaced_table_->setVisible(!queue.items.empty());
  if (queue.items.empty()) return;
  spaced_label_->setText(QStringLiteral("Spaced review · %1 cards · %2 overdue")
                             .arg(queue.items.size())
                             .arg(queue.strict ? queue.strict->overdue : 0));
  spaced_table_->setRowCount(static_cast<int>(queue.items.size()));
  for (size_t i = 0; i < queue.items.size(); ++i) {
    const auto& item = queue.items[i];
    const int row = static_cast<int>(i);
    spaced_table_->setItem(row, 0, new QTableWidgetItem(qstr(spaced_lane_label(item.lane))));
    const std::string title = !item.front.empty() ? item.front
                                                  : (!item.title.empty() ? item.title : item.target_title);
    auto* card = new QTableWidgetItem(qstr(title));
    card->setData(Qt::UserRole, qstr(item.id));
    card->setToolTip(qstr(item.back));
    spaced_table_->setItem(row, 1, card);
    const auto due = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(item.due));
    spaced_table_->setItem(row, 2, new QTableWidgetItem(due.toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
    spaced_table_->setItem(row, 3, new QTableWidgetItem(qstr(item.card_state.empty() ? "-" : item.card_state)));
    spaced_table_->setItem(row, 4, new QTableWidgetItem(qstr(item.reason.empty() ? "-" : item.reason)));
  }
}

void ReviewWidget::load_spaced_queue() {
  const double now = static_cast<double>(QDateTime::currentSecsSinceEpoch());
  api_.get(qstr(spaced_queue_path(now, "", "")), [this](const rp::dashboard::ApiResponse& reply) {
    if (!reply.ok) {
      spaced_label_->show();
      spaced_table_->hide();
      spaced_label_->setText(QStringLiteral("Spaced review · unavailable"));
      return;
    }
    SpacedQueue queue;
    std::string error;
    if (!parse_spaced_queue(stdstr(QString::fromUtf8(reply.raw_body)), queue, &error)) {
      spaced_label_->show();
      spaced_table_->hide();
      spaced_label_->setText(qstr("Spaced review · " + error));
      return;
    }
    show_spaced_queue(queue);
  });
}

void ReviewWidget::refresh_listing() {
  set_error(QString());
  set_notice(QString());
  status_strip_->set_loading(QStringLiteral("Loading the library…"));
  // Generation guard: listings are fetched async; a stale response (from a
  // previous library/folder switch) must never overwrite newer state. Seen in
  // the real window: switching Packs -> Stills while the packs listing was
  // still in flight left the packs grid/tree on screen.
  const int generation = ++listing_generation_;
  const std::vector<std::string> trees = selected_worktrees();
  // A task link that names items but no folder lists each item's own folder, so items
  // spread across folders (boss-1/a.jpg, elite-3/b.jpg) all show up highlighted.
  std::vector<std::string> list_dirs{dir_};
  if (library_ != Library::Packs && dir_.empty() && !linked_.empty()) {
    list_dirs.clear();
    for (const LinkedPath& row : linked_) {
      if (row.library != library_) continue;
      if (std::find(list_dirs.begin(), list_dirs.end(), row.dir) == list_dirs.end())
        list_dirs.push_back(row.dir);
    }
    if (list_dirs.empty()) list_dirs.push_back(dir_);
  }
  std::vector<std::string> list_urls;
  std::vector<std::string> url_dirs;  // folder each listing URL covers
  if (library_ == Library::Packs) {
    if (trees.empty()) {
      list_urls.push_back(gallery_url(dir_, std::nullopt));
      url_dirs.push_back(dir_);
    } else {
      for (const std::string& tree : trees) {
        list_urls.push_back(gallery_url(dir_, tree));
        url_dirs.push_back(dir_);
      }
    }
  } else {
    for (const std::string& d : list_dirs) {
      if (trees.empty()) {
        list_urls.push_back(media_list_url(library_, d, std::nullopt));
        url_dirs.push_back(d);
      } else {
        for (const std::string& tree : trees) {
          list_urls.push_back(media_list_url(library_, d, tree));
          url_dirs.push_back(d);
        }
      }
    }
  }
  const bool multi_dir = list_dirs.size() > 1;

  auto consume = [this, generation, trees, url_dirs, multi_dir](const std::vector<std::string>& bodies) {
    if (generation != listing_generation_) return;  // superseded by a newer refresh
    listing_applied_at_ = QDateTime::currentMSecsSinceEpoch();
    std::vector<GridItem> rows;
    std::vector<std::string> dirs;
    bool truncated = false;
    if (library_ == Library::Packs) {
      PackListing merged;
      for (const std::string& body : bodies) {
        if (auto listing = pack_listing_from_json(body)) {
          for (const std::string& d : listing->dirs)
            if (std::find(dirs.begin(), dirs.end(), d) == dirs.end()) dirs.push_back(d);
          merged.images.insert(merged.images.end(), listing->images.begin(), listing->images.end());
          truncated = truncated || listing->truncated;
        }
      }
      for (const PackImage& image : merged.images) {
        GridItem item;
        item.library = library_;
        item.name = image.name;
        item.kind = Kind::Image;
        item.worktree = image.worktree;
        item.reviewed = true;  // packs are read-only and count as reviewed
        item.rel = dir_.empty() ? image.name : dir_ + "/" + image.name;
        rows.push_back(std::move(item));
      }
    } else {
      std::vector<MediaListing> listings;
      std::vector<std::string> listing_dirs;
      for (size_t i = 0; i < bodies.size(); ++i) {
        if (auto listing = media_listing_from_json(bodies[i])) {
          listings.push_back(*listing);
          listing_dirs.push_back(i < url_dirs.size() ? url_dirs[i] : dir_);
        }
      }
      if (multi_dir) {
        // Several folders: keep each file's own folder in its rel; no subfolder tree.
        for (size_t li = 0; li < listings.size(); ++li) {
          truncated = truncated || listings[li].truncated;
          const std::string& d = listing_dirs[li];
          for (const MediaFile& file : listings[li].files) {
            GridItem item;
            item.library = library_;
            item.name = file.name;
            item.kind = file.kind;
            item.worktree = file.worktree;
            item.size = file.size;
            item.mtime = file.mtime;
            item.revision = file.revision;
            item.has_record = file.has_record;
            item.reviewed = file.reviewed;
            item.seen = file.seen;
            item.rel = d.empty() ? file.name : d + "/" + file.name;
            rows.push_back(std::move(item));
          }
        }
        listings.clear();
      }
      MediaListing merged = listings.empty()        ? MediaListing{}
                            : listings.size() == 1 ? listings[0]
                                                   : merge_listings(listings);
      if (!multi_dir) {
        dirs = merged.dirs;
        truncated = merged.truncated;
      }
      for (const MediaFile& file : merged.files) {
        GridItem item;
        item.library = library_;
        item.name = file.name;
        item.kind = file.kind;
        item.worktree = file.worktree;
        item.size = file.size;
        item.mtime = file.mtime;
        item.revision = file.revision;
        item.has_record = file.has_record;
        item.reviewed = file.reviewed;
        item.seen = file.seen;
        item.rel = dir_.empty() ? file.name : dir_ + "/" + file.name;
        rows.push_back(std::move(item));
      }
    }
    // Apply the client-side opened set so "New" clears like the web seenKeys.
    for (GridItem& item : rows) {
      if (seen_local_.count(seen_key_of(item))) item.seen = true;
    }
    listing_truncated_ = truncated;
    items_ = std::move(rows);
    apply_filter_and_rebuild();
    rebuild_folder_tree_with(dirs);
    // #240: "Include subfolders" expands the folder BFS-style (web parity:
    // <= 4 levels, <= 500 files), which is also the large-library view.
    if (!is_pack_root(library_) && !multi_dir &&
        should_auto_expand(include_subfolders_, rows.size(), dirs.size())) {
      std::vector<std::string> subs;
      for (const std::string& name : dirs) subs.push_back(join_dir(dir_, name));
      expand_subfolders_bfs(subs, generation);
    }
  };

  // Fetch every URL in parallel, then consume in order.
  in_flight_ += static_cast<int>(list_urls.size());
  auto bodies = std::make_shared<std::vector<std::string>>(list_urls.size());
  auto remaining = std::make_shared<int>(static_cast<int>(list_urls.size()));
  for (size_t i = 0; i < list_urls.size(); ++i) {
    get_json(qstr(list_urls[i]),
             [this, i, bodies, remaining, consume](const QString& body) {
               if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
               (*bodies)[i] = stdstr(body);
               if (--(*remaining) == 0) consume(*bodies);
             },
             [this, remaining, consume, bodies](const QString&) {
               if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
               // A tree missing the folder is skipped (server parity); an empty
               // body just parses to nothing.
               if (--(*remaining) == 0) consume(*bodies);
             });
  }

  // Verdicts + meta badges for the current folder.
  std::vector<std::string> verdict_urls;
  std::vector<std::string> meta_urls;
  if (library_ != Library::Packs) {
    for (const std::string& d : list_dirs) {
      if (trees.empty()) {
        verdict_urls.push_back(media_verdicts_url(library_, d, std::nullopt));
        meta_urls.push_back(media_meta_list_url(library_, d, std::nullopt));
      } else {
        for (const std::string& tree : trees) {
          verdict_urls.push_back(media_verdicts_url(library_, d, tree));
          meta_urls.push_back(media_meta_list_url(library_, d, tree));
        }
      }
    }
  }
  if (!verdict_urls.empty()) {
    in_flight_ += static_cast<int>(verdict_urls.size());
    auto vbodies = std::make_shared<std::vector<std::string>>(verdict_urls.size());
    auto vremaining = std::make_shared<int>(static_cast<int>(verdict_urls.size()));
    for (size_t i = 0; i < verdict_urls.size(); ++i) {
      get_json(qstr(verdict_urls[i]),
               [this, i, vbodies, vremaining, generation](const QString& body) {
                 if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
                 (*vbodies)[i] = stdstr(body);
                 if (--(*vremaining) == 0 && generation == listing_generation_) {
                   VerdictIndex merged;
                   for (const std::string& vb : *vbodies) {
                     JsonValue payload;
                     if (!json_parse(vb, payload)) continue;
                     VerdictIndex part = index_verdicts(payload);
                     merged.insert(part.begin(), part.end());
                   }
                   verdicts_ = std::move(merged);
                   apply_filter_and_rebuild();
                 }
               });
    }
    in_flight_ += static_cast<int>(meta_urls.size());
    auto mbodies = std::make_shared<std::vector<JsonValue>>(meta_urls.size());
    auto mremaining = std::make_shared<int>(static_cast<int>(meta_urls.size()));
    for (size_t i = 0; i < meta_urls.size(); ++i) {
      get_json(qstr(meta_urls[i]),
               [this, i, mbodies, mremaining, generation](const QString& body) {
                 if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
                 JsonValue payload;
                 json_parse(stdstr(body), payload);
                 (*mbodies)[i] = std::move(payload);
                 if (--(*mremaining) == 0 && generation == listing_generation_) {
                   std::map<std::string, MetaBadge> merged;
                   for (const JsonValue& payload : *mbodies) {
                     auto part = index_meta_badges(payload);
                     merged.insert(part.begin(), part.end());
                   }
                   badges_ = std::move(merged);
                 }
               });
    }
  } else {
    verdicts_.clear();
    badges_.clear();
  }
}

void ReviewWidget::expand_subfolders_bfs(std::vector<std::string> top_subs, int generation) {
  // Breadth-first expansion of subfolder listings (web policy: <= 4 levels,
  // <= 500 files). All state lives in shared pointers: the fetch callbacks
  // outlive this function. Each wave issues its fetches in parallel; deeper
  // subfolders queue for the next wave.
  struct Pending {
    std::string rel;
    int depth = 1;
  };
  auto queue = std::make_shared<std::vector<Pending>>();
  for (std::string& rel : top_subs) queue->push_back({std::move(rel), 1});
  auto collected = std::make_shared<std::vector<MediaFile>>();
  auto wave_remaining = std::make_shared<int>(0);
  auto run_wave = std::make_shared<std::function<void()>>();
  *run_wave = [this, generation, queue, collected, wave_remaining, run_wave]() {
    if (queue->empty()) {
      // Merge the prefixed files into the current listing.
      if (generation != listing_generation_) return;
      for (const MediaFile& file : *collected) {
        GridItem item;
        item.library = library_;
        item.name = file.name;
        item.kind = file.kind;
        item.worktree = file.worktree;
        item.size = file.size;
        item.mtime = file.mtime;
        item.revision = file.revision;
        item.has_record = file.has_record;
        item.reviewed = file.reviewed;
        item.seen = file.seen;
        item.rel = item.name;  // already prefixed by prefix_subfolder_files
        if (seen_local_.count(seen_key_of(item))) item.seen = true;
        items_.push_back(std::move(item));
      }
      apply_filter_and_rebuild();
      return;
    }
    std::vector<Pending> batch;
    batch.swap(*queue);
    const std::vector<std::string> trees = selected_worktrees();
    const int per_folder = trees.empty() ? 1 : static_cast<int>(trees.size());
    *wave_remaining = static_cast<int>(batch.size()) * per_folder;
    for (const Pending& pending : batch) {
      std::vector<std::optional<std::string>> worktrees;
      if (trees.empty()) {
        worktrees.push_back(std::nullopt);
      } else {
        for (const std::string& tree : trees) worktrees.push_back(tree);
      }
      for (const std::optional<std::string>& tree : worktrees) {
        get_json(qstr(media_list_url(library_, pending.rel, tree)),
                 [this, generation, pending, collected, wave_remaining, queue,
                  run_wave](const QString& body) {
                   if (generation == listing_generation_) {
                     if (auto listing = media_listing_from_json(stdstr(body))) {
                       std::vector<MediaFile> prefixed =
                           prefix_subfolder_files(listing->files, pending.rel);
                       for (MediaFile& file : prefixed) collected->push_back(std::move(file));
                       if (listing->truncated) listing_truncated_ = true;
                       if (expansion_cap_reached(collected->size())) {
                         listing_truncated_ = true;
                       } else if (pending.depth < kExpandMaxDepth) {
                         for (const std::string& sub : listing->dirs) {
                           queue->push_back({join_dir(pending.rel, sub), pending.depth + 1});
                         }
                       }
                     }
                   }
                   if (--(*wave_remaining) == 0) (*run_wave)();
                 },
                 [wave_remaining, run_wave](const QString&) {
                   if (--(*wave_remaining) == 0) (*run_wave)();
                 });
      }
    }
  };
  (*run_wave)();
}

ReviewWidget::ThumbPerf ReviewWidget::last_thumb_perf() const {
  ThumbPerf perf;
  perf.thumbs_ready = thumbs_ready_count_;
  perf.thumbs_total = thumbs_total_count_;
  if (listing_applied_at_ > 0 && first_thumb_ready_at_ > 0) {
    perf.listing_to_first_thumb_ms = first_thumb_ready_at_ - listing_applied_at_;
  }
  if (listing_applied_at_ > 0 && all_thumbs_ready_at_ > 0) {
    perf.listing_to_all_thumbs_ms = all_thumbs_ready_at_ - listing_applied_at_;
  }
  return perf;
}

void ReviewWidget::on_thumb_ready(const QString& key, const QImage& image) {
  auto it = thumb_cells_.find(key);
  if (it == thumb_cells_.end()) return;  // stale delivery from a superseded rebuild
  thumbs_ready_count_ += 1;
  if (first_thumb_ready_at_ == 0) first_thumb_ready_at_ = QDateTime::currentMSecsSinceEpoch();
  if (!image.isNull()) {
    const QIcon icon(QPixmap::fromImage(image));
    QList<QPointer<QToolButton>>& cells = it.value();
    for (auto cell_it = cells.begin(); cell_it != cells.end();) {
      if (QToolButton* cell = cell_it->data()) {
        cell->setIcon(icon);
        ++cell_it;
      } else {
        cell_it = cells.erase(cell_it);
      }
    }
  }
  if (thumbs_ready_count_ >= thumbs_total_count_) {
    all_thumbs_ready_at_ = QDateTime::currentMSecsSinceEpoch();
  }
}

void ReviewWidget::set_data_root(const QString& dir) {
  data_root_ = dir;
  thumbs_->set_disk_cache_dir(dir.isEmpty() ? QString() : dir + QStringLiteral("/dashboard/thumbs"));
  meta_file_ = dir.isEmpty() ? QString() : dir + QStringLiteral("/media/meta.jsonl");
  meta_file_mtime_ = -1;
}

}  // namespace rp::dashboard::review
