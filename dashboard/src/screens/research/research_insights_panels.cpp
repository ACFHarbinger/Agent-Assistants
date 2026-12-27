#include "research_insights_panels.hpp"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include "research_net.hpp"
#include "research_insights_panels_detail.hpp"
#include "ui/theme/theme_metrics.hpp"




namespace rp::dashboard::research {
using namespace detail_research_insights_panels;



// ---------------------------------------------------------------------------
// LineageView
// ---------------------------------------------------------------------------

LineageView::LineageView(QWidget* parent) : QWidget(parent) {
  setObjectName("researchLineageView");
  auto* v = new QVBoxLayout(this);
  ui::theme_gaps(this, v, nullptr, {"0", "space_xs", "0", "0"});
  summary_ = new QLabel(tr("Loading lineage…"), this);
  summary_->setWordWrap(true);
  ui::set_label_tone(summary_, "muted");
  v->addWidget(summary_);
  tree_ = new QTreeWidget(this);
  tree_->setObjectName("researchLineageTree");
  tree_->setColumnCount(6);
  tree_->setHeaderLabels(
      {tr("Run"), tr("Change"), tr("DEV (Δ base)"), tr("EVAL (Δ base)"), tr("Verdict"), tr("Noise")});
  tree_->setUniformRowHeights(true);
  tree_->setAlternatingRowColors(false);
  tree_->setExpandsOnDoubleClick(true);
  tree_->header()->setSectionResizeMode(QHeaderView::Interactive);
  tree_->header()->setStretchLastSection(false);
  tree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
  tree_->setColumnWidth(0, 230);
  tree_->setColumnWidth(2, 120);
  tree_->setColumnWidth(3, 120);
  tree_->setColumnWidth(4, 90);
  tree_->setColumnWidth(5, 60);
  // Shown right after the run name, so a narrow pane does not cut it off.
  tree_->header()->moveSection(5, 1);
  tree_->headerItem()->setToolTip(5, tr("Is the delta outside the noise floor? real / noise / mixed "
                                        "(significance.json). Deltas inside the floor are not coloured."));
  v->addWidget(tree_, 1);
  auto* legend = new QLabel(this);
  legend->setObjectName("researchLineageLegend");
  QStringList parts;
  for (const char* verdict : {"locked", "keep", "candidate", "drop", "pending", "superseded", "invalid"}) {
    parts << QStringLiteral("<span style='color:@%1'>■</span> %2")
                 .arg(QString::fromLatin1(verdict_token(verdict)), QString::fromLatin1(verdict));
  }
  ui::set_themed_html(
      legend, parts.join("&nbsp;&nbsp;") + tr("&nbsp;&nbsp;· <i>italic</i> = base taken from the journal"));
  legend->setWordWrap(true);
  ui::set_caption(legend, "muted");
  v->addWidget(legend);
  connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, int) {
    if (item) emit run_activated(item->data(0, kRoleName).toString());
  });
}

void LineageView::set_error(const QString& text) {
  summary_->setText(text);
  ui::set_label_tone(summary_, "error");
}

void LineageView::set_nodes(const std::vector<LineageNode>& nodes) {
  nodes_ = nodes;
  const QString selected = tree_->currentItem() ? tree_->currentItem()->data(0, kRoleName).toString()
                                                : QString();
  tree_->clear();
  std::vector<QTreeWidgetItem*> items(nodes_.size(), nullptr);
  int roots = 0;
  int via_journal = 0;
  for (const auto& row : lineage_order(nodes_)) {
    const LineageNode& n = nodes_[row.node];
    QTreeWidgetItem* parent_item = nullptr;
    if (row.depth > 0) {
      for (size_t i = 0; i < nodes_.size(); ++i) {
        if (nodes_[i].name == n.parent) {
          parent_item = items[i];
          break;
        }
      }
    }
    auto* item = parent_item ? new QTreeWidgetItem(parent_item) : new QTreeWidgetItem(tree_);
    items[row.node] = item;
    if (!parent_item) ++roots;
    if (n.parent_via == "journal") ++via_journal;
    item->setData(0, kRoleName, qs(n.name));
    QString label = short_name(n.name);
    if (row.children > 0) label += QStringLiteral("  (%1)").arg(row.children);
    item->setText(0, label);
    QString tip = qs(n.name);
    if (!n.parent.empty()) {
      tip += "\n" + (n.parent_via == "journal"
                         ? tr("parent %1 (from the journal's Base cell “%2”)").arg(qs(n.parent), qs(n.base_label))
                         : tr("parent %1 (recorded base)").arg(qs(n.parent)));
    } else if (!n.base_label.empty()) {
      tip += "\n" + tr("base “%1” is not a run in this root").arg(qs(n.base_label));
    }
    item->setToolTip(0, tip);
    if (n.parent_via == "journal") {
      QFont f = item->font(0);
      f.setItalic(true);
      item->setFont(0, f);
    }
    QString change = qs(n.change).simplified();
    item->setText(1, change);
    item->setToolTip(1, qs(n.change));
    item->setText(2, split_text(n.dev));
    item->setToolTip(2, delta_tip(n.dev, n));
    item->setText(3, split_text(n.eval));
    item->setToolTip(3, delta_tip(n.eval, n));
    // A delta inside the noise floor is not a win or a loss: it keeps the default colour.
    ui::set_item_tone(tree_, item, 2, delta_tone_token(noise_aware_tone(n.dev.delta, n.sig_dev)));
    ui::set_item_tone(tree_, item, 3, delta_tone_token(noise_aware_tone(n.eval.delta, n.sig_eval)));
    item->setText(5, qs(sig_chip_text(n.sig)));
    item->setToolTip(5, sig_cell_tip(n));
    item->setTextAlignment(5, Qt::AlignCenter);
    ui::set_item_tone(tree_, item, 5, sig_chip_token(n.sig));
    if (slot_compare(n) == SlotCompare::Mismatch) {
      item->setToolTip(0, item->toolTip(0) + "\n⚠ " + slot_cell_tip(n));
    } else if (n.slot.known) {
      item->setToolTip(0, item->toolTip(0) + "\n" + slot_cell_tip(n));
    }
    item->setText(4, n.verdict.empty() ? QString() : qs(n.verdict));
    if (!n.verdict.empty()) {
      item->setToolTip(4, tr("%1 · row %2 in %3").arg(qs(n.verdict_text), qs(n.row_id), qs(n.journal)));
    }
    const char* verdict = verdict_token(n.verdict);
    if (*verdict) {
      ui::set_item_tone(tree_, item, 4, verdict);
      QFont f = item->font(4);
      f.setBold(true);
      item->setFont(4, f);
      for (int c = 0; c < tree_->columnCount(); ++c) ui::set_item_tint(tree_, item, c, verdict);
    }
    if (seed_class(n) == SeedClass::Other) {
      item->setText(0, label + QStringLiteral("  ·  seeds ") + qs(seeds_text(n)));
    }
  }
  tree_->expandAll();
  ui::set_label_tone(summary_, "muted");
  summary_->setText(nodes_.empty() ? tr("No runs.")
                                   : tr("%1 runs in %2 trees · %3 links resolved through the journal")
                                         .arg(nodes_.size())
                                         .arg(roots)
                                         .arg(via_journal));
  if (!selected.isEmpty()) mark_selected(selected);
}

QTreeWidgetItem* LineageView::item_for(const QString& run) const {
  for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
    if ((*it)->data(0, kRoleName).toString() == run) return *it;
  }
  return nullptr;
}

void LineageView::mark_selected(const QString& run) {
  QTreeWidgetItem* item = item_for(run);
  if (!item) return;
  QSignalBlocker b(tree_);
  tree_->setCurrentItem(item);
  tree_->scrollToItem(item);
}

// ---------------------------------------------------------------------------
// LeaderboardView
// ---------------------------------------------------------------------------

LeaderboardView::LeaderboardView(QWidget* parent) : QWidget(parent) {
  setObjectName("researchLeaderboard");
  auto* v = new QVBoxLayout(this);
  ui::theme_gaps(this, v, nullptr, {"0", "space_xs", "0", "0"});
  auto* filters = new QHBoxLayout();
  text_ = new QLineEdit(this);
  text_->setPlaceholderText(tr("Filter runs…"));
  text_->setClearButtonEnabled(true);
  agent_ = new QComboBox(this);
  agent_->setObjectName("researchBoardAgent");
  verdict_ = new QComboBox(this);
  verdict_->setObjectName("researchBoardVerdict");
  seeds_ = new QComboBox(this);
  seeds_->setObjectName("researchBoardSeeds");
  seeds_->addItem(tr("Any seeds"), 0);
  seeds_->addItem(tr("Only 101/202"), 1);
  seeds_->addItem(tr("Other seeds"), 2);
  seeds_->setToolTip(tr("Runs scored on seeds other than 101/202 are not comparable 1:1"));
  sig_ = new QComboBox(this);
  sig_->setObjectName("researchBoardSig");
  sig_->addItem(tr("Any noise label"), QString());
  for (const auto& choice : sig_filter_choices()) {
    sig_->addItem(choice == "(none)" ? tr("(not analysed)") : qs(choice), qs(choice));
  }
  sig_->setToolTip(tr("real = the delta clears the noise floor · noise = inside it · mixed = one split of each"));
  filters->addWidget(text_, 1);
  filters->addWidget(agent_);
  filters->addWidget(verdict_);
  filters->addWidget(seeds_);
  filters->addWidget(sig_);
  v->addLayout(filters);

  table_ = new QTableWidget(this);
  table_->setObjectName("researchLeaderboardTable");
  table_->setColumnCount(static_cast<int>(BoardColumn::Count));
  QStringList headers;
  for (int c = 0; c < static_cast<int>(BoardColumn::Count); ++c) {
    headers << tr(board_column_label(static_cast<BoardColumn>(c)));
  }
  table_->setHorizontalHeaderLabels(headers);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setSelectionMode(QAbstractItemView::SingleSelection);
  table_->verticalHeader()->setDefaultSectionSize(22);
  table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  // Shown right after the run name, so the verdict on the numbers is not scrolled away.
  // The logical columns (BoardColumn) keep their numbers.
  table_->horizontalHeader()->moveSection(static_cast<int>(BoardColumn::Sig), 1);
  table_->horizontalHeader()->moveSection(static_cast<int>(BoardColumn::Slot), 2);
  table_->horizontalHeader()->setSortIndicatorShown(true);
  table_->horizontalHeader()->setSectionsClickable(true);
  v->addWidget(table_, 1);
  count_ = new QLabel(this);
  ui::set_label_tone(count_, "muted");
  v->addWidget(count_);

  connect(table_->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int section) {
    const auto col = static_cast<BoardColumn>(section);
    const bool numeric = col == BoardColumn::Dev || col == BoardColumn::Eval || col == BoardColumn::DevDelta ||
                         col == BoardColumn::EvalDelta;
    sort_by(col, col == sort_column_ ? !sort_ascending_ : !numeric);
  });
  connect(table_, &QTableWidget::cellClicked, this, [this](int row, int) {
    if (auto* item = table_->item(row, 0)) emit run_activated(item->data(kRoleName).toString());
  });
  auto refilter = [this]() {
    if (updating_) return;
    filter_.text = text_->text().trimmed().toStdString();
    filter_.agent = agent_->currentData().toString().toStdString();
    filter_.verdict = verdict_->currentData().toString().toStdString();
    const int s = seeds_->currentData().toInt();
    filter_.seeds = s == 1   ? LeaderboardFilter::Seeds::StandardOnly
                    : s == 2 ? LeaderboardFilter::Seeds::OtherOnly
                             : LeaderboardFilter::Seeds::Any;
    filter_.sig = sig_->currentData().toString().toStdString();
    rebuild();
  };
  connect(text_, &QLineEdit::textChanged, this, refilter);
  connect(agent_, &QComboBox::currentIndexChanged, this, refilter);
  connect(verdict_, &QComboBox::currentIndexChanged, this, refilter);
  connect(seeds_, &QComboBox::currentIndexChanged, this, refilter);
  connect(sig_, &QComboBox::currentIndexChanged, this, refilter);
  rebuild_choices();
}

void LeaderboardView::rebuild_choices() {
  updating_ = true;
  agent_->clear();
  agent_->addItem(tr("All agents"), QString());
  for (const auto& a : lineage_agents(nodes_)) {
    agent_->addItem(a == "(other)" ? tr("(no agent)") : qs(a), qs(a));
  }
  agent_->setCurrentIndex(std::max(0, agent_->findData(qs(filter_.agent))));
  verdict_->clear();
  verdict_->addItem(tr("Any verdict"), QString());
  for (const auto& v : lineage_verdicts(nodes_)) {
    verdict_->addItem(v == "(none)" ? tr("(not in a journal)") : qs(v), qs(v));
  }
  verdict_->setCurrentIndex(std::max(0, verdict_->findData(qs(filter_.verdict))));
  const int s = filter_.seeds == LeaderboardFilter::Seeds::StandardOnly ? 1
                : filter_.seeds == LeaderboardFilter::Seeds::OtherOnly  ? 2
                                                                         : 0;
  seeds_->setCurrentIndex(seeds_->findData(s));
  sig_->setCurrentIndex(std::max(0, sig_->findData(qs(filter_.sig))));
  text_->setText(qs(filter_.text));
  updating_ = false;
}

void LeaderboardView::set_nodes(const std::vector<LineageNode>& nodes) {
  nodes_ = nodes;
  rebuild_choices();
  rebuild();
}

void LeaderboardView::set_filter(const LeaderboardFilter& filter) {
  filter_ = filter;
  rebuild_choices();
  rebuild();
}

void LeaderboardView::sort_by(BoardColumn column, bool ascending) {
  sort_column_ = column;
  sort_ascending_ = ascending;
  rebuild();
}

void LeaderboardView::rebuild() {
  visible_ = leaderboard(nodes_, filter_);
  sort_leaderboard(visible_, sort_column_, sort_ascending_);
  table_->horizontalHeader()->setSortIndicator(static_cast<int>(sort_column_),
                                               sort_ascending_ ? Qt::AscendingOrder : Qt::DescendingOrder);
  table_->setRowCount(static_cast<int>(visible_.size()));
  for (int i = 0; i < static_cast<int>(visible_.size()); ++i) {
    const auto& n = visible_[i];
    auto set = [&](BoardColumn col, const QString& text, const QString& tip = QString()) {
      auto* item = new QTableWidgetItem(text);
      if (!tip.isEmpty()) item->setToolTip(tip);
      if (col != BoardColumn::Run) item->setTextAlignment(Qt::AlignCenter);
      table_->setItem(i, static_cast<int>(col), item);
      return item;
    };
    auto* name = set(BoardColumn::Run, short_name(n.name), qs(n.name) + "\n" + qs(n.change));
    name->setData(kRoleName, qs(n.name));
    set(BoardColumn::Agent, qs(lineage_agent(n)));
    set(BoardColumn::Dev, n.dev.present ? qs(format_score(n.dev.value)) : QStringLiteral("—"));
    auto* dd = set(BoardColumn::DevDelta, delta_text(n.dev), delta_tip(n.dev, n));
    set(BoardColumn::Eval, n.eval.present ? qs(format_score(n.eval.value)) : QStringLiteral("—"));
    auto* ed = set(BoardColumn::EvalDelta, delta_text(n.eval), delta_tip(n.eval, n));
    // Deltas inside the noise floor are not coloured as wins or losses.
    const DeltaTone dt = noise_aware_tone(n.dev.present ? n.dev.delta : std::nullopt, n.sig_dev);
    const DeltaTone et = noise_aware_tone(n.eval.present ? n.eval.delta : std::nullopt, n.sig_eval);
    ui::set_item_tone(table_, dd, delta_tone_token(dt));
    ui::set_item_tone(table_, ed, delta_tone_token(et));
    if (n.sig_dev == SigLabel::Noise && n.dev.delta) dd->setToolTip(dd->toolTip() + "\n" + tr("Within noise: not coloured."));
    if (n.sig_eval == SigLabel::Noise && n.eval.delta) ed->setToolTip(ed->toolTip() + "\n" + tr("Within noise: not coloured."));
    auto* sig = set(BoardColumn::Sig, qs(sig_chip_text(n.sig)), sig_cell_tip(n));
    if (*sig_chip_token(n.sig)) {
      ui::set_item_tone(table_, sig, sig_chip_token(n.sig));
      QFont f = sig->font();
      f.setBold(true);
      sig->setFont(f);
    }
    auto* slot = set(BoardColumn::Slot, slot_cell_text(n), slot_cell_tip(n));
    if (slot_compare(n) == SlotCompare::Mismatch) ui::set_item_tone(table_, slot, "warn");
    else if (!n.slot.known) ui::set_item_tone(table_, slot, "muted");
    auto* seeds = set(BoardColumn::Seeds, qs(seeds_text(n)), seeds_tip(n));
    if (seed_class(n) == SeedClass::Other) {
      ui::set_item_tone(table_, seeds, "warn");
      QFont f = seeds->font();
      f.setBold(true);
      seeds->setFont(f);
    } else if (seed_class(n) == SeedClass::Unknown) {
      ui::set_item_tone(table_, seeds, "muted");
    }
    auto* verdict = set(BoardColumn::Verdict, qs(n.verdict),
                        n.verdict.empty() ? QString() : qs(n.verdict_text + "  (" + n.row_id + ")"));
    if (const char* token = verdict_token(n.verdict); *token) {
      ui::set_item_tone(table_, verdict, token);
      for (int c = 0; c < static_cast<int>(BoardColumn::Count); ++c) ui::set_item_tint(table_, table_->item(i, c), token);
    }
  }
  int other = 0;
  for (const auto& n : visible_) other += seed_class(n) == SeedClass::Other ? 1 : 0;
  QString text = visible_.size() == nodes_.size()
                     ? tr("%n run(s)", nullptr, static_cast<int>(nodes_.size()))
                     : tr("%1 of %2 runs").arg(visible_.size()).arg(nodes_.size());
  if (other > 0) text += tr(" · %n on other seeds (amber)", nullptr, other);
  count_->setText(text);
}

// ---------------------------------------------------------------------------
// QueueWatcher
// ---------------------------------------------------------------------------

static constexpr int kQueueTitleWidth = 90;

QueueWatcher::QueueWatcher(ResearchClient* client, QWidget* parent) : QWidget(parent), client_(client) {
  setObjectName("researchQueueWatcher");
  auto* v = new QVBoxLayout(this);
  ui::theme_gaps(this, v, nullptr, {"0", "space_xs", "0", "0"});
  auto make_row = [this, v](const QString& title, QLabel*& value) {
    auto* h = new QHBoxLayout();
    ui::theme_gaps(this, h, "space_sm");
    auto* t = new QLabel(title, this);
    QFont f = t->font();
    f.setBold(true);
    t->setFont(f);
    t->setMinimumWidth(kQueueTitleWidth);
    h->addWidget(t);
    value = new QLabel(tr("…"), this);
    value->setWordWrap(true);
    value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    h->addWidget(value, 1);
    v->addLayout(h);
  };
  make_row(tr("GPU slots"), gpu_);
  // One line per slot of the pool, filled from GET /research/gpu-lock.
  slots_layout_ = new QVBoxLayout();
  ui::theme_gaps(this, slots_layout_, "1");
  slots_layout_->setObjectName(QStringLiteral("queueSlotsUnderValues"));
  // The slots start where the values of the rows do: past the title and the gap after it.
  const auto slot_margins = [this] {
    slots_layout_->setContentsMargins(kQueueTitleWidth + ui::theme_gap(this, "space_sm"), 0, 0,
                                      ui::theme_gap(this, "space_xxs"));
  };
  slot_margins();
  ui::follow_theme(this, QStringLiteral("queueSlotMargins"), slot_margins);
  v->addLayout(slots_layout_);
  make_row(tr("ComfyUI"), comfy_);
  make_row(tr("Launcher"), launcher_);
  jobs_ = new QTableWidget(this);
  jobs_->setObjectName("researchQueueJobs");
  jobs_->setColumnCount(5);
  jobs_->setHorizontalHeaderLabels({tr("Run"), tr("Status"), tr("Elapsed"), tr("Result"), tr("Slot")});
  jobs_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  jobs_->setSelectionBehavior(QAbstractItemView::SelectRows);
  jobs_->setSelectionMode(QAbstractItemView::SingleSelection);
  jobs_->verticalHeader()->hide();
  jobs_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  jobs_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  v->addWidget(jobs_, 1);
  auto* bottom = new QHBoxLayout();
  auto* hint = new QLabel(tr("Refreshes every 2 s while this view is open."), this);
  ui::set_caption(hint, "muted");
  bottom->addWidget(hint, 1);
  cancel_ = new QPushButton(tr("Cancel job"), this);
  cancel_->setObjectName("researchQueueCancel");
  cancel_->setEnabled(false);
  bottom->addWidget(cancel_);
  v->addLayout(bottom);

  timer_ = new QTimer(this);
  timer_->setInterval(kPollMs);
  connect(timer_, &QTimer::timeout, this, &QueueWatcher::poll);
  connect(cancel_, &QPushButton::clicked, this, &QueueWatcher::cancel_selected);
  connect(jobs_, &QTableWidget::itemSelectionChanged, this, &QueueWatcher::update_cancel);
  connect(jobs_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
    if (row >= 0 && row < static_cast<int>(jobs_data_.size())) emit run_activated(qs(jobs_data_[row].name));
  });
}

bool QueueWatcher::is_polling() const { return timer_->isActive(); }
int QueueWatcher::poll_interval_ms() const { return timer_->interval(); }
QString QueueWatcher::comfy_text() const { return comfy_->text(); }
QString QueueWatcher::gpu_text() const { return gpu_->text(); }

QStringList QueueWatcher::slot_texts() const {
  QStringList out;
  for (const auto& s : slots_) out << qs(s.text);
  return out;
}

}  // namespace rp::dashboard::research
