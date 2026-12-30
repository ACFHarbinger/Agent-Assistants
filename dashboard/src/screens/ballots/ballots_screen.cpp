#include "ballots_screen.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>
#include <QTextEdit>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "ui/frame/screen_status_strip.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::ballots {

namespace {

bool text_input_focused() {
  QWidget* focus = QApplication::focusWidget();
  return qobject_cast<QLineEdit*>(focus) != nullptr ||
         qobject_cast<QPlainTextEdit*>(focus) != nullptr ||
         qobject_cast<QTextEdit*>(focus) != nullptr;
}

QString format_category_label(const std::string& raw) {
  if (raw == "design_question") return QStringLiteral("Design Question");
  if (raw == "review") return QStringLiteral("Review");
  if (raw == "plan") return QStringLiteral("Plan");
  if (raw.empty()) return QStringLiteral("Design Prompt");
  QString out = QString::fromStdString(raw);
  out.replace('_', ' ');
  return out;
}

QLabel* make_key_hint(const QString& key, const QString& desc, QWidget* parent) {
  auto* box = new QLabel(QString("%1  %2").arg(key, desc), parent);
  ui::set_caption(box, "muted");
  return box;
}

}  // namespace

BallotHubWidget::BallotHubWidget(QWidget* parent) : QWidget(parent) {
  setObjectName("ballotHubWidget");
  setFocusPolicy(Qt::ClickFocus);
  build_ui();
  bind_shortcuts();
  apply_ballot_list({});
}

void BallotHubWidget::set_api(ApiClient* api) { api_ = api; }

void BallotHubWidget::set_navigator(std::function<void(const NavigationRequest&)> nav) {
  navigate_ = std::move(nav);
}

void BallotHubWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_md", {"space_md"});

  status_strip_ = new common::ScreenStatusStrip(this);
  connect(status_strip_, &common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload_ballots(); });
  root->addWidget(status_strip_);

  // Header & cross-screen Review Hub navigation strip
  auto* header = new QHBoxLayout;
  ui::theme_gaps(this, header, "space_sm");
  auto* heading = new QLabel(tr("Ballot & Review Hub"), this);
  heading->setObjectName("ballotHubTitle");
  ui::set_text_role(heading, "title");
  header->addWidget(heading);
  header->addStretch(1);

  const std::pair<const char*, const char*> sibling_links[] = {
      {"review", "Review"},
      {"blind", "Blind"},
      {"caption_review", "Captions"},
      {"stitch", "Stitch"},
  };
  for (const auto& [screen_id, label] : sibling_links) {
    auto* btn = new QPushButton(tr(label), this);
    btn->setObjectName(QString("ballotJump_%1").arg(screen_id));
    btn->setToolTip(tr("Switch to %1").arg(label));
    const std::string target = screen_id;
    connect(btn, &QPushButton::clicked, this, [this, target] {
      if (navigate_) navigate_(NavigationRequest{target, {}});
    });
    header->addWidget(btn);
  }
  root->addLayout(header);

  auto* subtitle = new QLabel(
      tr("Card Bake-Offs (#468-#470) · Identity Pilot (#477) · Same-Character Trial (#521) · Tag Proposals (#516) · Answer-First Gate (#642)"),
      this);
  subtitle->setWordWrap(true);
  subtitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  ui::set_caption(subtitle, "muted");
  root->addWidget(subtitle);

  // Filter / reviewer / action toolbar
  auto* toolbar = new QHBoxLayout;
  ui::theme_gaps(this, toolbar, "space_sm");

  family_filter_ = new QComboBox(this);
  family_filter_->setObjectName("ballotFamilyFilter");
  family_filter_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  family_filter_->setMinimumContentsLength(14);
  family_filter_->addItem(tr("All Families"), "all");
  family_filter_->addItem(tr("Card Bake-Offs (#468-#470)"), "card_bakeoff");
  family_filter_->addItem(tr("Identity Pilot (#477)"), "identity_pilot");
  family_filter_->addItem(tr("Same-Char Trial (#521)"), "same_char_trial");
  family_filter_->addItem(tr("Tag Proposals (#516)"), "tag_proposals");
  family_filter_->addItem(tr("Answer-First Gate (#642)"), "answer_first");
  connect(family_filter_, &QComboBox::currentIndexChanged, this, [this] { rebuild_ballot_list(); });
  toolbar->addWidget(family_filter_);

  search_edit_ = new QLineEdit(this);
  search_edit_->setObjectName("ballotSearch");
  search_edit_->setPlaceholderText(tr("Filter ballots…"));
  search_edit_->setMinimumWidth(100);
  connect(search_edit_, &QLineEdit::textChanged, this, [this] { rebuild_ballot_list(); });
  toolbar->addWidget(search_edit_, 1);

  toolbar->addWidget(new QLabel(tr("Reviewer"), this));
  reviewer_edit_ = new QLineEdit(this);
  reviewer_edit_->setObjectName("ballotReviewer");
  reviewer_edit_->setPlaceholderText(tr("overseer"));
  reviewer_edit_->setMinimumWidth(80);
  reviewer_edit_->setMaximumWidth(120);
  toolbar->addWidget(reviewer_edit_);

  reload_btn_ = new QPushButton(tr("Refresh"), this);
  reload_btn_->setObjectName("ballotReload");
  connect(reload_btn_, &QPushButton::clicked, this, [this] { reload_ballots(); });
  toolbar->addWidget(reload_btn_);

  export_btn_ = new QPushButton(tr("Export"), this);
  export_btn_->setObjectName("ballotExport");
  export_btn_->setToolTip(tr("Write deduplicated replay JSON for pipeline scoring (Ctrl+E)"));
  export_btn_->setEnabled(false);
  connect(export_btn_, &QPushButton::clicked, this, [this] { export_current_ballot(); });
  toolbar->addWidget(export_btn_);
  root->addLayout(toolbar);

  // Main splitter: left ballot list, right active review workspace
  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setChildrenCollapsible(false);

  ballot_list_ = new QListWidget(splitter);
  ballot_list_->setObjectName("ballotList");
  ballot_list_->setMinimumWidth(200);
  ballot_list_->setMaximumWidth(280);
  connect(ballot_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row >= 0 && row < static_cast<int>(visible_ballots_.size())) {
      load_ballot(visible_ballots_[static_cast<size_t>(row)].slug);
    }
  });
  splitter->addWidget(ballot_list_);

  auto* right = new QWidget(splitter);
  auto* right_layout = new QVBoxLayout(right);
  ui::theme_gaps(this, right_layout, "space_md", {"0"});

  empty_label_ = new QLabel(
      tr("No local ballots found under $ROGUE_PLAY_DATA/ballots/sources/ or agent-scratch/.\n"
         "Place card *.key.json, identity_pilot.json, same_char_trial.json, ca-tags.json, or answer_first.json manifests there and click Refresh."),
      right);
  empty_label_->setObjectName("ballotEmptyState");
  empty_label_->setWordWrap(true);
  empty_label_->setAlignment(Qt::AlignCenter);
  ui::set_boxed_tone(empty_label_, "muted");
  right_layout->addWidget(empty_label_);

  workspace_ = new QWidget(right);
  workspace_->setObjectName("ballotWorkspace");
  auto* ws = new QVBoxLayout(workspace_);
  ui::theme_gaps(this, ws, "space_md", {"0"});

  auto* title_row = new QHBoxLayout;
  ui::theme_gaps(this, title_row, "space_sm");
  title_label_ = new QLabel(workspace_);
  title_label_->setObjectName("ballotDetailTitle");
  ui::set_text_role(title_label_, "section");
  title_row->addWidget(title_label_, 1);

  issue_chip_ = new QLabel(workspace_);
  issue_chip_->setObjectName("ballotIssueChip");
  ui::set_chip_tone(issue_chip_, "info");
  title_row->addWidget(issue_chip_);

  progress_label_ = new QLabel(workspace_);
  progress_label_->setObjectName("ballotProgress");
  ui::set_caption(progress_label_, "secondary");
  title_row->addWidget(progress_label_);
  ws->addLayout(title_row);

  progress_bar_ = new QProgressBar(workspace_);
  progress_bar_->setTextVisible(false);
  progress_bar_->setFixedHeight(6);
  ws->addWidget(progress_bar_);

  item_meta_label_ = new QLabel(workspace_);
  item_meta_label_->setObjectName("ballotItemMeta");
  item_meta_label_->setWordWrap(true);
  ui::set_boxed_tone(item_meta_label_, "info");
  ws->addWidget(item_meta_label_);

  // Side-by-side image canvas
  image_compare_box_ = new QWidget(workspace_);
  image_compare_box_->setObjectName("ballotImageCompareBox");
  auto* images_row = new QHBoxLayout(image_compare_box_);
  ui::theme_gaps(this, images_row, "space_md", {"0"});

  auto* box_a = new QFrame(image_compare_box_);
  box_a->setFrameShape(QFrame::StyledPanel);
  auto* col_a = new QVBoxLayout(box_a);
  auto* cap_a = new QLabel(tr("Side A / Reference"), box_a);
  ui::set_caption(cap_a, "secondary");
  image_a_label_ = new QLabel(tr("No image"), box_a);
  image_a_label_->setObjectName("ballotImageA");
  image_a_label_->setAlignment(Qt::AlignCenter);
  image_a_label_->setMinimumSize(240, 220);
  image_a_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  col_a->addWidget(cap_a);
  col_a->addWidget(image_a_label_, 1);
  images_row->addWidget(box_a, 1);

  image_b_box_ = new QFrame(image_compare_box_);
  qobject_cast<QFrame*>(image_b_box_)->setFrameShape(QFrame::StyledPanel);
  auto* col_b = new QVBoxLayout(image_b_box_);
  auto* cap_b = new QLabel(tr("Side B / Candidate"), image_b_box_);
  ui::set_caption(cap_b, "secondary");
  image_b_label_ = new QLabel(tr("No image"), image_b_box_);
  image_b_label_->setObjectName("ballotImageB");
  image_b_label_->setAlignment(Qt::AlignCenter);
  image_b_label_->setMinimumSize(240, 220);
  image_b_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  col_b->addWidget(cap_b);
  col_b->addWidget(image_b_label_, 1);
  images_row->addWidget(image_b_box_, 1);
  ws->addWidget(image_compare_box_, 1);

  // Answer-first prompt gate & side-by-side comparison (#642 / HITL-DASH)
  answer_first_box_ = new QWidget(workspace_);
  answer_first_box_->setObjectName("ballotAnswerFirstBox");
  auto* af_layout = new QVBoxLayout(answer_first_box_);
  ui::theme_gaps(this, af_layout, "space_md", {"0"});

  prompt_card_ = new QFrame(answer_first_box_);
  prompt_card_->setObjectName("ballotPromptCard");
  prompt_card_->setProperty("card", true);
  auto* prompt_col = new QVBoxLayout(prompt_card_);
  ui::theme_gaps(this, prompt_col, "space_sm");

  auto* prompt_hdr = new QHBoxLayout;
  ui::theme_gaps(this, prompt_hdr, "space_sm");
  prompt_kind_chip_ = new QLabel(tr("Design Prompt"), prompt_card_);
  prompt_kind_chip_->setObjectName("ballotPromptCategory");
  ui::set_chip_tone(prompt_kind_chip_, "info");
  prompt_hdr->addWidget(prompt_kind_chip_);

  gate_status_chip_ = new QLabel(tr("Sealed — Answer First"), prompt_card_);
  gate_status_chip_->setObjectName("ballotGateStatus");
  ui::set_chip_tone(gate_status_chip_, "warn");
  prompt_hdr->addWidget(gate_status_chip_);
  prompt_hdr->addStretch(1);
  prompt_col->addLayout(prompt_hdr);

  prompt_label_ = new QLabel(prompt_card_);
  prompt_label_->setObjectName("ballotPromptText");
  prompt_label_->setWordWrap(true);
  prompt_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  ui::set_on_surface(prompt_label_);
  ui::set_text_role(prompt_label_, "section");
  prompt_col->addWidget(prompt_label_);

  context_label_ = new QLabel(prompt_card_);
  context_label_->setObjectName("ballotPromptContext");
  context_label_->setWordWrap(true);
  context_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  ui::set_on_surface(context_label_);
  ui::set_caption(context_label_, "secondary");
  prompt_col->addWidget(context_label_);
  af_layout->addWidget(prompt_card_);

  auto* compare_row = new QHBoxLayout;
  ui::theme_gaps(this, compare_row, "space_md");

  // Left pane: Cross's own answer (never auto-filled)
  human_pane_ = new QFrame(answer_first_box_);
  human_pane_->setObjectName("ballotHumanPane");
  human_pane_->setProperty("card", true);
  auto* human_col = new QVBoxLayout(human_pane_);
  ui::theme_gaps(this, human_col, "space_sm");

  auto* human_hdr = new QHBoxLayout;
  ui::theme_gaps(this, human_hdr, "space_sm");
  auto* human_title = new QLabel(tr("Your Answer (Cross)"), human_pane_);
  ui::set_on_surface(human_title);
  ui::set_text_role(human_title, "section");
  human_hdr->addWidget(human_title);
  human_hdr->addStretch(1);
  human_state_chip_ = new QLabel(tr("Required First"), human_pane_);
  human_state_chip_->setObjectName("ballotHumanStateChip");
  ui::set_chip_tone(human_state_chip_, "warn");
  human_hdr->addWidget(human_state_chip_);
  human_col->addLayout(human_hdr);

  answer_edit_ = new QPlainTextEdit(human_pane_);
  answer_edit_->setObjectName("ballotHumanAnswerEdit");
  answer_edit_->setPlaceholderText(
      tr("Write your own answer, review notes, or plan reasoning here before revealing agent proposals…"));
  answer_edit_->setMinimumHeight(140);
  connect(answer_edit_, &QPlainTextEdit::textChanged, this, [this] {
    submit_answer_btn_->setEnabled(has_non_empty_answer(answer_edit_->toPlainText().toStdString()));
  });
  human_col->addWidget(answer_edit_, 1);

  auto* human_btn_row = new QHBoxLayout;
  human_btn_row->addStretch(1);
  submit_answer_btn_ = new QPushButton(tr("Submit && Reveal"), human_pane_);
  submit_answer_btn_->setObjectName("ballotSubmitAnswer");
  submit_answer_btn_->setProperty("role", "primary");
  submit_answer_btn_->setEnabled(false);
  connect(submit_answer_btn_, &QPushButton::clicked, this, [this] { submit_own_answer(); });
  human_btn_row->addWidget(submit_answer_btn_);
  human_col->addLayout(human_btn_row);
  compare_row->addWidget(human_pane_, 1);

  // Right pane: Agent proposals (concealed until Cross submits)
  agent_pane_ = new QFrame(answer_first_box_);
  agent_pane_->setObjectName("ballotAgentPane");
  agent_pane_->setProperty("card", true);
  auto* agent_col = new QVBoxLayout(agent_pane_);
  ui::theme_gaps(this, agent_col, "space_sm");

  auto* agent_hdr = new QHBoxLayout;
  ui::theme_gaps(this, agent_hdr, "space_sm");
  auto* agent_title = new QLabel(tr("Agent Proposals"), agent_pane_);
  ui::set_on_surface(agent_title);
  ui::set_text_role(agent_title, "section");
  agent_hdr->addWidget(agent_title);
  agent_hdr->addStretch(1);
  agent_state_chip_ = new QLabel(tr("Sealed"), agent_pane_);
  agent_state_chip_->setObjectName("ballotAgentStateChip");
  ui::set_chip_tone(agent_state_chip_, "warn");
  agent_hdr->addWidget(agent_state_chip_);
  agent_col->addLayout(agent_hdr);

  agent_sealed_label_ = new QLabel(agent_pane_);
  agent_sealed_label_->setObjectName("ballotAgentSealedNotice");
  agent_sealed_label_->setWordWrap(true);
  agent_sealed_label_->setAlignment(Qt::AlignCenter);
  agent_sealed_label_->setMinimumHeight(140);
  ui::set_boxed_tone(agent_sealed_label_, "warn");
  agent_col->addWidget(agent_sealed_label_, 1);

  agent_scroll_ = new QScrollArea(agent_pane_);
  agent_scroll_->setObjectName("ballotAgentScroll");
  agent_scroll_->setWidgetResizable(true);
  agent_scroll_->setFrameShape(QFrame::NoFrame);
  agent_cards_host_ = new QWidget(agent_scroll_);
  agent_cards_layout_ = new QVBoxLayout(agent_cards_host_);
  ui::theme_gaps(this, agent_cards_layout_, "space_sm", {"0"});
  agent_cards_layout_->addStretch(1);
  agent_scroll_->setWidget(agent_cards_host_);
  agent_scroll_->hide();
  agent_col->addWidget(agent_scroll_, 1);

  compare_row->addWidget(agent_pane_, 1);
  af_layout->addLayout(compare_row, 1);

  answer_first_box_->hide();
  ws->addWidget(answer_first_box_, 1);

  // Tags recall row (shown only for card_bakeoff arm == "tags")
  tags_recall_box_ = new QWidget(workspace_);
  auto* recall_row = new QHBoxLayout(tags_recall_box_);
  ui::theme_gaps(this, recall_row, "space_md", {"0"});
  recall_row->addWidget(new QLabel(tr("Prompt recall:"), tags_recall_box_));
  a_prop_check_ = new QCheckBox(tr("A shows prop"), tags_recall_box_);
  a_colour_check_ = new QCheckBox(tr("A matches colour"), tags_recall_box_);
  b_prop_check_ = new QCheckBox(tr("B shows prop"), tags_recall_box_);
  b_colour_check_ = new QCheckBox(tr("B matches colour"), tags_recall_box_);
  recall_row->addWidget(a_prop_check_);
  recall_row->addWidget(a_colour_check_);
  recall_row->addWidget(b_prop_check_);
  recall_row->addWidget(b_colour_check_);
  recall_row->addStretch(1);
  tags_recall_box_->hide();
  ws->addWidget(tags_recall_box_);

  // Draft include checkbox (shown only for tag_proposals)
  draft_include_check_ = new QCheckBox(tr("Include this tag in sheet draft preview"), workspace_);
  draft_include_check_->setObjectName("ballotIncludeDraft");
  draft_include_check_->hide();
  ws->addWidget(draft_include_check_);

  // Vote buttons + navigation row
  auto* action_row = new QHBoxLayout;
  ui::theme_gaps(this, action_row, "space_sm");
  for (int i = 0; i < 3; ++i) {
    choice_buttons_[static_cast<size_t>(i)] = new QPushButton(workspace_);
    choice_buttons_[static_cast<size_t>(i)]->setObjectName(QString("ballotChoice_%1").arg(i + 1));
    choice_buttons_[static_cast<size_t>(i)]->setCheckable(true);
    if (i == 0) choice_buttons_[0]->setProperty("role", "primary");
    connect(choice_buttons_[static_cast<size_t>(i)], &QPushButton::clicked, this,
            [this, i] { trigger_choice(i); });
    action_row->addWidget(choice_buttons_[static_cast<size_t>(i)]);
  }
  action_row->addStretch(1);

  prev_btn_ = new QPushButton(tr("Prev"), workspace_);
  prev_btn_->setObjectName("ballotPrev");
  connect(prev_btn_, &QPushButton::clicked, this, [this] { select_item(current_index_ - 1); });
  action_row->addWidget(prev_btn_);

  next_btn_ = new QPushButton(tr("Next"), workspace_);
  next_btn_->setObjectName("ballotNext");
  connect(next_btn_, &QPushButton::clicked, this, [this] { select_item(current_index_ + 1); });
  action_row->addWidget(next_btn_);

  next_unvoted_btn_ = new QPushButton(tr("Next Unvoted"), workspace_);
  next_unvoted_btn_->setObjectName("ballotNextUnvoted");
  connect(next_unvoted_btn_, &QPushButton::clicked, this, [this] {
    const int idx = next_unvoted_index(detail_, current_index_ + 1);
    if (idx >= 0) select_item(idx);
  });
  action_row->addWidget(next_unvoted_btn_);
  ws->addLayout(action_row);

  note_edit_ = new QLineEdit(workspace_);
  note_edit_->setObjectName("ballotNote");
  note_edit_->setPlaceholderText(tr("Optional note attached to this vote…"));
  ws->addWidget(note_edit_);

  // Keyboard legend
  auto* legend = new QHBoxLayout;
  ui::theme_gaps(this, legend, "space_md");
  legend->addWidget(make_key_hint("1 / 2 / 3", tr("Vote"), workspace_));
  legend->addWidget(make_key_hint("P / N / Alt+Up / Alt+Down", tr("Prev / Next"), workspace_));
  legend->addWidget(make_key_hint("J", tr("Next unvoted"), workspace_));
  legend->addWidget(make_key_hint("Ctrl+E", tr("Export JSON"), workspace_));
  legend->addStretch(1);
  ws->addLayout(legend);

  right_layout->addWidget(workspace_, 1);
  splitter->addWidget(right);
  splitter->setStretchFactor(1, 1);
  root->addWidget(splitter, 1);

  status_label_ = new QLabel(this);
  status_label_->setObjectName("ballotStatus");
  status_label_->setWordWrap(true);
  ui::set_caption(status_label_, "muted");
  root->addWidget(status_label_);
}

void BallotHubWidget::bind_shortcuts() {
  const auto add_key = [this](const QKeySequence& seq, auto fn) {
    auto* sc = new QShortcut(seq, this);
    sc->setContext(Qt::WidgetWithChildrenShortcut);
    connect(sc, &QShortcut::activated, this, std::move(fn));
  };
  add_key(QKeySequence(Qt::Key_1), [this] {
    if (!text_input_focused()) trigger_choice(0);
  });
  add_key(QKeySequence(Qt::Key_2), [this] {
    if (!text_input_focused()) trigger_choice(1);
  });
  add_key(QKeySequence(Qt::Key_3), [this] {
    if (!text_input_focused()) trigger_choice(2);
  });
  add_key(QKeySequence(Qt::Key_P), [this] {
    if (!text_input_focused()) select_item(current_index_ - 1);
  });
  add_key(QKeySequence(Qt::Key_N), [this] {
    if (!text_input_focused()) select_item(current_index_ + 1);
  });
  add_key(QKeySequence(Qt::ALT | Qt::Key_Up), [this] { select_item(current_index_ - 1); });
  add_key(QKeySequence(Qt::ALT | Qt::Key_Down), [this] { select_item(current_index_ + 1); });
  add_key(QKeySequence(Qt::Key_J), [this] {
    if (!text_input_focused()) {
      const int idx = next_unvoted_index(detail_, current_index_ + 1);
      if (idx >= 0) select_item(idx);
    }
  });
  add_key(QKeySequence(Qt::CTRL | Qt::Key_E), [this] { export_current_ballot(); });
  add_key(QKeySequence(Qt::Key_F5), [this] { reload_ballots(); });
}

void BallotHubWidget::show_status(const QString& text, const char* tone) {
  status_label_->setText(text);
  ui::set_label_tone(status_label_, tone);
}

void BallotHubWidget::reload_ballots() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    show_status(tr("Offline mode — no control server attached."), "muted");
    return;
  }
  status_strip_->set_loading(tr("Loading ballots…"));
  ApiRequest req;
  req.path = QStringLiteral("/ballots");
  req.parse_json = false;
  api_->send(req, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(tr("Could not load ballots: %1").arg(resp.error));
      show_status(resp.error, "error");
      return;
    }
    status_strip_->clear();
    apply_ballot_list(parse_ballot_list(resp.raw_body.toStdString()));
  });
#else
  show_status(tr("API client disabled in this build."), "muted");
#endif
}

void BallotHubWidget::apply_ballot_list(const BallotListState& state) {
  list_state_ = state;
  rebuild_ballot_list();
  if (visible_ballots_.empty()) {
    detail_ = {};
    current_index_ = -1;
    empty_label_->show();
    workspace_->hide();
    export_btn_->setEnabled(false);
    show_status(tr("0 ballots discovered. Ready when local manifests are added."), "muted");
  }
}

void BallotHubWidget::rebuild_ballot_list() {
  const std::string fam = family_filter_->currentData().toString().toStdString();
  const std::string q = search_edit_->text().toStdString();
  visible_ballots_ = filter_ballots(list_state_.ballots, fam, q);

  const QSignalBlocker quiet(ballot_list_);
  ballot_list_->clear();
  for (const auto& b : visible_ballots_) {
    const QString line = QString("%1\n%2 · %3/%4 (%5)")
                             .arg(QString::fromStdString(b.title),
                                  QString::fromStdString(b.issue),
                                  QString::number(b.voted),
                                  QString::number(b.total),
                                  QString::fromStdString(b.status));
    auto* item = new QListWidgetItem(line, ballot_list_);
    if (b.status == "complete") {
      ui::set_item_tone(ballot_list_, item, "ok");
    } else if (b.status == "in_progress") {
      ui::set_item_tone(ballot_list_, item, "info");
    }
  }
  if (!visible_ballots_.empty()) {
    ballot_list_->setCurrentRow(0);
    if (api_) load_ballot(visible_ballots_[0].slug);
  }
}

void BallotHubWidget::load_ballot(const std::string& slug) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || slug.empty()) return;
  status_strip_->set_loading(tr("Loading ballot %1…").arg(QString::fromStdString(slug)));
  ApiRequest req;
  req.path = QStringLiteral("/ballots/%1").arg(QString::fromStdString(slug));
  req.parse_json = false;
  api_->send(req, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(tr("Failed to load ballot: %1").arg(resp.error));
      show_status(resp.error, "error");
      return;
    }
    status_strip_->clear();
    apply_ballot_detail(parse_ballot_detail(resp.raw_body.toStdString()));
  });
#else
  (void)slug;
#endif
}

void BallotHubWidget::apply_ballot_detail(const BallotDetail& detail) {
  detail_ = detail;
  if (detail_.items.empty()) {
    current_index_ = -1;
    empty_label_->setText(tr("Ballot '%1' has 0 items.").arg(QString::fromStdString(detail_.title)));
    empty_label_->show();
    workspace_->hide();
    export_btn_->setEnabled(false);
    return;
  }
  empty_label_->hide();
  workspace_->show();
  export_btn_->setEnabled(true);

  title_label_->setText(QString::fromStdString(detail_.title));
  issue_chip_->setText(QString::fromStdString(detail_.issue));
  const int first = next_unvoted_index(detail_, 0);
  select_item(first >= 0 ? first : 0);
}

void BallotHubWidget::select_item(int index) {
  const int n = static_cast<int>(detail_.items.size());
  if (n == 0) return;
  current_index_ = std::clamp(index, 0, n - 1);
  update_item_view();
  load_item_images();
}

void BallotHubWidget::update_item_view() {
  const int n = static_cast<int>(detail_.items.size());
  if (n == 0 || current_index_ < 0 || current_index_ >= n) return;
  const auto& item = detail_.items[static_cast<size_t>(current_index_)];

  progress_bar_->setRange(0, std::max(1, detail_.total));
  progress_bar_->setValue(detail_.voted);
  progress_label_->setText(tr("Item %1 / %2  ·  Voted %3 / %4")
                               .arg(current_index_ + 1)
                               .arg(n)
                               .arg(detail_.voted)
                               .arg(detail_.total));

  QStringList meta;
  meta << QString::fromStdString(item.label);
  if (!item.target_prop.empty() || !item.target_colour.empty()) {
    meta << tr("Target prop: %1 · colour: %2")
                .arg(QString::fromStdString(item.target_prop),
                     QString::fromStdString(item.target_colour));
  }
  if (!item.stratum.empty() || !item.split.empty()) {
    meta << tr("Stratum: %1 · Split: %2")
                .arg(QString::fromStdString(item.stratum), QString::fromStdString(item.split));
  }
  if (!item.sheet.empty() && !item.view.empty()) {
    meta << tr("Sheet: %1 · View: %2")
                .arg(QString::fromStdString(item.sheet), QString::fromStdString(item.view));
  }
  if (!item.tag.empty()) {
    meta << tr("Tag: %1  [%2 / %3]  confidence: %4")
                .arg(QString::fromStdString(item.tag), QString::fromStdString(item.field),
                     QString::fromStdString(item.slot), QString::number(item.score, 'f', 3));
  }
  item_meta_label_->setText(meta.join(QStringLiteral("   ·   ")));

  // Single-image vs side-by-side mode, plus answer-first gate (#642)
  const bool is_af = detail_.answer_first || item.answer_first || detail_.kind == "answer_first";
  const bool show_images = !is_af || item.has_image_a || item.has_image_b;
  image_compare_box_->setVisible(show_images);
  const bool two_sides = detail_.kind != "tag_proposals";
  image_b_box_->setVisible(two_sides && (!is_af || item.has_image_b));
  if (!item.has_image_a) image_a_label_->setText(tr("Image A unavailable"));
  if (two_sides && !item.has_image_b) image_b_label_->setText(tr("Image B unavailable"));

  answer_first_box_->setVisible(is_af);
  if (is_af) update_answer_first_view(item);

  // Family-specific controls
  const bool show_recall = (detail_.kind == "card_bakeoff" && detail_.arm == "tags");
  tags_recall_box_->setVisible(show_recall);
  if (show_recall) {
    auto recall_val = [&](const std::string& k) {
      if (!item.vote) return false;
      auto it = item.vote->recall.find(k);
      return it != item.vote->recall.end() && it->second == "yes";
    };
    a_prop_check_->setChecked(recall_val("Aprop"));
    a_colour_check_->setChecked(recall_val("Acolour"));
    b_prop_check_->setChecked(recall_val("Bprop"));
    b_colour_check_->setChecked(recall_val("Bcolour"));
  }

  const bool show_draft = (detail_.kind == "tag_proposals");
  draft_include_check_->setVisible(show_draft);
  if (show_draft) {
    const bool inc = item.vote && item.vote->include_in_draft.has_value()
                         ? *item.vote->include_in_draft
                         : item.checked;
    draft_include_check_->setChecked(inc);
  }

  note_edit_->setText(item.vote ? QString::fromStdString(item.vote->note) : QString());

  const bool locked = is_answer_gate_locked(detail_, item);
  const auto opts = choice_options_for_kind(detail_.kind);
  for (size_t i = 0; i < choice_buttons_.size(); ++i) {
    auto* btn = choice_buttons_[i];
    if (i < opts.size()) {
      btn->setText(QString("%1 (%2)")
                       .arg(QString::fromStdString(opts[i].label),
                            QString::fromStdString(opts[i].key_hint)));
      btn->setChecked(item.vote && item.vote->choice == opts[i].value);
      btn->setEnabled(!locked);
      btn->setToolTip(locked ? tr("Submit your own answer first to unlock voting") : QString());
      btn->show();
    } else {
      btn->hide();
    }
  }

  prev_btn_->setEnabled(current_index_ > 0);
  next_btn_->setEnabled(current_index_ + 1 < n);
  next_unvoted_btn_->setEnabled(next_unvoted_index(detail_, current_index_ + 1) >= 0);
}

void BallotHubWidget::update_answer_first_view(const BallotItem& item) {
  prompt_kind_chip_->setText(format_category_label(item.category));
  prompt_label_->setText(item.prompt.empty() ? QString::fromStdString(item.label)
                                             : QString::fromStdString(item.prompt));
  context_label_->setText(QString::fromStdString(item.context));
  context_label_->setVisible(!item.context.empty());

  const bool locked = is_answer_gate_locked(detail_, item);
  {
    const QSignalBlocker quiet(answer_edit_);
    answer_edit_->setPlainText(QString::fromStdString(item.human_answer));
  }
  submit_answer_btn_->setText(locked ? tr("Submit && Reveal") : tr("Update Answer"));
  submit_answer_btn_->setEnabled(has_non_empty_answer(answer_edit_->toPlainText().toStdString()));

  if (locked) {
    gate_status_chip_->setText(tr("Sealed — Answer First"));
    ui::set_chip_tone(gate_status_chip_, "warn");
    human_state_chip_->setText(tr("Required First"));
    ui::set_chip_tone(human_state_chip_, "warn");
    agent_state_chip_->setText(tr("Sealed"));
    ui::set_chip_tone(agent_state_chip_, "warn");

    const int count = item.sealed_proposal_count > 0
                          ? item.sealed_proposal_count
                          : static_cast<int>(item.agent_proposals.size());
    agent_sealed_label_->setText(
        count > 0
            ? tr("Agent answers & rationales are concealed (%1 sealed).\n\n"
                 "Write and submit your own answer on the left to reveal agent proposals side-by-side.")
                  .arg(count)
            : tr("Agent answers & rationales are concealed.\n\n"
                 "Write and submit your own answer on the left to reveal side-by-side."));
    agent_sealed_label_->show();
    agent_scroll_->hide();
    return;
  }

  gate_status_chip_->setText(tr("Revealed — Side-by-Side"));
  ui::set_chip_tone(gate_status_chip_, "ok");
  human_state_chip_->setText(tr("Submitted"));
  ui::set_chip_tone(human_state_chip_, "ok");
  agent_state_chip_->setText(
      tr("%1 Revealed").arg(static_cast<int>(item.agent_proposals.size())));
  ui::set_chip_tone(agent_state_chip_, "ok");
  agent_sealed_label_->hide();
  agent_scroll_->show();

  while (agent_cards_layout_->count() > 0) {
    QLayoutItem* child = agent_cards_layout_->takeAt(0);
    if (QWidget* w = child->widget()) w->deleteLater();
    delete child;
  }

  if (item.agent_proposals.empty()) {
    auto* none_lbl = new QLabel(tr("No agent proposals attached to this prompt."), agent_cards_host_);
    ui::set_boxed_tone(none_lbl, "muted");
    agent_cards_layout_->addWidget(none_lbl);
  } else {
    for (const auto& prop : item.agent_proposals) {
      auto* card = new QFrame(agent_cards_host_);
      card->setObjectName("ballotAgentProposalCard");
      card->setFrameShape(QFrame::StyledPanel);
      auto* col = new QVBoxLayout(card);
      ui::theme_gaps(this, col, "space_xs");

      auto* hdr = new QHBoxLayout;
      auto* agent_chip = new QLabel(
          QString::fromStdString(prop.agent.empty() ? "Agent" : prop.agent), card);
      ui::set_chip_tone(agent_chip, "info");
      hdr->addWidget(agent_chip);
      hdr->addStretch(1);
      col->addLayout(hdr);

      if (!prop.answer.empty()) {
        auto* ans = new QLabel(QString::fromStdString(prop.answer), card);
        ans->setWordWrap(true);
        ans->setTextFormat(Qt::PlainText);
        ans->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui::set_on_surface(ans);
        col->addWidget(ans);
      }
      if (!prop.rationale.empty()) {
        auto* rat = new QLabel(QString::fromStdString(prop.rationale), card);
        rat->setWordWrap(true);
        rat->setTextFormat(Qt::PlainText);
        rat->setTextInteractionFlags(Qt::TextSelectableByMouse);
        ui::set_on_surface(rat);
        ui::set_caption(rat, "secondary");
        col->addWidget(rat);
      }
      agent_cards_layout_->addWidget(card);
    }
  }
  agent_cards_layout_->addStretch(1);
}

void BallotHubWidget::load_item_images() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || current_index_ < 0 ||
      current_index_ >= static_cast<int>(detail_.items.size())) {
    return;
  }
  const auto& item = detail_.items[static_cast<size_t>(current_index_)];
  const std::string item_id = item.item_id;
  const auto fetch_side = [this, item_id](const QString& side, QLabel* target) {
    ApiRequest req;
    QUrlQuery q;
    q.addQueryItem("item", QString::fromStdString(item_id));
    q.addQueryItem("side", side);
    req.path = QStringLiteral("/ballots/%1/image?%2")
                   .arg(QString::fromStdString(detail_.slug), q.toString(QUrl::FullyEncoded));
    req.parse_json = false;
    api_->send(req, this, [this, item_id, target](const ApiResponse& resp) {
      if (current_index_ < 0 ||
          current_index_ >= static_cast<int>(detail_.items.size()) ||
          detail_.items[static_cast<size_t>(current_index_)].item_id != item_id) {
        return;
      }
      if (!resp.ok) {
        target->setText(tr("Image load failed"));
        return;
      }
      QPixmap px;
      if (!px.loadFromData(resp.raw_body)) {
        target->setText(tr("Unreadable image"));
        return;
      }
      target->setPixmap(px.scaled(target->size().expandedTo(QSize(320, 320)),
                                  Qt::KeepAspectRatio, Qt::SmoothTransformation));
    });
  };
  if (item.has_image_a) fetch_side("a", image_a_label_);
  if (item.has_image_b && detail_.kind != "tag_proposals") fetch_side("b", image_b_label_);
#endif
}

bool BallotHubWidget::is_current_item_locked() const {
  if (current_index_ < 0 || current_index_ >= static_cast<int>(detail_.items.size())) return false;
  return is_answer_gate_locked(detail_, detail_.items[static_cast<size_t>(current_index_)]);
}

void BallotHubWidget::submit_own_answer() {
  if (current_index_ < 0 || current_index_ >= static_cast<int>(detail_.items.size())) return;
  const std::string own = answer_edit_->toPlainText().trimmed().toStdString();
  if (!has_non_empty_answer(own)) {
    show_status(tr("Enter a non-empty answer before revealing agent proposals."), "warn");
    return;
  }
  auto& item = detail_.items[static_cast<size_t>(current_index_)];
  const std::string item_id = item.item_id;
  const std::string reviewer = reviewer_edit_->text().trimmed().toStdString();

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_ && !detail_.slug.empty()) {
    submit_answer_btn_->setEnabled(false);
    ApiRequest req;
    req.verb = "POST";
    req.path = QStringLiteral("/ballots/%1/vote").arg(QString::fromStdString(detail_.slug));
    req.content_type = "application/json";
    req.body = QByteArray::fromStdString(build_answer_payload(item, own, reviewer));
    api_->send(req, this, [this, item_id, own](const ApiResponse& resp) {
      if (!resp.ok) {
        submit_answer_btn_->setEnabled(
            has_non_empty_answer(answer_edit_->toPlainText().toStdString()));
        show_status(tr("Answer submit failed: %1").arg(resp.error), "error");
        return;
      }
      if (current_index_ >= 0 &&
          current_index_ < static_cast<int>(detail_.items.size()) &&
          detail_.items[static_cast<size_t>(current_index_)].item_id == item_id) {
        auto& target = detail_.items[static_cast<size_t>(current_index_)];
        if (auto updated = parse_answer_reply_item(resp.raw_body.toStdString(), true);
            updated.has_value()) {
          target = std::move(*updated);
        } else {
          target.human_answer = own;
          target.revealed = true;
        }
        update_item_view();
      }
      show_status(tr("Answer submitted — agent proposals revealed side-by-side."), "ok");
    });
    return;
  }
#endif

  // Offline state transition (drives unit/GUI smoke tests)
  item.human_answer = own;
  item.revealed = true;
  update_item_view();
  show_status(tr("Answer submitted — agent proposals revealed side-by-side."), "ok");
}

void BallotHubWidget::trigger_choice(int option_index) {
  if (current_index_ < 0 || current_index_ >= static_cast<int>(detail_.items.size())) return;
  if (is_current_item_locked()) {
    show_status(tr("Submit a non-empty answer first to reveal proposals and unlock voting."),
                "warn");
    return;
  }
  const auto opts = choice_options_for_kind(detail_.kind);
  if (option_index < 0 || option_index >= static_cast<int>(opts.size())) return;
  submit_vote(opts[static_cast<size_t>(option_index)].value);
}

void BallotHubWidget::submit_vote(const std::string& choice) {
  if (current_index_ < 0 || current_index_ >= static_cast<int>(detail_.items.size())) return;
  auto& item = detail_.items[static_cast<size_t>(current_index_)];

  std::map<std::string, std::string> recall;
  if (detail_.kind == "card_bakeoff" && detail_.arm == "tags") {
    recall["Aprop"] = a_prop_check_->isChecked() ? "yes" : "no";
    recall["Acolour"] = a_colour_check_->isChecked() ? "yes" : "no";
    recall["Bprop"] = b_prop_check_->isChecked() ? "yes" : "no";
    recall["Bcolour"] = b_colour_check_->isChecked() ? "yes" : "no";
  }
  std::optional<bool> inc_draft;
  if (detail_.kind == "tag_proposals") inc_draft = draft_include_check_->isChecked();

  const std::string reviewer = reviewer_edit_->text().trimmed().toStdString();
  const std::string note = note_edit_->text().trimmed().toStdString();

  // Optimistic local state update (also drives offline GUI smoke tests)
  const bool was_voted = item.vote.has_value();
  BallotVote v;
  v.item_id = item.item_id;
  v.choice = choice;
  v.reviewer = reviewer;
  v.note = note;
  v.recall = recall;
  v.include_in_draft = inc_draft;
  item.vote = v;
  if (!was_voted) {
    detail_.voted += 1;
    detail_.remaining = std::max(0, detail_.total - detail_.voted);
  }
  update_item_view();
  show_status(tr("Recorded '%1' for %2").arg(QString::fromStdString(choice),
                                             QString::fromStdString(item.item_id)),
              "ok");

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_ && !detail_.slug.empty()) {
    ApiRequest req;
    req.verb = "POST";
    req.path = QStringLiteral("/ballots/%1/vote").arg(QString::fromStdString(detail_.slug));
    req.content_type = "application/json";
    req.body = QByteArray::fromStdString(
        build_vote_payload(detail_, item, choice, reviewer, note, recall, inc_draft));
    api_->send(req, this, [this](const ApiResponse& resp) {
      if (!resp.ok) {
        show_status(tr("Vote save failed: %1").arg(resp.error), "error");
        return;
      }
      const int next_idx = next_unvoted_index(detail_, current_index_ + 1);
      if (next_idx >= 0 && next_idx != current_index_) select_item(next_idx);
    });
  }
#endif
}

void BallotHubWidget::export_current_ballot() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || detail_.slug.empty()) return;
  ApiRequest req;
  req.verb = "POST";
  req.path = QStringLiteral("/ballots/%1/export").arg(QString::fromStdString(detail_.slug));
  req.content_type = "application/json";
  req.body = "{}";
  api_->send(req, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      show_status(tr("Export failed: %1").arg(resp.error), "error");
      return;
    }
    show_status(tr("Exported replay JSON for %1").arg(QString::fromStdString(detail_.slug)), "ok");
  });
#endif
}

BallotHubScreen::BallotHubScreen(QWidget* parent) : widget_(new BallotHubWidget(parent)) {}

void BallotHubScreen::attach(const ScreenContext& ctx) {
  widget_->set_api(ctx.api);
  widget_->set_navigator(ctx.navigate);
}

void BallotHubScreen::on_activated(const NavigationRequest& request) {
  (void)request;
  widget_->reload_ballots();
}

std::vector<ScreenCommand> BallotHubScreen::commands() {
  return {
      {"ballots.refresh", "Refresh ballot list", "Ballot Hub", "F5", "reload ballots",
       [this] { widget_->reload_ballots(); }},
      {"ballots.next_unvoted", "Jump to next unvoted item", "Ballot Hub", "J", "unvoted next",
       [this] {
         const int idx = next_unvoted_index(widget_->current_detail(),
                                            widget_->current_item_index() + 1);
         if (idx >= 0) widget_->select_item(idx);
       }},
  };
}

std::vector<ShortcutHint> BallotHubScreen::shortcuts() const {
  return {
      {"1 / 2 / 3", "Record choice 1, 2, or 3 for the current item", "Voting"},
      {"P / Alt+Up", "Previous ballot item", "Navigation"},
      {"N / Alt+Down", "Next ballot item", "Navigation"},
      {"J", "Jump to next unvoted item", "Navigation"},
      {"Ctrl+E", "Export deduplicated replay JSON", "Ballot"},
      {"F5", "Refresh discovered ballots", "Ballot"},
  };
}

}  // namespace rp::dashboard::ballots
