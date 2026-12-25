#include "screens/cast/cast_health_view.hpp"

#include <QHeaderView>
#include <QLabel>
#include <QSet>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

#include "screens/cast/cast_model.hpp"
#include "screens/cast/cast_widgets.hpp"

namespace rp::dashboard::cast {

HealthView::HealthView(QWidget* parent) : ViewBase(parent) {
  auto* page = new QWidget;
  auto* layout = new QVBoxLayout(page);
  summary_ = heading(QString(), page);
  summary_->setWordWrap(true);
  layout->addWidget(summary_);

  issues_ = make_table({"Severity", "Character", "Problem"}, QStringLiteral("Health issues"), page);
  layout->addWidget(issues_);
  layout->addWidget(heading(QStringLiteral("Art locks"), page));
  locks_ = make_table({"Character", "State", "Form / expression", "File"},
                      QStringLiteral("Art locks"), page);
  layout->addWidget(locks_);
  layout->addWidget(heading(QStringLiteral("Expression coverage"), page));
  expressions_ = make_table({"Character"}, QStringLiteral("Expression coverage"), page);
  layout->addWidget(expressions_);
  layout->addWidget(heading(QStringLiteral("Card-change drift"), page));
  drift_note_ = muted_label(QString(), page);
  drift_note_->setWordWrap(true);
  layout->addWidget(drift_note_);
  drift_ = make_table({"Character", "Asset", "Made", "Fields changed since"},
                      QStringLiteral("Card-change drift"), page);
  layout->addWidget(drift_);
  layout->addWidget(heading(QStringLiteral("Library coverage"), page));
  library_note_ = muted_label(QString(), page);
  library_note_->setWordWrap(true);
  layout->addWidget(library_note_);
  coverage_ = make_table({"Character", "Group", "Refs", "Concept", "Model"},
                         QStringLiteral("Library coverage"), page);
  layout->addWidget(coverage_);
  layout->addWidget(heading(QStringLiteral("M4 stats and references"), page));
  m4_note_ = muted_label(QString(), page);
  m4_note_->setWordWrap(true);
  layout->addWidget(m4_note_);
  layout->addStretch(1);

  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->addWidget(scroll_page(page, this));
  wire_selection(issues_, this);
  wire_selection(locks_, this);
  wire_selection(expressions_, this);
  wire_selection(drift_, this);
  wire_selection(coverage_, this);
}

QString HealthView::summary() const { return summary_->text(); }

void HealthView::show_message(const QString& text) {
  summary_->setText(text);
  for (QTableWidget* table : {issues_, locks_, expressions_, drift_, coverage_}) {
    table->setRowCount(0);
    fit_rows(table, 1);
    note_empty(table, {});  // a failed load is not "no problems"
  }
}

void HealthView::set_data(const Health& health, const QString& category) {
  const bool everyone = category.isEmpty() || category == QStringLiteral("all");
  QSet<QString> wanted;
  for (const ArtRow& art : health.art) {
    if (everyone || art.category == category) wanted.insert(art.id);
  }

  int errors = 0;
  int warnings = 0;
  issues_->setRowCount(0);
  for (const Issue& issue : health.issues) {
    if (!everyone && !wanted.contains(issue.id)) continue;
    const bool is_error = issue.severity == QStringLiteral("error");
    (is_error ? errors : warnings) += 1;
    const int row = issues_->rowCount();
    issues_->insertRow(row);
    auto* severity = cell(issue.severity, issue.id, issue.code);
    severity->setIcon(style()->standardIcon(is_error ? QStyle::SP_MessageBoxCritical
                                                     : QStyle::SP_MessageBoxWarning));
    issues_->setItem(row, 0, severity);
    issues_->setItem(row, 1, cell(issue.label, issue.id));
    issues_->setItem(row, 2, cell(issue.message, issue.id));
  }
  fit_rows(issues_, 8);
  note_empty(issues_, QStringLiteral("No errors or warnings."));

  locks_->setRowCount(0);
  int locks_ok = 0;
  const Colors colors = theme_colors(this);
  for (const ArtRow& art : health.art) {
    if (!wanted.contains(art.id)) continue;
    for (const ArtLock& lock : art.locks) {
      const int row = locks_->rowCount();
      locks_->insertRow(row);
      const bool ok = lock.state == QStringLiteral("ok");
      locks_ok += ok ? 1 : 0;
      locks_->setItem(row, 0, cell(art.label, art.id));
      auto* state = cell(lock.state, art.id);
      state->setForeground(ok ? colors.ok
                              : lock.state == QStringLiteral("unhashed") ? colors.warn
                                                                          : colors.error);
      locks_->setItem(row, 1, state);
      QStringList which;
      if (!lock.form.isEmpty()) which << lock.form;
      if (!lock.expression.isEmpty()) which << lock.expression;
      locks_->setItem(row, 2, cell(which.join(QStringLiteral(" / ")), art.id));
      locks_->setItem(row, 3, cell(lock.path, art.id));
    }
  }
  fit_rows(locks_, 8);
  note_empty(locks_, QStringLiteral("No art is locked."));

  expressions_->setRowCount(0);
  expressions_->setColumnCount(static_cast<int>(health.expressions.size()) + 1);
  QStringList headers{QStringLiteral("Character")};
  for (const QString& name : health.expressions) headers << field_label(name);
  expressions_->setHorizontalHeaderLabels(headers);
  for (const ArtRow& art : health.art) {
    if (!wanted.contains(art.id)) continue;
    const int row = expressions_->rowCount();
    expressions_->insertRow(row);
    expressions_->setItem(row, 0, cell(art.label, art.id));
    for (int i = 0; i < health.expressions.size(); ++i) {
      const bool have = art.expressions.contains(health.expressions.at(i));
      auto* item = cell(have ? QStringLiteral("yes") : QStringLiteral("-"), art.id,
                        QStringLiteral("%1: %2 %3")
                            .arg(art.label, health.expressions.at(i),
                                 have ? QStringLiteral("listed") : QStringLiteral("missing")));
      item->setTextAlignment(Qt::AlignCenter);
      item->setForeground(have ? colors.ok : colors.muted);
      expressions_->setItem(row, i + 1, item);
    }
  }
  fit_rows(expressions_, 10);
  note_empty(expressions_, QStringLiteral("No cards to show."));

  drift_->setRowCount(0);
  for (const DriftRow& row : health.drift.characters) {
    if (!everyone && row.category != category) continue;
    for (const DriftAsset& asset : row.assets) {
      const int line = drift_->rowCount();
      drift_->insertRow(line);
      drift_->setItem(line, 0, cell(row.label, row.id));
      drift_->setItem(line, 1, cell(asset.kind + QStringLiteral(" ") + asset.path, row.id));
      drift_->setItem(line, 2, cell(asset.made, row.id));
      drift_->setItem(line, 3, cell(asset.fields_changed.join(QStringLiteral(", ")), row.id));
    }
  }
  fit_rows(drift_, 6);
  note_empty(drift_, QStringLiteral("No model or locked concept is older than the card's current values."));
  drift_note_->setText(health.drift.note.isEmpty()
                           ? QStringLiteral("Lists locked concepts and models made before the card "
                                            "reached its current values.")
                           : health.drift.note);

  if (coverage_) {
    coverage_->setRowCount(0);
    library_note_->setText(
        QStringLiteral("Gauges: coverage %1, exploration ratio %2, concepts waiting %3. "
                       "Active listings to review: %4. Live catalog opened: %5. "
                       "UNIFIED-ASSET-DB already holds lineage, versions and coverage on References.")
            .arg(health.library.coverage, 0, 'f', 2)
            .arg(health.library.exploration_ratio, 0, 'f', 2)
            .arg(health.library.concepts_waiting)
            .arg(health.library.active_review.size())
            .arg(health.library.live_catalog_opened ? QStringLiteral("yes") : QStringLiteral("no")));
    for (const CoverageRow& row : health.library.coverage_rows) {
      if (!everyone && !wanted.contains(row.id)) continue;
      const int line = coverage_->rowCount();
      coverage_->insertRow(line);
      coverage_->setItem(line, 0, cell(row.id, row.id));
      coverage_->setItem(line, 1, cell(row.group, row.id));
      coverage_->setItem(line, 2, cell(row.refs ? QStringLiteral("yes") : QStringLiteral("-"), row.id));
      coverage_->setItem(line, 3, cell(row.has_concept ? QStringLiteral("yes") : QStringLiteral("-"), row.id));
      coverage_->setItem(line, 4, cell(row.model ? QStringLiteral("yes") : QStringLiteral("-"), row.id));
    }
    fit_rows(coverage_, 6);
    note_empty(coverage_, QStringLiteral("No coverage rows in this reply."));
  }
  if (m4_note_) {
    m4_note_->setText(health.library.m4_lines.isEmpty()
                          ? QStringLiteral("M4 views wait for catalog counts. The preference store is not accepted yet.")
                          : health.library.m4_lines.join(QStringLiteral(" ")));
  }

  summary_->setText(QStringLiteral("%1 error(s), %2 warning(s). Art locks intact: %3 of %4.%5")
                        .arg(errors)
                        .arg(warnings)
                        .arg(locks_ok)
                        .arg(locks_->rowCount())
                        .arg(everyone ? QString()
                                      : QStringLiteral(" Category: %1.").arg(category)));
  set_selected(selected_);
}

void HealthView::set_selected(const QString& id) {
  selected_ = id;
  highlight_rows(issues_, id);
  highlight_rows(locks_, id);
  highlight_rows(expressions_, id);
  highlight_rows(drift_, id);
  highlight_rows(coverage_, id);
}

}  // namespace rp::dashboard::cast
