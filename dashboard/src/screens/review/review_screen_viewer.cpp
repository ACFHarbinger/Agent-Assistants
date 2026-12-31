// Qt 6 Widgets layer for the native dashboard Review screen (#219). See review_screen.hpp.
#include "model_preview.hpp"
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
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QCryptographicHash>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

#include "meta_panel_widget.hpp"

#if defined(RP_REVIEW_WITH_PLAYER) && RP_REVIEW_WITH_PLAYER
#include "clip_player_widget.hpp"
#define RP_REVIEW_CLIP_PLAYERS 1
#else
#define RP_REVIEW_CLIP_PLAYERS 0
#endif

#include "review_screen_detail.hpp"

namespace rp::dashboard::review {
namespace {

struct ViewerImage {
  QImage image;  // at the size shown
  std::string sha256;
  png_graph::Summary graph;
};

ViewerImage decode_viewer_image(const QByteArray& bytes, bool with_graph, double zoom, int fit_width) {
  ViewerImage shown;
  const auto image = QImage::fromData(bytes);
  if (image.isNull()) return shown;
  shown.sha256 = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().toStdString();
  if (with_graph) shown.graph = png_graph::read({bytes.constData(), static_cast<std::size_t>(bytes.size())});
  const int width = zoom > 0 ? static_cast<int>(image.width() * zoom) : fit_width;
  shown.image = image.scaledToWidth(std::max(64, width), Qt::SmoothTransformation);
  return shown;
}

}  // namespace

void ReviewWidget::close_item() {
  const bool was_open = !open_key_.empty();
  open_key_.clear();
  compare_key_.clear();
#if RP_REVIEW_CLIP_PLAYERS
  if (primary_clip_) primary_clip_->pause_playback();
  if (compare_clip_) compare_clip_->pause_playback();
#endif
  if (meta_panel_) meta_panel_->clear();
  if (viewer_) viewer_->setVisible(false);
  update_position_readout();
  if (was_open) rebuild_grid();
}

void ReviewWidget::step_open(int delta) {
  if (filtered_.empty()) return;
  const GridItem* current = find_by_key(filtered_, open_key_);
  size_t index = current ? static_cast<size_t>(current - filtered_.data()) : 0;
  index = (index + delta + filtered_.size()) % filtered_.size();
  open_item(item_key(filtered_[index]));
}

void ReviewWidget::mark_seen_local(const GridItem& item) {
  if (is_reviewed(item, verdicts_) || is_seen(item)) return;
  const std::string key = seen_key_of(item);
  if (marking_seen_.count(key)) return;
  marking_seen_.insert(key);
  seen_local_.insert(key);
  post_seen(item);
  // Clear the New badge locally without a full reload (web seenKeys behavior).
  for (GridItem& row : items_) {
    if (seen_key_of(row) == key) row.seen = true;
  }
  for (GridItem& row : filtered_) {
    if (seen_key_of(row) == key) row.seen = true;
  }
  if (unreviewed_.total > 0) --unreviewed_.total;
  auto it = unreviewed_.by_root.find(library_id(item.library));
  if (it != unreviewed_.by_root.end() && it->second > 0) --it->second;
  rebuild_library_tabs();
  rebuild_type_tabs();
  rebuild_grid();
}

void ReviewWidget::post_seen(const GridItem& item) {
  const std::string rel = item_rel(item, "");
  const std::string seen_key = seen_key_of(item);
  post_json(QStringLiteral("/media/seen"),
            seen_request_json(item.library, rel, item.worktree),
            [this, seen_key](const QString&) {
              marking_seen_.erase(seen_key);
              emit status_message(QStringLiteral("Marked read"));
            });
}

void ReviewWidget::post_mark_dir(const std::string& dir_rel, bool recursive, Library root) {
  set_error(QString());
  set_notice(QString());
  const std::optional<std::string> tree =
      linked_worktrees_.size() == 1 && !is_shared_root(root) ? std::optional(linked_worktrees_[0])
                                                             : std::nullopt;
  post_json(QStringLiteral("/media/seen/dir"), seen_dir_request_json(root, dir_rel, tree, recursive),
            [this, recursive](const QString& body) {
              const MarkDirResult result = mark_dir_result_from_json(stdstr(body));
              set_notice(qstr(format_mark_notice(result, recursive)));
              ++tick_;
              refresh_all();
            });
}

void ReviewWidget::on_mark_folder_read() {
  if (is_pack_root(library_)) return;
  post_mark_dir(dir_, true, library_);
}

void ReviewWidget::toggle_unreviewed_only() {
  if (unreviewed_check_) {
    unreviewed_check_->toggle();
  }
}

void ReviewWidget::rebuild_viewer() {
  model_preview_->clear();
  const auto generation = ++viewer_generation_;
  viewer_job_.cancel();
  displayed_sha256_.clear();
  figure_button_->hide();
  figure_note_->hide();
  figure_character_.clear();
  show_graph(png_graph::read({}));
  const GridItem* item = find_by_key(filtered_, open_key_);
  if (!item) item = find_by_key(items_, open_key_);
  if (!open_key_.empty() && item) {
    viewer_->setVisible(true);
    QString title = qstr(item->name);
    if (item->worktree) title += QStringLiteral(" · ") + qstr(*item->worktree);
    title += QStringLiteral(" · ") + qstr(kind_string(item->kind));
    if (const auto seed = extract_seed(item->name)) title += QStringLiteral(" · seed ") + qstr(*seed);
    viewer_title_->setText(title);
    const std::string url =
        is_pack_root(item->library)
            ? gallery_image_url(item_rel(*item, ""), item->worktree, tick_)
            : media_file_url(item->library, item_rel(*item, ""), item->worktree);
    const Verdict* prior = verdict_of(*item, verdicts_);
    if (item->kind == Kind::Image) {
      viewer_stack_->setCurrentIndex(0);
      viewer_image_->setText(QStringLiteral("Loading image…"));
      if (is_pack_root(item->library)) {
        meta_panel_->clear();
      } else {
        meta_panel_->load(library_id(item->library), item_rel(*item, ""), item->worktree);
      }
      api_.get_bytes(qstr(url), [this, guard = QPointer<ReviewWidget>(this), generation,
                                 pack = is_pack_root(item->library),
                                 expected = prior ? prior->sha256 : std::string{}]
                                (const rp::dashboard::ApiResponse& reply) {
        if (!guard || generation != viewer_generation_) return;
        if (!reply.ok) {
          viewer_image_->setText(QStringLiteral("(could not decode image)"));
          return;
        }
        viewer_job_.start(
            [bytes = reply.raw_body, pack, factor = zoom_.value_or(0.0),  // 0 = fit width
             fit_width = std::min(920, viewer_image_->width() - 12)](const auto&) {
              return decode_viewer_image(bytes, !pack, factor, fit_width);
            },
            [this, pack, expected](const ViewerImage& shown) {
              if (shown.image.isNull()) {
                viewer_image_->setText(QStringLiteral("(could not decode image)"));
                return;
              }
              if (!expected.empty() && expected != shown.sha256) {
                viewer_image_->setText(QStringLiteral("Image changed. Refresh the listing to review it."));
                return;
              }
              displayed_sha256_ = shown.sha256;
              figure_button_->show();
              if (pack) {
                graph_note_->setText(QStringLiteral("Graph not shown: a pack may be judged blind"));
                graph_note_->show();
              } else {
                show_graph(shown.graph);
              }
              viewer_image_->setPixmap(QPixmap::fromImage(shown.image));
            });
      });
    } else if (item->kind == Kind::Video) {
      meta_panel_->clear();
      // Blind-compare dropdown: every other video in the filtered grid.
      // blockSignals: repopulating the combo re-emits currentIndexChanged,
      // whose handler calls rebuild_viewer() again — unguarded that recurses
      // until the stack overflows (crashed the real window on compare pick).
      compare_combo_->blockSignals(true);
      compare_combo_->clear();
      compare_combo_->addItem(QStringLiteral("(none)"), QString());
      for (const GridItem& candidate : compare_candidates(filtered_, open_key_)) {
        QString label = qstr(candidate.name);
        if (candidate.worktree) label += QStringLiteral(" · ") + qstr(*candidate.worktree);
        compare_combo_->addItem(label, qstr(item_key(candidate)));
      }
      const int wanted = compare_key_.empty()
                             ? 0
                             : compare_combo_->findData(qstr(compare_key_));
      compare_combo_->setCurrentIndex(std::max(0, wanted));
      compare_combo_->blockSignals(false);
      rebuild_clip_area();
    } else {
      viewer_stack_->setCurrentWidget(model_preview_);
      meta_panel_->clear();
      model_preview_->open(api_, *item, filtered_);
      figure_character_ = model_character(*item);
      figure_button_->setVisible(!figure_character_.empty());
      figure_note_->setVisible(figure_character_.empty());
    }
    // Verdict form pre-fill, like the web useEffect on openRel.
    note_edit_->blockSignals(true);
    note_edit_->setPlainText(prior ? qstr(prior->note) : QString());
    note_edit_->blockSignals(false);
    watched_check_->setChecked(prior && prior->watched_all);
    wrong_check_->setChecked(prior && prior->wrong_for_character);
    for (auto* button : score_buttons_) button->setChecked(false);
    if (prior && prior->has_score && prior->score >= 0 &&
        prior->score < static_cast<int>(score_buttons_.size()))
      score_buttons_[static_cast<size_t>(prior->score)]->setChecked(true);
    QString last = prior ? QStringLiteral("Last verdict: ") + mark_for(*prior) : QString();
    if (prior && prior->watched_all) last += QStringLiteral(", watched every frame");
    if (prior && prior->wrong_for_character) last += QStringLiteral(", wrong for this character");
    if (prior && prior->has_score) last += QStringLiteral(", score %1/4").arg(prior->score);
    if (prior && !prior->note.empty()) last += QStringLiteral(" — ") + qstr(prior->note);
    last_verdict_label_->setText(last);
    // Take record details.
    if (!is_pack_root(item->library)) {
      get_json(qstr(media_info_url(item->library, item_rel(*item, ""), item->worktree)),
               [this](const QString& body) {
                 long long size = 0;
                 JsonValue record;
                 if (media_info_from_json(stdstr(body), size, record) && !record.is_null()) {
                   record_view_->setPlainText(pretty_json(record));
                   record_view_->setVisible(true);
                   clip_fps_ = frame_rate_from_record(record);
                 } else {
                   record_view_->setVisible(false);
                   clip_fps_ = 16.0;
                 }
#if RP_REVIEW_CLIP_PLAYERS
                 if (primary_clip_) primary_clip_->set_take_fps(clip_fps_);
                 if (compare_clip_) compare_clip_->set_take_fps(clip_fps_);
#endif
               });
    } else {
      record_view_->setVisible(false);
    }
  } else {
    viewer_->setVisible(false);
  }
}

void ReviewWidget::rebuild_clip_area() {
#if RP_REVIEW_CLIP_PLAYERS
  const GridItem* item = find_by_key(filtered_, open_key_);
  if (!item || item->kind != Kind::Video) return;
  viewer_stack_->setCurrentIndex(1);
  const std::string rel = item_rel(*item, "");
  const std::string url = api_.origin() + media_file_url(item->library, rel, item->worktree);
  // libmpv fetches the clip itself, so it gets the same token as every other request.
  const QString authorization = qstr(api_.client()->auth().authorization_header);

  sync_group_.clear();
  if (!primary_clip_) {
    primary_clip_ = new ClipPlayerWidget(clip_players_host_);
    QObject::connect(primary_clip_, &ClipPlayerWidget::watched, this, [this] {
      watched_check_->setChecked(true);  // web onWatched -> watched_all
    });
    qobject_cast<QVBoxLayout*>(clip_players_host_->layout())->addWidget(primary_clip_);
  }
  primary_clip_->set_take_fps(clip_fps_);
  primary_clip_->open(qstr(url), authorization);
  sync_group_.add_player(0.0);

  const std::optional<GridItem> target = compare_target(filtered_, compare_key_);
  const bool compare_active =
      target.has_value() && !is_pack_root(target->library) && item_key(*target) != open_key_;
  if (compare_active) {
    if (!compare_clip_) {
      compare_clip_ = new ClipPlayerWidget(clip_players_host_);
      qobject_cast<QVBoxLayout*>(clip_players_host_->layout())->addWidget(compare_clip_);
    }
    const std::string target_rel = item_rel(*target, "");
    const std::string target_url =
        api_.origin() + media_file_url(target->library, target_rel, target->worktree);
    compare_clip_->set_take_fps(clip_fps_);
    compare_clip_->open(qstr(target_url), authorization);
    compare_clip_->setVisible(true);
    sync_group_.add_player(0.0);
    // Compare verdict pre-fill from the prior verdict, like the web effect.
    const Verdict* prior = verdict_of(*target, verdicts_);
    compare_note_edit_->blockSignals(true);
    compare_note_edit_->setPlainText(prior ? qstr(prior->note) : QString());
    compare_note_edit_->blockSignals(false);
    compare_watched_check_->setChecked(prior && prior->watched_all);
  } else if (compare_clip_) {
    compare_clip_->pause_playback();
    compare_clip_->setVisible(false);
  }
  const bool has_compare = compare_clip_ && compare_clip_->isVisibleTo(clip_players_host_);
  play_both_btn_->setVisible(has_compare);
  pause_both_btn_->setVisible(has_compare);
  step_back_btn_->setVisible(has_compare);
  step_fwd_btn_->setVisible(has_compare);
  compare_note_edit_->setVisible(has_compare);
  compare_watched_check_->setVisible(has_compare);
#else
  viewer_stack_->setCurrentIndex(0);
  viewer_image_->setText(QStringLiteral("Embedded clip playback needs the #217 Extract player target; watch clips in Extract."));
#endif
}

void ReviewWidget::sync_group_step(int delta_frames) {
#if RP_REVIEW_CLIP_PLAYERS
  if (primary_clip_) {
    sync_group_.set_time(0, primary_clip_->time_s());
    sync_group_.set_duration(0, primary_clip_->duration_s());
  }
  if (compare_clip_ && compare_clip_->isVisibleTo(clip_players_host_)) {
    sync_group_.set_time(1, compare_clip_->time_s());
    sync_group_.set_duration(1, compare_clip_->duration_s());
  }
  const std::vector<double> targets = sync_group_.step_both_targets(delta_frames, clip_fps_);
  if (primary_clip_ && targets.size() > 0) primary_clip_->seek_to_s(targets[0]);
  if (compare_clip_ && compare_clip_->isVisibleTo(clip_players_host_) && targets.size() > 1)
    compare_clip_->seek_to_s(targets[1]);
#endif
}

void ReviewWidget::submit_compare_verdict(const std::string& verdict) {
  const std::optional<GridItem> target = compare_target(filtered_, compare_key_);
  if (!target || is_pack_root(target->library)) return;
  const std::string rel = item_rel(*target, "");
  post_json(QStringLiteral("/media/verdict"),
            verdict_request_json(target->library, rel, verdict, stdstr(compare_note_edit_->toPlainText()),
                                 compare_watched_check_->isChecked(), target->worktree, std::nullopt,
                                 std::nullopt, {}, target->revision),
            [this](const QString&) {
              emit status_message(QStringLiteral("Compare verdict saved"));
              set_notice(QStringLiteral("Compare verdict saved."));
              refresh_listing();
            });
}

void ReviewWidget::submit_verdict(const std::string& verdict) {
  const GridItem* item = find_by_key(filtered_, open_key_);
  if (!item || is_pack_root(item->library)) return;
  if (item->kind == Kind::Image && displayed_sha256_.empty()) {
    set_error(QStringLiteral("Load the image before saving a verdict."));
    return;
  }
  std::optional<int> score;
  for (size_t i = 0; i < score_buttons_.size(); ++i) {
    if (score_buttons_[i]->isChecked()) score = static_cast<int>(i);
  }
  const std::string rel = item_rel(*item, "");
  post_json(QStringLiteral("/media/verdict"),
            verdict_request_json(item->library, rel, verdict, stdstr(note_edit_->toPlainText()),
                                 watched_check_->isChecked(), item->worktree, score,
                                 wrong_check_->isChecked(), displayed_sha256_, item->revision),
            [this](const QString&) {
              emit status_message(QStringLiteral("Verdict saved"));
              set_notice(QStringLiteral("Verdict saved."));
              refresh_listing();  // picks up reviewed flags + latest verdicts
            });
}

QString ReviewWidget::position_text() const {
  return count_label_ ? count_label_->text() : QString();
}

QString ReviewWidget::keyboard_hint_text() const {
  return keyboard_hint_ ? keyboard_hint_->text() : QString();
}

void ReviewWidget::update_position_readout() {
  if (!count_label_) return;
  const int total = static_cast<int>(filtered_.size());
  const int index = review_selection_index(filtered_, open_key_);
  QString text = qstr(format_review_position(index, total));
  if (listing_truncated_) text += QStringLiteral(" · list truncated");
  count_label_->setText(text);
  QString tip = dir_.empty() ? QStringLiteral("/root") : qstr("/" + dir_);
  tip += QStringLiteral("\nPosition in this review set");
  if (listing_truncated_) tip += QStringLiteral("\nListing truncated");
  count_label_->setToolTip(tip);
}

void ReviewWidget::show_grid_items(std::vector<GridItem> items) {
  ++listing_generation_;
  listing_truncated_ = false;
  items_ = std::move(items);
  open_key_.clear();
  compare_key_.clear();
  selected_keys_.clear();
  selection_anchor_.clear();
  pinned_ = {};
  pending_bulk_verdict_.clear();
  bulk_preview_ready_ = false;
  bulk_results_.clear();
  undo_results_.clear();
  if (meta_panel_) meta_panel_->clear();
  if (viewer_) viewer_->setVisible(false);
  apply_filter_and_rebuild();
}

void ReviewWidget::open_filtered_index(int index_1based) {
  if (index_1based < 1 || index_1based > static_cast<int>(filtered_.size())) return;
  open_item(item_key(filtered_[static_cast<std::size_t>(index_1based - 1)]));
}

QSize ReviewWidget::minimumSizeHint() const {
  QSize hint = QWidget::minimumSizeHint();
  constexpr int kMaxWidth = 1040;
  if (hint.width() > kMaxWidth) hint.setWidth(kMaxWidth);
  return hint;
}

void ReviewWidget::watch_keys(QWidget* root) {
  if (!root) return;
  root->installEventFilter(this);
  const auto kids = root->children();
  for (QObject* child : kids) {
    if (auto* widget = qobject_cast<QWidget*>(child)) watch_keys(widget);
  }
}

bool ReviewWidget::defer_escape(QWidget* target) {
  if (QApplication::activePopupWidget() != nullptr) return false;
  QWidget* field = nullptr;
  if (escape_leaves(target)) field = target;
  else if (escape_leaves(focusWidget())) field = focusWidget();
  if (!field || field == this) return false;
  field->clearFocus();
  return true;
}

bool ReviewWidget::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::Resize && grid_scroll_ && watched == grid_scroll_->viewport())
    QTimer::singleShot(0, this, &ReviewWidget::render_band);
  if (event->type() == QEvent::ChildAdded) {
    auto* child_event = static_cast<QChildEvent*>(event);
    if (auto* child = qobject_cast<QWidget*>(child_event->child())) watch_keys(child);
    return false;
  }
  if (event->type() != QEvent::KeyPress) return false;
  auto* widget = qobject_cast<QWidget*>(watched);
  if (!widget || (widget != this && !isAncestorOf(widget))) return false;
  auto* key_event = static_cast<QKeyEvent*>(event);
  if (key_event->key() == Qt::Key_F5 && key_event->modifiers() == Qt::NoModifier) {
    if (!key_event->isAutoRepeat()) on_reload();
    return true;
  }
  if (key_event->key() == Qt::Key_Escape && key_event->modifiers() == Qt::NoModifier) {
    if (key_event->isAutoRepeat()) return true;
    if (defer_escape(widget)) return true;
  }
  return false;
}

}  // namespace rp::dashboard::review
