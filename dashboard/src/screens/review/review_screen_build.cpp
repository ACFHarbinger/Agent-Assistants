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
#include <QHeaderView>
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
#include <QScrollBar>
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
#include <memory>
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
#include "screens/extract/player/flow_layout.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::review {

// ---------------------------------------------------------------------------
// UI construction

void ReviewWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  auto* header = new QVBoxLayout();
  header->setContentsMargins(0, 0, 0, 0);

  error_label_ = new QLabel(this);
  error_label_->setObjectName("reviewError");
  ui::set_label_tone(error_label_, "error");
  ui::set_text_role(error_label_, "section");
  error_label_->setWordWrap(true);
  error_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  error_label_->setVisible(false);
  notice_label_ = new QLabel(this);
  notice_label_->setObjectName("reviewNotice");
  ui::set_label_tone(notice_label_, "info");
  notice_label_->setWordWrap(true);
  notice_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  notice_label_->setVisible(false);
  header->addWidget(error_label_);
  header->addWidget(notice_label_);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  status_strip_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  status_strip_->setMinimumWidth(0);
  header->insertWidget(0, status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { refresh_all(); });

  library_tabs_ = new QWidget(this);
  library_tabs_->setLayout(new QHBoxLayout());
  library_tabs_->layout()->setContentsMargins(0, 0, 0, 0);
  auto* lib_scroll = new QScrollArea(this);
  lib_scroll->setObjectName(QStringLiteral("reviewLibraryScroll"));
  lib_scroll->setFrameShape(QFrame::NoFrame);
  lib_scroll->setWidgetResizable(true);
  lib_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  lib_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  lib_scroll->setWidget(library_tabs_);
  lib_scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  lib_scroll->setMinimumHeight(48);
  lib_scroll->setMaximumHeight(56);
  header->addWidget(lib_scroll);

  type_tabs_ = new QWidget(this);
  type_tabs_->setLayout(new QHBoxLayout());
  type_tabs_->layout()->setContentsMargins(0, 0, 0, 0);
  header->addWidget(type_tabs_);

  auto* filters = new QHBoxLayout();
  filters->setContentsMargins(0, 0, 0, 0);
  auto* toolbar = new QHBoxLayout();
  toolbar->setContentsMargins(0, 0, 0, 0);
  unreviewed_check_ = new QCheckBox(QStringLiteral("Unreviewed only"), this);
  include_sub_check_ = new QCheckBox(QStringLiteral("Include subfolders"), this);
  search_edit_ = new QLineEdit(this);
  search_edit_->setPlaceholderText(QStringLiteral("Filter by filename, variant, or seed…"));
  search_edit_->setClearButtonEnabled(true);
  search_edit_->setMinimumWidth(80);
  search_edit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  count_label_ = new QLabel(this);
  count_label_->setObjectName(QStringLiteral("mutedLabel"));
  count_label_->setWordWrap(true);
  count_label_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
  count_label_->setMinimumWidth(72);
  auto* smaller = new QToolButton(this);
  smaller->setText(QStringLiteral("−"));
  auto* larger = new QToolButton(this);
  larger->setText(QStringLiteral("+"));
  thumb_slider_ = new QSlider(Qt::Horizontal, this);
  thumb_slider_->setRange(kThumbMin, kThumbMax);
  thumb_slider_->setValue(thumb_px_);
  thumb_slider_->setMaximumWidth(160);
  thumb_slider_->setMinimumWidth(72);
  thumb_slider_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  auto* mark_folder = new QPushButton(QStringLiteral("Mark folder read"), this);
  auto* reload = new QPushButton(QStringLiteral("↻ Reload"), this);
  reload->setObjectName("reviewReload");
  reload->setToolTip(QStringLiteral("Reload this review set (F5)"));
  verdict_combo_ = new QComboBox(this);
  verdict_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  verdict_combo_->setMinimumContentsLength(8);
  verdict_combo_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  for (VerdictFilter vf : {VerdictFilter::All, VerdictFilter::Keep, VerdictFilter::Maybe,
                           VerdictFilter::Reject, VerdictFilter::Unrated}) {
    verdict_combo_->addItem(QString::fromStdString(verdict_filter_label(vf)),
                            QString::fromStdString(verdict_filter_id(vf)));
  }
  tag_edit_ = new QLineEdit(this);
  tag_edit_->setPlaceholderText(QStringLiteral("Filter by tag…"));
  tag_edit_->setClearButtonEnabled(true);
  tag_edit_->setMaximumWidth(160);
  tag_edit_->setMinimumWidth(72);
  tag_edit_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  mark_shown_btn_ = new QPushButton(QStringLiteral("Mark shown read"), this);
  filters->addWidget(unreviewed_check_);
  filters->addWidget(verdict_combo_);
  filters->addWidget(tag_edit_);
  filters->addWidget(include_sub_check_);
  filters->addWidget(search_edit_, /*stretch*/ 1);
  toolbar->addWidget(count_label_);
  toolbar->addWidget(smaller);
  toolbar->addWidget(thumb_slider_);
  toolbar->addWidget(larger);
  toolbar->addWidget(mark_folder);
  toolbar->addWidget(mark_shown_btn_);
  toolbar->addWidget(reload);
  header->addLayout(filters);
  header->addLayout(toolbar);
  keyboard_hint_ = new QLabel(qstr(review_keyboard_hint()), this);
  keyboard_hint_->setObjectName(QStringLiteral("mutedLabel"));
  keyboard_hint_->setWordWrap(true);
  keyboard_hint_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  header->addWidget(keyboard_hint_);
  auto* bulk_bar = new QHBoxLayout();
  bulk_bar->setContentsMargins(0, 0, 0, 0);
  bulk_label_ = new QLabel(this);
  bulk_label_->setObjectName(QStringLiteral("reviewBulkLabel"));
  bulk_label_->setWordWrap(true);
  bulk_keep_btn_ = new QPushButton(QStringLiteral("Keep selected"), this);
  bulk_keep_btn_->setObjectName(QStringLiteral("reviewBulkKeep"));
  bulk_maybe_btn_ = new QPushButton(QStringLiteral("Maybe selected"), this);
  bulk_maybe_btn_->setObjectName(QStringLiteral("reviewBulkMaybe"));
  bulk_reject_btn_ = new QPushButton(QStringLiteral("Reject selected"), this);
  bulk_reject_btn_->setObjectName(QStringLiteral("reviewBulkReject"));
  bulk_confirm_btn_ = new QPushButton(QStringLiteral("Confirm bulk"), this);
  bulk_confirm_btn_->setObjectName(QStringLiteral("reviewBulkConfirm"));
  bulk_undo_btn_ = new QPushButton(QStringLiteral("Undo bulk"), this);
  bulk_undo_btn_->setObjectName(QStringLiteral("reviewBulkUndo"));
  bulk_bar->addWidget(bulk_label_, /*stretch*/ 1);
  bulk_bar->addWidget(bulk_keep_btn_);
  bulk_bar->addWidget(bulk_maybe_btn_);
  bulk_bar->addWidget(bulk_reject_btn_);
  bulk_bar->addWidget(bulk_confirm_btn_);
  bulk_bar->addWidget(bulk_undo_btn_);
  header->addLayout(bulk_bar);
  connect(bulk_keep_btn_, &QPushButton::clicked, this, [this] { request_bulk_verdict("keep"); });
  connect(bulk_maybe_btn_, &QPushButton::clicked, this, [this] { request_bulk_verdict("maybe"); });
  connect(bulk_reject_btn_, &QPushButton::clicked, this, [this] { request_bulk_verdict("reject"); });
  connect(bulk_confirm_btn_, &QPushButton::clicked, this, [this] { confirm_bulk_verdict(); });
  connect(bulk_undo_btn_, &QPushButton::clicked, this, [this] { undo_last_bulk(); });
  refresh_bulk_bar();
  update_position_readout();
  root->addLayout(header);
  spaced_label_ = new QLabel(QStringLiteral("Spaced review"), this);
  spaced_label_->setObjectName(QStringLiteral("reviewSpacedLabel"));
  root->addWidget(spaced_label_);
  spaced_table_ = new QTableWidget(0, 5, this);
  spaced_table_->setObjectName(QStringLiteral("reviewSpacedTable"));
  spaced_table_->setHorizontalHeaderLabels({QStringLiteral("Lane"), QStringLiteral("Card"),
                                            QStringLiteral("Due"), QStringLiteral("State"),
                                            QStringLiteral("Reason")});
  spaced_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  for (int col : {0, 2, 3, 4}) {
    spaced_table_->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
  }
  spaced_table_->verticalHeader()->setVisible(false);
  spaced_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  spaced_table_->setMaximumHeight(150);
  spaced_label_->hide();
  spaced_table_->hide();
  root->addWidget(spaced_table_);

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  folder_tree_ = new QTreeWidget(splitter);
  folder_tree_->setHeaderLabel(QStringLiteral("Folders"));
  folder_tree_->setMaximumWidth(360);
  folder_tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  splitter->addWidget(folder_tree_);

  auto* right = new QWidget(splitter);
  auto* right_layout = new QVBoxLayout(right);
  right_layout->setContentsMargins(0, 0, 0, 0);
  grid_scroll_ = new QScrollArea(right);
  auto* grid_host = new QWidget(grid_scroll_);
  grid_scroll_->setObjectName("reviewViewport");
  connect(grid_scroll_->verticalScrollBar(), &QScrollBar::valueChanged, this, &ReviewWidget::render_band);
  grid_scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
  grid_scroll_->setWidget(grid_host);
  grid_scroll_->setWidgetResizable(true);
  right_layout->addWidget(grid_scroll_, /*stretch*/ 1);
  viewer_ = new QWidget(right);
  viewer_title_ = new QLabel(viewer_);
  viewer_title_->setWordWrap(true);
  viewer_title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  auto* viewer_toolbar = new QHBoxLayout();
  auto* prev = new QPushButton(QStringLiteral("← Previous"), viewer_);
  prev->setObjectName("reviewPrevious");
  auto* next = new QPushButton(QStringLiteral("Next →"), viewer_);
  next->setObjectName("reviewNext");
  auto* zoom_out = new QPushButton(QStringLiteral("−"), viewer_);
  auto* zoom_in = new QPushButton(QStringLiteral("+"), viewer_);
  auto* zoom_fit = new QPushButton(QStringLiteral("Fit (0)"), viewer_);
  auto* close = new QPushButton(QStringLiteral("Close (Esc)"), viewer_);
  close->setObjectName("reviewClose");
  viewer_toolbar->addWidget(prev);
  viewer_toolbar->addWidget(next);
  viewer_toolbar->addWidget(zoom_out);
  viewer_toolbar->addWidget(zoom_in);
  viewer_toolbar->addWidget(zoom_fit);
  viewer_toolbar->addStretch(1);
  viewer_toolbar->addWidget(close);
  viewer_image_ = new QLabel(viewer_);
  viewer_image_->setMinimumHeight(280);
  viewer_image_->setAlignment(Qt::AlignCenter);
  viewer_image_->setAutoFillBackground(true);
  {
    QPalette pal = viewer_image_->palette();
    pal.setColor(QPalette::Window, pal.color(QPalette::Base));
    pal.setColor(QPalette::WindowText, pal.color(QPalette::PlaceholderText));
    viewer_image_->setPalette(pal);
  }
  // #224: page 0 = image/model label, page 1 = embedded clips + blind compare.
  viewer_stack_ = new QStackedWidget(viewer_);
  viewer_stack_->addWidget(viewer_image_);
  clip_players_host_ = new QWidget(viewer_);
  auto* clip_page_layout = new QVBoxLayout(clip_players_host_);
  clip_page_layout->setContentsMargins(0, 0, 0, 0);
  auto* compare_bar = new extract::FlowLayout(nullptr, 6, 4);  // wraps when large text needs it
  ui::theme_flow_gaps(clip_players_host_, compare_bar, "space_sm", "space_xs");
  compare_bar->addWidget(new QLabel(QStringLiteral("Compare with"), clip_players_host_));
  compare_combo_ = new QComboBox(clip_players_host_);
  compare_combo_->setObjectName("reviewCompareWith");
  compare_combo_->setMinimumWidth(80);  // or a long clip name makes the page scroll sideways
  compare_bar->addWidget(compare_combo_);
  play_both_btn_ = new QPushButton(QStringLiteral("Play both"), clip_players_host_);
  play_both_btn_->setObjectName("reviewPlayBoth");
  pause_both_btn_ = new QPushButton(QStringLiteral("Pause both"), clip_players_host_);
  pause_both_btn_->setObjectName("reviewPauseBoth");
  step_back_btn_ = new QPushButton(QStringLiteral("Step both back"), clip_players_host_);
  step_back_btn_->setObjectName("reviewStepBothBack");
  step_fwd_btn_ = new QPushButton(QStringLiteral("Step both forward"), clip_players_host_);
  step_fwd_btn_->setObjectName("reviewStepBothForward");
  for (auto* button : {play_both_btn_, pause_both_btn_, step_back_btn_, step_fwd_btn_}) compare_bar->addWidget(button);
  clip_page_layout->addLayout(compare_bar);
  viewer_stack_->addWidget(clip_players_host_);
  model_preview_ = new ModelPreview(viewer_);
  viewer_stack_->addWidget(model_preview_);
  auto* verdict_row = new QHBoxLayout();
  verdict_row->addWidget(new QLabel(QStringLiteral("Verdict note:"), viewer_));
  watched_check_ = new QCheckBox(QStringLiteral("I watched every frame"), viewer_);
  verdict_row->addWidget(watched_check_);
  wrong_check_ = new QCheckBox(QStringLiteral("Wrong for this character"), viewer_);
  wrong_check_->setToolTip(QStringLiteral("Flag a character mismatch independently of image quality."));
  verdict_row->addWidget(wrong_check_);
  verdict_row->addStretch(1);
  note_edit_ = new QPlainTextEdit(viewer_);
  note_edit_->setMaximumHeight(64);
  auto* score_row = new QHBoxLayout();
  score_row->addWidget(new QLabel(QStringLiteral("Score (0–4):"), viewer_));
  for (int n = 0; n <= 4; ++n) {
    auto* button = new QPushButton(QString::number(n), viewer_);
    button->setCheckable(true);
    score_buttons_.push_back(button);
    score_row->addWidget(button);
  }
  score_row->addStretch(1);
  auto* submit_row = new QHBoxLayout();
  auto* keep = new QPushButton(QStringLiteral("Keep"), viewer_);
  keep->setObjectName("reviewKeep");
  auto* maybe = new QPushButton(QStringLiteral("Maybe"), viewer_);
  maybe->setObjectName("reviewMaybe");
  auto* reject = new QPushButton(QStringLiteral("Reject"), viewer_);
  reject->setObjectName("reviewReject");
  submit_row->addWidget(keep);
  submit_row->addWidget(maybe);
  submit_row->addWidget(reject);
  submit_row->addStretch(1);
  last_verdict_label_ = new QLabel(viewer_);
  last_verdict_label_->setObjectName(QStringLiteral("mutedLabel"));
  last_verdict_label_->setWordWrap(true);
  last_verdict_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  record_view_ = new QPlainTextEdit(viewer_);
  record_view_->setReadOnly(true);
  record_view_->setMaximumHeight(180);
  auto* viewer_layout_all = new QVBoxLayout(viewer_);
  auto* title_row = new QHBoxLayout();
  title_row->addWidget(viewer_title_, 1);
  figure_button_ = new QPushButton(QStringLiteral("Open Figure Lab"), viewer_);
  figure_button_->setObjectName(QStringLiteral("reviewFigureLab"));
  figure_button_->setToolTip(QStringLiteral("Find the character linked to this item and compare the locked concept with its model."));
  title_row->addWidget(figure_button_);
  figure_note_ = new QLabel(QStringLiteral("No character link"), viewer_);
  figure_note_->setObjectName(QStringLiteral("reviewFigureNote"));
  figure_note_->setToolTip(QStringLiteral("Figure Lab opens from models in game/art/models/characters/<id>/<maker>/."));
  title_row->addWidget(figure_note_);
  viewer_layout_all->addLayout(title_row);
  connect(figure_button_, &QPushButton::clicked, this, [this] { open_figure_lab(); });
  viewer_layout_all->addLayout(viewer_toolbar);
  viewer_layout_all->addWidget(viewer_stack_);
  viewer_layout_all->addLayout(verdict_row);
  viewer_layout_all->addWidget(note_edit_);
  viewer_layout_all->addLayout(score_row);
  viewer_layout_all->addLayout(submit_row);
  add_notes_rows(viewer_layout_all);
  // #224: overseer metadata editor (images) under the verdict form.
  meta_panel_ = new MetaPanelWidget(&api_, viewer_);
  meta_panel_->setObjectName(QStringLiteral("meta_panel"));
  QObject::connect(meta_panel_, &MetaPanelWidget::status_message, this,
                   [this](const QString& msg) { emit status_message(msg); });
  QObject::connect(meta_panel_, &MetaPanelWidget::saved, this, [this] { refresh_listing(); });
  viewer_layout_all->addWidget(meta_panel_);
  // #224: blind-compare verdict form (web: "Verdict · <compare file>").
  compare_note_edit_ = new QPlainTextEdit(viewer_);
  compare_note_edit_->setMaximumHeight(56);
  compare_note_edit_->setPlaceholderText(QStringLiteral("What you saw on this take"));
  compare_watched_check_ = new QCheckBox(QStringLiteral("I watched every frame of the compare clip"), viewer_);
  auto* compare_submit_row = new QHBoxLayout();
  auto* compare_keep = new QPushButton(QStringLiteral("Keep compare"), viewer_);
  auto* compare_maybe = new QPushButton(QStringLiteral("Maybe compare"), viewer_);
  auto* compare_reject = new QPushButton(QStringLiteral("Reject compare"), viewer_);
  compare_submit_row->addWidget(compare_keep);
  compare_submit_row->addWidget(compare_maybe);
  compare_submit_row->addWidget(compare_reject);
  compare_submit_row->addStretch(1);
  viewer_layout_all->addWidget(compare_watched_check_);
  viewer_layout_all->addWidget(compare_note_edit_);
  viewer_layout_all->addLayout(compare_submit_row);
  compare_watched_check_->setVisible(false);
  compare_note_edit_->setVisible(false);
  viewer_->setVisible(false);
  right_layout->addWidget(viewer_);
  splitter->addWidget(right);
  splitter->setStretchFactor(1, 1);
  root->addWidget(splitter, /*stretch*/ 1);

  connect(unreviewed_check_, &QCheckBox::toggled, this, [this](bool on) {
    unreviewed_only_ = on;
    apply_filter_and_rebuild();
    save_library_state();
  });
  connect(include_sub_check_, &QCheckBox::toggled, this, [this](bool on) {
    include_subfolders_ = on;
    refresh_listing();
  });
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    query_ = stdstr(text);
    apply_filter_and_rebuild();
  });
  connect(verdict_combo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    Q_UNUSED(index);
    verdict_filter_ =
        parse_verdict_filter(verdict_combo_->currentData().toString().toStdString())
            .value_or(VerdictFilter::All);
    apply_filter_and_rebuild();
  });
  tag_debounce_ = new QTimer(this);
  tag_debounce_->setSingleShot(true);
  tag_debounce_->setInterval(200);
  connect(tag_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    Q_UNUSED(text);
    tag_debounce_->start();
  });
  connect(tag_debounce_, &QTimer::timeout, this, [this] {
    reload_meta_index();
    tag_query_ = stdstr(tag_edit_->text());
    apply_filter_and_rebuild();
  });
  connect(mark_shown_btn_, &QPushButton::clicked, this, [this] { mark_shown_read(); });
  connect(thumb_slider_, &QSlider::valueChanged, this, [this](int value) {
    thumb_px_ = clamp_thumb(value);
    rebuild_grid();
    save_library_state();
  });
  connect(smaller, &QToolButton::clicked, this, [this] {
    thumb_px_ = clamp_thumb(static_cast<int>(std::lround(thumb_px_ * 0.8)));
    thumb_slider_->setValue(thumb_px_);
    rebuild_grid();
  });
  connect(larger, &QToolButton::clicked, this, [this] {
    thumb_px_ = clamp_thumb(static_cast<int>(std::lround(thumb_px_ * 1.25)));
    thumb_slider_->setValue(thumb_px_);
    rebuild_grid();
  });
  connect(mark_folder, &QPushButton::clicked, this, &ReviewWidget::on_mark_folder_read);
  connect(reload, &QPushButton::clicked, this, &ReviewWidget::on_reload);
  connect(folder_tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
    if (item->childCount() == 1 && item->child(0)->data(0, Qt::UserRole + 2).toString() ==
                                        QStringLiteral("__loading__")) {
      QString rel = item->data(0, Qt::UserRole).toString();
      item->removeChild(item->child(0));
      // Lazy-load the subfolders of the expanded node.
      auto* placeholder_parent = item;
      const QString base_dir = rel;
      const std::vector<std::string> trees = selected_worktrees();
      std::vector<std::string> urls;
      if (trees.empty()) {
        urls.push_back(is_pack_root(library_) ? gallery_url(stdstr(base_dir), std::nullopt)
                                              : media_list_url(library_, stdstr(base_dir), std::nullopt));
      } else {
        for (const std::string& tree : trees) {
          urls.push_back(is_pack_root(library_) ? gallery_url(stdstr(base_dir), tree)
                                                : media_list_url(library_, stdstr(base_dir), tree));
        }
      }
      auto remaining = std::make_shared<int>(static_cast<int>(urls.size()));
      auto dirs = std::make_shared<std::vector<std::string>>();
      auto apply_dirs = [this, placeholder_parent, dirs]() {
        for (const std::string& name : *dirs) {
          auto* child = new QTreeWidgetItem(placeholder_parent);
          child->setText(0, qstr(name) + QStringLiteral("/"));
          const QString parent_rel = placeholder_parent->data(0, Qt::UserRole).toString();
          child->setData(0, Qt::UserRole,
                         parent_rel.isEmpty() ? qstr(name)
                                              : parent_rel + QStringLiteral("/") + qstr(name));
          child->addChild(new QTreeWidgetItem());
          child->child(0)->setData(0, Qt::UserRole + 2, QStringLiteral("__loading__"));
        }
        placeholder_parent->setExpanded(true);
      };
      for (const std::string& url : urls) {
        get_json(qstr(url),
                 [this, remaining, dirs, apply_dirs](const QString& body) {
                   if (is_pack_root(library_)) {
                     if (auto listing = pack_listing_from_json(stdstr(body))) {
                       for (const std::string& name : listing->dirs) {
                         if (std::find(dirs->begin(), dirs->end(), name) == dirs->end())
                           dirs->push_back(name);
                       }
                     }
                   } else if (auto listing = media_listing_from_json(stdstr(body))) {
                     for (const std::string& name : listing->dirs) {
                       if (std::find(dirs->begin(), dirs->end(), name) == dirs->end())
                         dirs->push_back(name);
                     }
                   }
                   if (--(*remaining) == 0) apply_dirs();
                 },
                 [remaining, apply_dirs](const QString&) {
                   if (--(*remaining) == 0) apply_dirs();
                 });
      }
    }
  });
  connect(folder_tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
    dir_ = stdstr(item->data(0, Qt::UserRole).toString());
    open_key_.clear();
    close_item();
    refresh_listing();
  });
  connect(folder_tree_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
    QTreeWidgetItem* item = folder_tree_->itemAt(pos);
    if (!item || is_pack_root(library_)) return;
    const QString rel = item->data(0, Qt::UserRole).toString();
    QMenu menu(this);
    menu.addAction(QStringLiteral("Mark this folder read"), this, [this, rel] {
      post_mark_dir(stdstr(rel), false, library_);
    });
    menu.addAction(QStringLiteral("Mark folder + subfolders read"), this, [this, rel] {
      post_mark_dir(stdstr(rel), true, library_);
    });
    menu.exec(folder_tree_->viewport()->mapToGlobal(pos));
  });
  connect(prev, &QPushButton::clicked, this, [this] { step_open(-1); });
  connect(next, &QPushButton::clicked, this, [this] { step_open(1); });
  connect(zoom_out, &QPushButton::clicked, this, [this] {
    zoom_ = std::max(0.1, (zoom_.value_or(1.0)) * 0.8);
    rebuild_viewer();
  });
  connect(zoom_in, &QPushButton::clicked, this, [this] {
    zoom_ = std::min(4.0, (zoom_.value_or(1.0)) * 1.25);
    rebuild_viewer();
  });
  connect(zoom_fit, &QPushButton::clicked, this, [this] {
    zoom_.reset();
    rebuild_viewer();
  });
  connect(close, &QPushButton::clicked, this, [this] { close_item(); });
  connect(keep, &QPushButton::clicked, this, [this] { submit_verdict("keep"); });
  connect(maybe, &QPushButton::clicked, this, [this] { submit_verdict("maybe"); });
  connect(reject, &QPushButton::clicked, this, [this] { submit_verdict("reject"); });
  connect(compare_keep, &QPushButton::clicked, this, [this] { submit_compare_verdict("keep"); });
  connect(compare_maybe, &QPushButton::clicked, this, [this] { submit_compare_verdict("maybe"); });
  connect(compare_reject, &QPushButton::clicked, this, [this] { submit_compare_verdict("reject"); });
  // #224 blind compare transport.
  connect(compare_combo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    compare_key_ = index > 0 ? stdstr(compare_combo_->itemData(index).toString()) : "";
    rebuild_viewer();
  });
  connect(play_both_btn_, &QPushButton::clicked, this, [this] {
    sync_group_.set_time(0, primary_clip_ ? primary_clip_->time_s() : 0.0);
    sync_group_.set_time(1, compare_clip_ ? compare_clip_->time_s() : 0.0);
    const std::vector<double> targets = sync_group_.play_both_targets();
#if RP_REVIEW_CLIP_PLAYERS
    if (primary_clip_) primary_clip_->restart_play();
    if (compare_clip_) compare_clip_->restart_play();
#endif
    (void)targets;
  });
  connect(pause_both_btn_, &QPushButton::clicked, this, [this] {
#if RP_REVIEW_CLIP_PLAYERS
    if (primary_clip_) primary_clip_->pause_playback();
    if (compare_clip_) compare_clip_->pause_playback();
#endif
  });
  connect(step_back_btn_, &QPushButton::clicked, this, [this] { sync_group_step(-1); });
  connect(step_fwd_btn_, &QPushButton::clicked, this, [this] { sync_group_step(1); });
  for (size_t i = 0; i < score_buttons_.size(); ++i) {
    connect(score_buttons_[i], &QPushButton::clicked, this, [this, i] {
      const bool was = score_buttons_[i]->isChecked();
      for (auto* button : score_buttons_) button->setChecked(false);
      score_buttons_[i]->setChecked(was);
    });
  }
  watch_keys(this);
}

// ---------------------------------------------------------------------------
// Status helpers

void ReviewWidget::set_error(const QString& msg) {
  error_label_->setText(msg);
  error_label_->setVisible(!msg.isEmpty());
}

}  // namespace rp::dashboard::review
