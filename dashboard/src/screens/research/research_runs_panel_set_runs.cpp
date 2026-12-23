#include "research_runs_panel.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "research_insights_panels.hpp"
#include "research_net.hpp"
#include "research_runs_panel_detail.hpp"





namespace rp::dashboard::research {
using namespace detail_research_runs_panel;


void RunsPanel::set_runs(const std::vector<RunSummary>& runs) {
  runs_ = runs;
  sort_runs_newest_first(runs_);
  if (runs_.empty()) {
    status_strip_->set_empty(tr("No experiment runs found"),
                             tr("Runs live under the research runs root "
                                "(ROGUE_PLAY_RESEARCH_RUNS). Launch one with “Launch experiment…”."));
  } else {
    status_strip_->settle();
  }
  // Agent combo.
  updating_ = true;
  const QString want_agent = qs(filter_.agent);
  agent_->clear();
  agent_->addItem(tr("All agents"), QString());
  for (const auto& a : run_agents(runs_)) {
    agent_->addItem(a == "(other)" ? tr("(no agent)") : qs(a), qs(a));
  }
  const int ai = agent_->findData(want_agent);
  agent_->setCurrentIndex(ai >= 0 ? ai : 0);
  if (ai < 0) filter_.agent.clear();
  // Compare combo.
  const QString want_cmp = qs(compare_name_);
  compare_combo_->clear();
  compare_combo_->addItem(tr("— base images —"), QString());
  for (const auto& r : runs_) compare_combo_->addItem(qs(r.name), qs(r.name));
  const int ci = compare_combo_->findData(want_cmp);
  compare_combo_->setCurrentIndex(ci >= 0 ? ci : 0);
  updating_ = false;

  rebuild_run_table();
  emit runs_loaded(static_cast<int>(runs_.size()));
  if (!pending_select_.empty()) {
    const std::string p = pending_select_;
    pending_select_.clear();
    select_run(qs(p));
  } else if (!selected_.empty()) {
    load_detail(selected_, false);
  }
}

void RunsPanel::set_filter(const RunFilter& filter) {
  updating_ = true;
  filter_ = filter;
  search_->setText(qs(filter.text));
  agent_->setCurrentIndex(std::max(0, agent_->findData(qs(filter.agent))));
  sig_filter_->setCurrentIndex(std::max(0, sig_filter_->findData(qs(filter.sig))));
  updating_ = false;
  rebuild_run_table();
}

void RunsPanel::rebuild_run_table() {
  visible_ = filter_runs(runs_, filter_);
  updating_ = true;
  run_table_->setRowCount(static_cast<int>(visible_.size()));
  int select_row = -1;
  for (int i = 0; i < static_cast<int>(visible_.size()); ++i) {
    const auto& r = visible_[i];
    auto set = [&](int col, const QString& text, const QString& tip = QString()) {
      auto* item = new QTableWidgetItem(text);
      if (!tip.isEmpty()) item->setToolTip(tip);
      run_table_->setItem(i, col, item);
      return item;
    };
    auto* name = set(0, qs(r.name), qs(r.name));
    name->setData(kRoleName, qs(r.name));
    const std::string agent = run_agent_of(r);
    set(1, qs(agent));
    set(2, qs(r.change), qs(r.change) + (r.base.empty() ? QString() : "\nbase: " + qs(r.base)));
    auto* dev = set(3, triple_text(r.dev));
    auto* ev = set(4, triple_text(r.eval));
    // A delta inside the noise floor is not a win or a loss: no colour.
    ui::set_item_tone(run_table_, dev, delta_tone_token(noise_aware_tone(r.dev.delta, r.sig_dev)));
    ui::set_item_tone(run_table_, ev, delta_tone_token(noise_aware_tone(r.eval.delta, r.sig_eval)));
    if (r.sig_dev == SigLabel::Noise && r.dev.delta) dev->setToolTip(tr("DEV delta is within noise: not coloured"));
    if (r.sig_eval == SigLabel::Noise && r.eval.delta) ev->setToolTip(tr("EVAL delta is within noise: not coloured"));
    auto* chip = set(NoiseColumn, qs(sig_chip_text(r.sig)), qs(sig_chip_tip(r.sig, r.sig_dev, r.sig_eval)));
    chip->setTextAlignment(Qt::AlignCenter);
    if (*sig_chip_token(r.sig)) {
      ui::set_item_tone(run_table_, chip, sig_chip_token(r.sig));
      QFont cf = chip->font();
      cf.setBold(true);
      chip->setFont(cf);
    }
    const SlotCompare slot_cmp = slot_compare(r);
    QString slot_why = qs(slot_tip(r.slot));
    if (slot_cmp == SlotCompare::Mismatch) {
      slot_why += "\n" + tr("Base from another or an unknown slot, not rebased: a small delta can be the "
                            "render-state offset, not the change.");
    } else if (slot_cmp == SlotCompare::Rebased) {
      slot_why += "\n" + tr("Compared against a re-render of the base on this slot (%1).").arg(qs(r.base_rebased));
    }
    auto* slot = set(SlotColumn, slot_cell(r.slot, slot_cmp), slot_why);
    slot->setTextAlignment(Qt::AlignCenter);
    if (slot_cmp == SlotCompare::Mismatch) ui::set_item_tone(run_table_, slot, "warn");
    else if (!r.slot.known) ui::set_item_tone(run_table_, slot, "muted");
    set(5, QString::number(r.n_images));
    auto* t1 = set(6, QStringLiteral("%1/%2").arg(r.t1_checked).arg(r.t1_total),
                    tr("T1 checked %1 of %2 images").arg(r.t1_checked).arg(r.t1_total));
    if (r.t1_checked < r.t1_total) ui::set_item_tone(run_table_, t1, "warn");
    if (run_needs_attention(r) || slot_cmp == SlotCompare::Mismatch) {
      QStringList why;
      if (slot_cmp == SlotCompare::Mismatch) why << tr("base from a different slot, not rebased");
      if (r.t1_checked < r.t1_total) {
        why << tr("%n image(s) not T1-checked", nullptr, r.t1_total - r.t1_checked);
      }
      if (r.has_t1_note) why << tr("has an T1 note (T1_NOTE.txt)");
      auto* badge = set(7, QStringLiteral("⚠"), why.join("\n"));
      ui::set_item_tone(run_table_, badge, "warn");
      badge->setTextAlignment(Qt::AlignCenter);
    } else {
      set(7, QString());
    }
    if (r.name == selected_) select_row = i;
  }
  if (select_row >= 0) run_table_->setCurrentCell(select_row, 0);
  updating_ = false;
  count_label_->setText(visible_.size() == runs_.size()
                            ? tr("%n run(s)", nullptr, static_cast<int>(runs_.size()))
                            : tr("%1 of %2 runs").arg(visible_.size()).arg(runs_.size()));
}

void RunsPanel::select_run(const QString& name) {
  const std::string n = name.toStdString();
  if (n.empty()) return;
  if (runs_.empty()) pending_select_ = n;
  // Make sure the run is visible: clear filters that hide it.
  bool visible = false;
  for (const auto& r : visible_) visible = visible || r.name == n;
  bool known = false;
  for (const auto& r : runs_) known = known || r.name == n;
  if (known && !visible) set_filter(RunFilter{});
  selected_ = n;
  lineage_->mark_selected(name);
  for (int i = 0; i < run_table_->rowCount(); ++i) {
    auto* item = run_table_->item(i, 0);
    if (item && item->data(kRoleName).toString() == name) {
      QSignalBlocker b(run_table_);
      run_table_->setCurrentCell(i, 0);
      run_table_->scrollToItem(item);
      break;
    }
  }
  load_detail(n, false);
}

void RunsPanel::load_detail(const std::string& name, bool compare) {
  if (!client_ || name.empty()) return;
  if (!compare) status_strip_->set_loading(tr("Loading run %1…").arg(qs(name)));
  client_->get("/research/runs/" + qs(url_encode_component(name)), this,
               [this, name, compare](const HttpResult& r) {
                 if (compare ? name != compare_name_ : name != selected_) return;  // stale
                 if (!r.ok) {
                   if (r.status == 404) {
                     status_strip_->set_error(
                         tr("Run %1 was not found under the runs root (it may not have been "
                            "scored yet).").arg(qs(name)));
                   } else {
                     status_strip_->set_error(tr("Could not load run %1: %2").arg(qs(name), r.error));
                   }
                   return;
                 }
                 RunDetail d;
                 std::string err;
                 if (!parse_run_detail_json(r.body_str(), d, &err)) {
                   status_strip_->set_error(tr("Run %1 is malformed: %2").arg(qs(name), qs(err)));
                   return;
                 }
                 if (d.name.empty()) d.name = name;
                 status_strip_->settle();
                 if (compare) set_compare_detail(d);
                 else set_run_detail(d);
               });
}

void RunsPanel::set_run_detail(const RunDetail& detail) {
  detail_ = detail;
  has_detail_ = true;
  selected_ = detail.name;
  rebuild_detail();
  emit run_loaded(qs(detail.name));
}

void RunsPanel::open_selected_graph() {
  if (!client_ || !has_detail_ || graph_combo_->count() == 0) return;
  const QString run = qs(detail_.name);
  const QString file = graph_combo_->currentData().toString();
  const QString path = QStringLiteral("/research/runs/%1/graph?file=%2")
                           .arg(QString::fromUtf8(QUrl::toPercentEncoding(run)),
                                QString::fromUtf8(QUrl::toPercentEncoding(file)));
  client_->get(path, this, [this, run, file](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(tr("Could not load graph %1 (HTTP %2)").arg(file, QString::number(r.status)));
      return;
    }
    emit graph_requested(r.body, run + QStringLiteral(" · ") + file);
  });
}

void RunsPanel::set_compare(const QString& other_run) {
  compare_name_ = other_run.toStdString();
  has_compare_ = false;
  {
    QSignalBlocker b(compare_combo_);
    const int i = compare_combo_->findData(other_run);
    if (i >= 0) compare_combo_->setCurrentIndex(i);
    else if (!other_run.isEmpty()) {
      compare_combo_->addItem(other_run, other_run);
      compare_combo_->setCurrentIndex(compare_combo_->count() - 1);
    } else compare_combo_->setCurrentIndex(0);
  }
  if (compare_name_.empty()) {
    rebuild_detail();
  } else {
    load_detail(compare_name_, true);
  }
}

void RunsPanel::set_compare_detail(const RunDetail& detail) {
  compare_ = detail;
  compare_name_ = detail.name;
  has_compare_ = true;
  rebuild_detail();
}

void RunsPanel::rebuild_detail() {
  detail_empty_->setVisible(!has_detail_);
  title_->setVisible(has_detail_);
  meta_->setVisible(has_detail_);
  metrics_->setVisible(has_detail_);
  grid_host_->setVisible(has_detail_);
  compare_combo_->setEnabled(has_detail_);
  graph_combo_->clear();
  if (has_detail_) {
    for (const auto& g : detail_.graphs) graph_combo_->addItem(qs(g), qs(g));
  }
  const bool has_graphs = graph_combo_->count() > 0;
  graph_combo_->setVisible(has_graphs);
  graph_btn_->setVisible(has_graphs);
  journal_btn_->setVisible(has_detail_);
  undo_t1_btn_->setVisible(has_detail_);
  undo_t1_btn_->setEnabled(has_detail_ && !last_t1_batch_id_.isEmpty());
  if (!has_detail_) {
    notes_->hide();
    alerts_->hide();
    sig_box_->hide();
    extra_box_->hide();
    return;
  }
  title_->setText(qs(detail_.name));
  title_->setToolTip(qs(detail_.name));
  QStringList meta;
  if (!detail_.change.empty()) meta << tr("Change: %1").arg(qs(detail_.change));
  meta << qs(base_text(detail_));
  if (detail_.slot.known) {
    QString where = tr("Rendered on %1").arg(qs(slot_badge(detail_.slot)));
    QStringList how;
    if (!detail_.slot.cuda.empty()) how << tr("cuda %1").arg(qs(detail_.slot.cuda));
    if (!detail_.slot.render_mode.empty()) how << qs(detail_.slot.render_mode);
    if (!how.isEmpty()) where += " (" + how.join(", ") + ")";
    meta << where;
  }
  const std::string rebased = slot_rebased_text(detail_);
  if (!rebased.empty()) meta << qs(rebased);
  meta << tr("%n new image(s)", nullptr, static_cast<int>(detail_.images.size()));
  int checked = 0;
  for (const auto& f : detail_.images) {
    auto it = detail_.t1.find(f);
    if (it != detail_.t1.end() && it->second) ++checked;
  }
  meta << tr("T1 checked %1/%2").arg(checked).arg(detail_.images.size());
  meta_->setText(meta.join("   ·   "));
  if (!detail_.notes.empty()) {
    QStringList n;
    for (const auto& s : detail_.notes) n << qs(s).trimmed();
    notes_->setText(tr("T1 note:\n") + n.join("\n"));
    notes_->show();
  } else {
    notes_->hide();
  }
  // What makes this run's numbers less than they look: a base from another slot,
  // images an T1 check removed, and scores that cover a different set of images.
  QStringList alerts;
  for (const std::string& line : {slot_warning_text(detail_), missing_images_text(detail_), coverage_text(detail_)}) {
    if (!line.empty()) alerts << QStringLiteral("⚠ ") + qs(line);
  }
  alerts_->setText(alerts.join("\n"));
  alerts_->setVisible(!alerts.isEmpty());
  config_view_->setPlainText(qs(detail_.config_json));
  rebuild_metrics();
  rebuild_evidence();
  rebuild_grid();
}

void RunsPanel::rebuild_evidence() {
  // --- noise floor ---
  const Significance& sig = detail_.significance;
  sig_box_->show();
  sig_box_->setTitle(has_compare_ ? tr("Noise floor and significance — %1 against its base").arg(short_run(detail_.name))
                                  : tr("Noise floor and significance"));
  if (!sig.present) {
    ui::set_themed_html(
        sig_lines_,
        tr("<b>Not analysed.</b> This run has no significance.json, so its deltas were not checked against the "
           "noise floor and are coloured by sign only. "
           "<span style='color:@muted'>(significance.py run &lt;run&gt; --write)</span>"));
    sig_table_->hide();
    sig_footer_->hide();
  } else {
    QStringList lines;
    const auto text = significance_lines(sig);
    for (size_t i = 0; i < text.size(); ++i) {
      if (i == 0) {
        lines << QStringLiteral("<span style='color:@%1; font-weight:bold'>%2</span> &nbsp;<b>%3</b>")
                     .arg(QString::fromLatin1(*sig_chip_token(sig.sig) ? sig_chip_token(sig.sig) : "text"), qs(sig_chip_text(sig.sig)).toHtmlEscaped(),
                          qs(text[i]).toHtmlEscaped());
      } else {
        lines << qs(text[i]).toHtmlEscaped();
      }
    }
    ui::set_themed_html(sig_lines_, lines.join("<br>"));
    const auto rows = significance_rows(sig);
    sig_table_->setRowCount(static_cast<int>(rows.size()));
    QStringList labels;
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
      labels << qs(rows[r].metric);
      int col = 0;
      for (const SigCell* cell : {&rows[r].dev, &rows[r].eval}) {
        auto* d = centered(cell->present ? qs(cell->delta) : QStringLiteral("—"));
        ui::set_item_tone(sig_table_, d, delta_tone_token(cell->tone));
        if (cell->tone == DeltaTone::Neutral) d->setToolTip(tr("Within noise: not coloured"));
        auto* ci = centered(cell->present && !cell->ci.empty() ? qs(cell->ci) : QStringLiteral("—"));
        if (rows[r].metric == "composite") {
          QFont f = d->font();
          f.setBold(true);
          d->setFont(f);
          ci->setFont(f);
        }
        sig_table_->setItem(r, col++, d);
        sig_table_->setItem(r, col++, ci);
      }
    }
    sig_table_->setVerticalHeaderLabels(labels);
    sig_table_->resizeRowsToContents();
    fit_table_height(sig_table_);
    sig_table_->show();
    sig_footer_->setText(qs(significance_footer(sig)));
    sig_footer_->show();
  }

  // --- extra diagnostics ---
  const auto extra = extra_rows(detail_.extra);
  extra_box_->setVisible(!extra.empty());
  if (extra.empty()) return;
  extra_table_->setRowCount(static_cast<int>(extra.size()));
  QStringList labels;
  bool any_pair = false;
  for (int r = 0; r < static_cast<int>(extra.size()); ++r) {
    const ExtraRow& row = extra[r];
    labels << qs(row.label);
    auto* better = centered(row.lower_is_better ? tr("lower ↓") : tr("higher ↑"));
    ui::set_item_tone(extra_table_, better, "muted");
    extra_table_->setItem(r, 0, better);
    int col = 1;
    for (const ExtraCell* cell : {&row.dev, &row.eval}) {
      extra_table_->setItem(r, col++, centered(cell->base ? qs(format_score(*cell->base)) : QStringLiteral("—")));
      extra_table_->setItem(r, col++, centered(cell->value ? qs(format_score(*cell->value)) : QStringLiteral("—")));
      auto* d = centered(cell->delta ? qs(format_delta(*cell->delta)) : QStringLiteral("—"));
      // Green = better for this metric: a drop where lower is better, a rise otherwise.
      ui::set_item_tone(extra_table_, d, delta_tone_token(cell->tone));
      any_pair = any_pair || cell->delta.has_value();
      extra_table_->setItem(r, col++, d);
    }
  }
  extra_table_->setVerticalHeaderLabels(labels);
  for (int r = 0; r < static_cast<int>(extra.size()); ++r) {
    if (auto* h = extra_table_->verticalHeaderItem(r)) h->setToolTip(qs(extra[r].name));
  }
  extra_table_->resizeRowsToContents();
  fit_table_height(extra_table_);
  QStringList note;
  auto split_note = [&note](const QString& name, const ExtraSplit& s) {
    if (!s.present) return;
    QString t = name;
    if (s.n_images) t += tr(": mean over %n image(s)", nullptr, *s.n_images);
    if (!s.image_dir.empty()) t += tr(" of %1/").arg(qs(s.image_dir));
    note << t;
  };
  split_note(tr("DEV"), detail_.extra.dev);
  split_note(tr("EVAL"), detail_.extra.eval);
  note << (any_pair ? tr("Δ = run − base; green is better for that metric (see “Better”). "
                         "These metrics have no measured noise floor yet.")
                    : tr("No base values: launch with “Extra diagnostics” to get base and Δ."));
  extra_note_->setText(note.join("   ·   "));
}

QString RunsPanel::significance_text() const {
  if (!sig_box_ || sig_box_->isHidden()) return QString();
  QString t = sig_lines_->text();
  t.replace("<br>", "\n");
  t.remove(QRegularExpression("<[^>]*>"));
  t.replace("&nbsp;", " ").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
  return t;
}

QString RunsPanel::alerts_text() const { return alerts_->isHidden() ? QString() : alerts_->text(); }
QString RunsPanel::meta_text() const { return meta_->text(); }

QStringList RunsPanel::tile_placeholders() const {
  QStringList out;
  // Through the layout, not findChildren: tiles of the previous run may still await deletion.
  for (int i = 0; i < grid_->count(); ++i) {
    QWidget* tile = grid_->itemAt(i)->widget();
    auto* label = tile ? tile->findChild<QLabel*>("researchTileImage") : nullptr;
    if (label && label->pixmap().isNull() && !label->text().isEmpty() && label->text() != tr("loading…")) {
      out << label->text();
    }
  }
  return out;
}

}  // namespace rp::dashboard::research
