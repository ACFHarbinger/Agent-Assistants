#include "research_journals_panel.hpp"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include "paper_briefing.hpp"
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "ui/theme/theme_metrics.hpp"
#include "research_net.hpp"
#include "research_journals_panel_detail.hpp"





namespace rp::dashboard::research {
using namespace detail_research_journals_panel;



JournalsPanel::JournalsPanel(ResearchClient* client, QWidget* parent)
    : QWidget(parent), client_(client) {
  build_ui();
}

void JournalsPanel::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"0"});

  status_strip_ = new common::ScreenStatusStrip(this);
  root->addWidget(status_strip_);
  connect(status_strip_, &common::ScreenStatusStrip::retry_clicked, this, &JournalsPanel::reload);

  splitter_ = new QSplitter(Qt::Horizontal, this);
  root->addWidget(splitter_, 1);

  // --- left: journal list -----------------------------------------------------
  auto* left = new QWidget(splitter_);
  auto* left_layout = new QVBoxLayout(left);
  left_layout->setContentsMargins(0, 0, 0, 0);
  auto* list_title = new QLabel(tr("Journals"), left);
  QFont lf = list_title->font();
  lf.setBold(true);
  list_title->setFont(lf);
  left_layout->addWidget(list_title);
  journal_list_ = new QListWidget(left);
  journal_list_->setObjectName("researchJournalList");
  left_layout->addWidget(journal_list_, 1);
  // The list keeps each row's height, so it is measured again after a theme change: later, because the
  // rows get the change after the list does.
  ui::follow_theme(journal_list_, QStringLiteral("journalRowHeights"), [list = journal_list_] {
    QTimer::singleShot(0, list, [list] {
      for (int i = 0; i < list->count(); ++i) {
        QWidget* row = list->itemWidget(list->item(i));
        if (!row) continue;
        row->layout()->activate();
        list->item(i)->setSizeHint(row->sizeHint());
      }
    });
  });
  connect(journal_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (updating_ || row < 0) return;
    auto* item = journal_list_->item(row);
    if (!item) return;
    const std::string id = item->data(kRoleId).toString().toStdString();
    if (id == selected_id_ && detail_.id == id) return;
    selected_id_ = id;
    load_detail(id);
  });

  // --- right: journal view ----------------------------------------------------
  auto* right = new QWidget(splitter_);
  auto* right_layout = new QVBoxLayout(right);
  ui::theme_gaps(right, right_layout, nullptr, {"space_xs", "0", "0", "0"});
  header_title_ = new QLabel(tr("Select a journal"), right);
  QFont hf = header_title_->font();
  hf.setPointSize(hf.pointSize() + 3);
  hf.setBold(true);
  header_title_->setFont(hf);
  header_title_->setWordWrap(true);
  right_layout->addWidget(header_title_);
  header_meta_ = new QLabel(right);
  ui::set_label_tone(header_meta_, "muted");
  header_meta_->setWordWrap(true);
  header_meta_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  right_layout->addWidget(header_meta_);
  header_errors_ = new QLabel(right);
  ui::set_label_tone(header_errors_, "warn");
  header_errors_->setWordWrap(true);
  header_errors_->hide();
  right_layout->addWidget(header_errors_);

  inner_tabs_ = new QTabWidget(right);
  right_layout->addWidget(inner_tabs_, 1);

  // Experiments.
  auto* exp = new QWidget(inner_tabs_);
  auto* exp_layout = new QVBoxLayout(exp);
  auto* filter_row = new QHBoxLayout();
  verdict_filter_ = new QComboBox(exp);
  verdict_filter_->addItem(tr("Any verdict"), QString());
  for (const auto& v : allowed_verdicts()) verdict_filter_->addItem(qs(v), qs(v));
  shots_filter_ = new QComboBox(exp);
  shots_filter_->setEditable(true);
  shots_filter_->addItem(QString());
  shots_filter_->addItem("all");
  for (const auto& s : dev_shots()) shots_filter_->addItem(qs(s.substr(0, s.find('_'))));
  shots_filter_->lineEdit()->setPlaceholderText(tr("Any shots"));
  shots_filter_->setMinimumWidth(110);
  base_filter_ = new QComboBox(exp);
  base_filter_->addItem(tr("Any base"), QString());
  text_filter_ = new QLineEdit(exp);
  text_filter_->setPlaceholderText(tr("Search ID, change, run, verdict, session…"));
  text_filter_->setClearButtonEnabled(true);
  filter_row->addWidget(new QLabel(tr("Verdict"), exp));
  filter_row->addWidget(verdict_filter_);
  filter_row->addWidget(new QLabel(tr("Shots"), exp));
  filter_row->addWidget(shots_filter_);
  filter_row->addWidget(new QLabel(tr("Base"), exp));
  filter_row->addWidget(base_filter_);
  filter_row->addWidget(text_filter_, 1);
  count_label_ = new QLabel(exp);
  ui::set_label_tone(count_label_, "muted");
  filter_row->addWidget(count_label_);
  exp_layout->addLayout(filter_row);

  table_splitter_ = new QSplitter(Qt::Vertical, exp);
  table_ = new QTableWidget(table_splitter_);
  table_->setObjectName("researchExperimentTable");
  table_->setColumnCount(static_cast<int>(RowColumn::Count));
  QStringList headers;
  for (int c = 0; c < static_cast<int>(RowColumn::Count); ++c) {
    headers << QString::fromUtf8(row_column_label(static_cast<RowColumn>(c)));
  }
  table_->setHorizontalHeaderLabels(headers);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->setWordWrap(true);
  table_->verticalHeader()->hide();
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  table_->horizontalHeader()->setStretchLastSection(true);
  table_->horizontalHeader()->setSortIndicatorShown(true);
  table_->horizontalHeader()->setSectionsClickable(true);
  table_->setColumnWidth(static_cast<int>(RowColumn::Session), 96);
  table_->setColumnWidth(static_cast<int>(RowColumn::Id), 70);
  table_->setColumnWidth(static_cast<int>(RowColumn::Base), 56);
  table_->setColumnWidth(static_cast<int>(RowColumn::Shots), 90);
  table_->setColumnWidth(static_cast<int>(RowColumn::Change), 320);
  table_->setColumnWidth(static_cast<int>(RowColumn::Dev), 130);
  table_->setColumnWidth(static_cast<int>(RowColumn::Eval), 130);
  table_->setColumnWidth(static_cast<int>(RowColumn::Verdict), 120);
  narrative_ = new QTextBrowser(table_splitter_);
  narrative_->setOpenExternalLinks(false);
  narrative_->setPlaceholderText(tr("Select a row to read its session notes."));
  exp_layout->addWidget(table_splitter_, 1);
  inner_tabs_->addTab(exp, tr("Experiments"));

  connect(table_->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int col) {
    const auto c = static_cast<RowColumn>(col);
    const bool asc = (c == sort_column_ && sorted_by_user_) ? !sort_ascending_
                     : !(c == RowColumn::Dev || c == RowColumn::Eval || c == RowColumn::Session);
    sort_by(c, asc);
  });
  connect(table_, &QTableWidget::cellClicked, this, [this](int row, int col) {
    show_session_narrative(row);
    if (col == static_cast<int>(RowColumn::Run) && row >= 0 &&
        row < static_cast<int>(visible_rows_.size()) && !visible_rows_[row].run.empty()) {
      emit run_activated(qs(visible_rows_[row].run));
    }
  });
  connect(table_, &QTableWidget::currentCellChanged, this,
          [this](int row, int, int, int) { show_session_narrative(row); });

  auto refilter = [this]() {
    if (updating_) return;
    filter_.verdict = verdict_filter_->currentData().toString().toStdString();
    filter_.shots = shots_filter_->currentText().trimmed().toStdString();
    filter_.base = base_filter_->currentData().toString().toStdString();
    filter_.text = text_filter_->text().trimmed().toStdString();
    common::LayoutStore::save_filter_string(kScreenId, "journal_verdict", qs(filter_.verdict));
    common::LayoutStore::save_filter_string(kScreenId, "journal_shots", qs(filter_.shots));
    common::LayoutStore::save_filter_string(kScreenId, "journal_text", qs(filter_.text));
    rebuild_table();
  };
  connect(verdict_filter_, &QComboBox::currentIndexChanged, this, refilter);
  connect(shots_filter_, &QComboBox::currentTextChanged, this, refilter);
  connect(base_filter_, &QComboBox::currentIndexChanged, this, refilter);
  connect(text_filter_, &QLineEdit::textChanged, this, refilter);

  // Sections.
  auto* secs = new QSplitter(Qt::Horizontal, inner_tabs_);
  section_list_ = new QListWidget(secs);
  section_view_ = new QTextBrowser(secs);
  section_view_->setOpenExternalLinks(false);
  secs->setStretchFactor(0, 0);
  secs->setStretchFactor(1, 1);
  secs->setSizes({200, 700});
  inner_tabs_->addTab(secs, tr("Sections"));
  connect(section_list_, &QListWidget::currentRowChanged, this, [this](int) { rebuild_sections(); });

  // Append forms.
  auto* append_scroll = new QScrollArea(inner_tabs_);
  append_scroll->setWidgetResizable(true);
  auto* append = new QWidget(append_scroll);
  auto* append_layout = new QVBoxLayout(append);

  auto* add_box = new QGroupBox(tr("Add result"), append);
  auto* add_form = new QFormLayout(add_box);
  add_session_ = new QComboBox(add_box);
  add_id_ = new QLineEdit(add_box);
  add_id_->setObjectName("researchAddId");
  add_id_->setPlaceholderText(tr("unique ID, e.g. g_cfg30b"));
  add_base_ = new QLineEdit(add_box);
  add_base_->setPlaceholderText(tr("ID or name of the config the change applies to, e.g. c3"));
  add_shots_ = new QLineEdit(add_box);
  add_shots_->setPlaceholderText(tr("all, or a comma list (dev4, dev5)"));
  add_change_ = new QLineEdit(add_box);
  add_change_->setPlaceholderText(tr("one atomic change, e.g. `cfg` 5.0 → 3.0"));
  add_dev_ = new QLineEdit(add_box);
  add_dev_->setPlaceholderText(tr("0.7546 (−0.0003) — blank = —"));
  add_eval_ = new QLineEdit(add_box);
  add_eval_->setPlaceholderText(tr("0.6868 (+0.0200) — blank = —"));
  add_verdict_ = new QComboBox(add_box);
  add_verdict_->setObjectName("researchAddVerdict");
  for (const auto& v : allowed_verdicts()) {
    if (v == "locked") {
      add_verdict_->addItem(tr("locked — overseer decides"), qs(v));
    } else {
      add_verdict_->addItem(qs(v), qs(v));
    }
  }
  add_verdict_->setCurrentIndex(add_verdict_->findData(QStringLiteral("pending")));
  locked_note_ = new QLabel(
      tr("Overseer decides: only Overseer Cross turns a candidate into locked."), add_box);
  ui::set_label_tone(locked_note_, "warn");
  locked_note_->setWordWrap(true);
  locked_note_->hide();
  connect(add_verdict_, &QComboBox::currentIndexChanged, this, [this](int) {
    locked_note_->setVisible(add_verdict_->currentData().toString() == "locked");
  });
  add_run_ = new QLineEdit(add_box);
  add_run_->setPlaceholderText(tr("run folder, e.g. _agent_claude_g_cfg30b"));
  add_submit_ = new QPushButton(tr("Append row"), add_box);
  add_submit_->setObjectName("researchAppendRow");
  add_message_ = new QLabel(add_box);
  add_message_->setWordWrap(true);
  add_message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  add_message_->hide();
  add_form->addRow(tr("Session"), add_session_);
  add_form->addRow(tr("ID"), add_id_);
  add_form->addRow(tr("Base"), add_base_);
  add_form->addRow(tr("Shots"), add_shots_);
  add_form->addRow(tr("Change"), add_change_);
  add_form->addRow(tr("DEV"), add_dev_);
  add_form->addRow(tr("EVAL"), add_eval_);
  add_form->addRow(tr("Verdict"), add_verdict_);
  add_form->addRow(QString(), locked_note_);
  add_form->addRow(tr("Run"), add_run_);
  // The buttons stay as wide as their text: in large text the form is wider than the window.
  auto* add_row = new QHBoxLayout();
  add_row->addWidget(add_submit_);
  add_row->addStretch(1);
  add_form->addRow(QString(), add_row);
  add_form->addRow(QString(), add_message_);
  append_layout->addWidget(add_box);
  connect(add_submit_, &QPushButton::clicked, this, &JournalsPanel::submit_add_result);

  auto* sess_box = new QGroupBox(tr("New session"), append);
  auto* sess_form = new QFormLayout(sess_box);
  sess_date_ = new QDateEdit(QDate::currentDate(), sess_box);
  sess_date_->setDisplayFormat("yyyy-MM-dd");
  sess_date_->setCalendarPopup(true);
  sess_title_ = new QLineEdit(sess_box);
  sess_title_->setPlaceholderText(tr("short title, e.g. Seed re-check on c3 (Claude Cross)"));
  sess_narrative_ = new QPlainTextEdit(sess_box);
  sess_narrative_->setPlaceholderText(tr("A few lines of narrative (markdown)."));
  sess_narrative_->setMaximumHeight(120);
  sess_submit_ = new QPushButton(tr("Insert session at the top of the log"), sess_box);
  sess_submit_->setObjectName("researchInsertSession");
  sess_message_ = new QLabel(sess_box);
  sess_message_->setWordWrap(true);
  sess_message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  sess_message_->hide();
  sess_form->addRow(tr("Date"), sess_date_);
  sess_form->addRow(tr("Title"), sess_title_);
  sess_form->addRow(tr("Narrative"), sess_narrative_);
  auto* sess_row = new QHBoxLayout();
  sess_row->addWidget(sess_submit_);
  sess_row->addStretch(1);
  sess_form->addRow(QString(), sess_row);
  sess_form->addRow(QString(), sess_message_);
  append_layout->addWidget(sess_box);
  append_layout->addStretch(1);
  connect(sess_submit_, &QPushButton::clicked, this, &JournalsPanel::submit_new_session);
  append_scroll->setWidget(append);
  inner_tabs_->addTab(append_scroll, tr("Append"));

  splitter_->setStretchFactor(0, 0);
  splitter_->setStretchFactor(1, 1);
  common::LayoutStore::bind_splitter(kScreenId, "journals", splitter_, {240, 960});
  common::LayoutStore::bind_splitter(kScreenId, "journal_table", table_splitter_, {420, 160});

  // Restore persisted filters.
  {
    QSignalBlocker b1(verdict_filter_);
    QSignalBlocker b2(shots_filter_);
    QSignalBlocker b3(text_filter_);
    filter_.verdict =
        common::LayoutStore::load_filter_string(kScreenId, "journal_verdict").toStdString();
    filter_.shots = common::LayoutStore::load_filter_string(kScreenId, "journal_shots").toStdString();
    filter_.text = common::LayoutStore::load_filter_string(kScreenId, "journal_text").toStdString();
    if (int i = verdict_filter_->findData(qs(filter_.verdict)); i >= 0) {
      verdict_filter_->setCurrentIndex(i);
    }
    shots_filter_->setCurrentText(qs(filter_.shots));
    text_filter_->setText(qs(filter_.text));
  }
  rebuild_table();
}

void JournalsPanel::reset_layout_state() {
  splitter_->setSizes({240, 960});
  table_splitter_->setSizes({420, 160});
  set_filter(RowFilter{});
  sorted_by_user_ = false;
  sort_column_ = RowColumn::Session;
  sort_ascending_ = false;
  rebuild_table();
}

void JournalsPanel::reload() {
  if (!client_) return;
  status_strip_->set_loading(tr("Loading research journals…"));
  client_->get("/research/journals", this, [this](const HttpResult& r) {
    if (!r.ok) {
      status_strip_->set_error(tr("Could not load journals: %1").arg(r.error));
      emit status_message(r.error);
      return;
    }
    std::vector<JournalSummary> list;
    std::string err;
    if (!parse_journals_json(r.body_str(), list, &err)) {
      status_strip_->set_error(tr("Journal list is malformed: %1").arg(qs(err)));
      return;
    }
    set_journals(list);
  });
}

void JournalsPanel::set_journals(const std::vector<JournalSummary>& journals) {
  journals_ = journals;
  if (journals_.empty()) {
    status_strip_->set_empty(tr("No research journals yet"),
                             tr("Journals live in docs/design/journals/ and docs/moon/research/ (see the journal README for "
                                "the format)."));
  } else {
    status_strip_->settle();
  }
  rebuild_list();
  emit journals_loaded(static_cast<int>(journals_.size()));
  // Keep the current journal if it still exists, else open the first.
  std::string want = selected_id_;
  bool found = false;
  for (const auto& j : journals_) found = found || j.id == want;
  if (!found && !journals_.empty()) want = journals_.front().id;
  if (!want.empty() && found) {
    selected_id_ = want;
    load_detail(want);  // refresh
  } else if (!want.empty()) {
    select_journal(qs(want));
  }
}

void JournalsPanel::rebuild_list() {
  updating_ = true;
  journal_list_->clear();
  int select_row = -1;
  for (size_t i = 0; i < journals_.size(); ++i) {
    const auto& j = journals_[i];
    auto* item = new QListWidgetItem(journal_list_);
    item->setData(kRoleId, qs(j.id));
    item->setToolTip(qs(j.path));
    auto* w = new QWidget(journal_list_);
    auto* v = new QVBoxLayout(w);
    ui::theme_gaps(w, v, "space_xxs", {"space_sm", "space_xs"});
    auto* title = new QLabel(qs(j.title.empty() ? j.id : j.title), w);
    title->setWordWrap(true);
    QFont tf = title->font();
    tf.setBold(true);
    title->setFont(tf);
    v->addWidget(title);
    auto* chips = new QHBoxLayout();
    ui::theme_gaps(w, chips, "space_xs");
    auto* status = new QLabel(qs(j.status.empty() ? std::string("unknown") : j.status), w);
    status->setObjectName("researchStatusChip");
    ui::set_chip_tone(status, status_tone_token(journal_status_tone(j.status)));
    chips->addWidget(status);
    if (!j.pipeline.empty()) {
      auto* pipe = new QLabel(qs(j.pipeline), w);
      ui::set_chip_tone(pipe, status_tone_token(StatusTone::Other));
      chips->addWidget(pipe);
    }
    if (j.errors > 0) {
      auto* errs = new QLabel(tr("%n parse error(s)", nullptr, j.errors), w);
      ui::set_chip_tone(errs, "error");
      chips->addWidget(errs);
    }
    chips->addStretch(1);
    v->addLayout(chips);
    auto* meta = new QLabel(tr("%n row(s) · updated %1", nullptr, j.rows).arg(qs(j.updated)), w);
    ui::set_caption(meta, "muted");
    v->addWidget(meta);
    item->setSizeHint(w->sizeHint());
    journal_list_->setItemWidget(item, w);
    if (j.id == selected_id_) select_row = static_cast<int>(i);
  }
  if (select_row >= 0) journal_list_->setCurrentRow(select_row);
  updating_ = false;
}

bool JournalsPanel::select_journal(const QString& id) {
  for (int i = 0; i < journal_list_->count(); ++i) {
    if (journal_list_->item(i)->data(kRoleId).toString() == id) {
      selected_id_ = id.toStdString();
      {
        QSignalBlocker block(journal_list_);
        journal_list_->setCurrentRow(i);
      }
      load_detail(selected_id_);
      return true;
    }
  }
  // Not listed (yet): remember it and fetch directly.
  selected_id_ = id.toStdString();
  if (!selected_id_.empty()) load_detail(selected_id_);
  return false;
}

void JournalsPanel::load_detail(const std::string& id) {
  if (!client_ || id.empty()) return;
  status_strip_->set_loading(tr("Loading journal %1…").arg(qs(id)));
  const QString path = "/research/journals/" + qs(url_encode_component(id));
  client_->get(path, this, [this, id](const HttpResult& r) {
    if (id != selected_id_) return;  // stale
    if (!r.ok) {
      status_strip_->set_error(tr("Could not load journal %1: %2").arg(qs(id), r.error));
      return;
    }
    JournalDetail d;
    std::string err;
    if (!parse_journal_detail_json(r.body_str(), d, &err)) {
      status_strip_->set_error(tr("Journal %1 is malformed: %2").arg(qs(id), qs(err)));
      return;
    }
    if (d.id.empty()) d.id = id;
    status_strip_->settle();
    const bool open_briefing = detail_.id != id || inner_tabs_->currentWidget() == briefing_;
    const auto data = QJsonDocument::fromJson(r.body).object().value("briefing");
    set_journal_detail(d);
    if (data.isObject()) {
      briefing_ = make_paper_briefing(data.toObject(), qs(id), client_, inner_tabs_);
      inner_tabs_->addTab(briefing_, tr("Paper briefing"));
      if (open_briefing) inner_tabs_->setCurrentWidget(briefing_);
    }
  });
}

}  // namespace rp::dashboard::research
