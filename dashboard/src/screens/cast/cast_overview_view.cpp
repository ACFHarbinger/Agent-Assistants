#include "screens/cast/cast_overview_view.hpp"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

#include "screens/cast/cast_charts.hpp"
#include "screens/cast/cast_model.hpp"
#include "screens/cast/cast_trait_map.hpp"
#include "screens/cast/cast_widgets.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::cast {
namespace {

QString names(const View& view, const QStringList& ids, int most = 8) {
  QStringList out;
  for (const QString& id : ids.mid(0, most)) out << view.label(id);
  if (ids.size() > most) out << QStringLiteral("and %1 more").arg(ids.size() - most);
  return out.join(QStringLiteral(", "));
}

std::vector<BarSegment> segments(const QStringList& order, const QMap<QString, int>& by_category) {
  std::vector<BarSegment> out;
  for (int slot = 0; slot < order.size(); ++slot) {
    const int count = by_category.value(order.at(slot));
    if (count > 0) out.push_back({slot, count});
  }
  return out;
}

QMap<QString, QString> labels_of(const View& view) {
  QMap<QString, QString> out;
  for (const Record& r : view.records) out.insert(r.id, r.label);
  return out;
}

int fill_age_bars(BarChart* chart, QLabel* note, const View& view, const std::vector<AgeBand>& bands,
                  const QStringList& order) {
  std::vector<Bar> bars;
  int estimated = 0;
  for (const AgeBand& band : bands) {
    Bar bar;
    bar.label = band.label;
    bar.segments = segments(order, band.by_category);
    bar.value_text = QString::number(band.count);
    bar.ids = band.ids;
    bar.tip = QStringLiteral("%1: %2 character(s)\n%3")
                  .arg(band.label)
                  .arg(band.count)
                  .arg(names(view, band.ids));
    estimated += band.estimated;
    bars.push_back(std::move(bar));
  }
  chart->set_names(labels_of(view));
  chart->set_bars(std::move(bars), BarChart::Mode::Stacked);
  chart->setVisible(!bands.empty());
  note->setVisible(!bands.empty());
  return estimated;
}

}  // namespace

OverviewView::OverviewView(QWidget* parent) : ViewBase(parent) {
  auto* page = new QWidget;
  auto* layout = new QVBoxLayout(page);
  ui::theme_gaps(page, layout, "space_lg");

  auto* tiles = new QHBoxLayout;
  const char* captions[5] = {"characters in view", "allowed values nobody has", "crowded values",
                             "flagged look-alike pairs",
                             "undecided fields on base cards"};
  for (int i = 0; i < 5; ++i) {
    auto* tile = new QFrame(page);
    tile->setObjectName(QStringLiteral("pipelineRow"));
    auto* box = new QVBoxLayout(tile);
    ui::theme_gaps(tile, box, nullptr, {"space_lg", "space_sm"});
    tile_values_[i] = new QLabel(QStringLiteral("-"), tile);
    tile_values_[i]->setObjectName(QStringLiteral("statValue"));
    auto* caption = new QLabel(QString::fromLatin1(captions[i]), tile);
    caption->setObjectName(QStringLiteral("statCaption"));
    caption->setWordWrap(true);
    box->addWidget(tile_values_[i]);
    box->addWidget(caption);
    tiles->addWidget(tile, 1);
  }
  layout->addLayout(tiles);

  legend_ = new Legend(page);
  layout->addWidget(legend_);

  auto* top = new QHBoxLayout;
  ui::theme_gaps(page, top, "18");
  QVBoxLayout* body = nullptr;
  auto* age_box = section(QStringLiteral("Age bands"), page, &body);
  ages_ = new BarChart(age_box);
  ages_->setAccessibleName(QStringLiteral("Characters per apparent age band"));
  ages_note_ = muted_label(QStringLiteral("Apparent age (the adult look)."), age_box);
  body->addWidget(ages_);
  body->addWidget(ages_note_);
  true_ages_ = new BarChart(age_box);
  true_ages_->setAccessibleName(QStringLiteral("Characters per true age band"));
  true_ages_note_ = muted_label(QStringLiteral("True age (years lived)."), age_box);
  body->addWidget(true_ages_);
  body->addWidget(true_ages_note_);
  body->addStretch(1);
  top->addWidget(age_box, 1);

  auto* count_box = section(QStringLiteral("Counts"), page, &body);
  count_field_ = new PickerBox(count_box);
  count_field_->setAccessibleName(QStringLiteral("Field to count"));
  counts_ = new BarChart(count_box);
  counts_->setAccessibleName(QStringLiteral("Characters per value"));
  body->addWidget(count_field_);
  body->addWidget(counts_);
  body->addStretch(1);
  top->addWidget(count_box, 1);
  layout->addLayout(top);

  auto* gap_box = section(QStringLiteral("Gaps and crowding"), page, &body);
  gaps_ = make_table({"Field", "Crowded", "Nobody has"}, QStringLiteral("Gaps and crowding"),
                     gap_box);
  body->addWidget(gaps_);
  layout->addWidget(gap_box);

  auto* trait_box = section(QStringLiteral("Trait map"), page, &body);
  auto* map_tools = new QHBoxLayout;
  map_window_ = new PickerBox(trait_box);
  map_window_->setAccessibleName(QStringLiteral("Trait map date"));
  for (const QString& window : {QStringLiteral("ALL"), QStringLiteral("1Y"), QStringLiteral("3M"),
                                QStringLiteral("1M"), QStringLiteral("1W")}) {
    map_window_->addItem(window, window);
  }
  explore_dial_ = new QSlider(Qt::Horizontal, trait_box);
  explore_dial_->setRange(0, 100);
  explore_dial_->setValue(
      common::LayoutStore::load_filter_int("cast", "overview_explore_dial", 50));
  explore_dial_->setAccessibleName(QStringLiteral("Explore or exploit"));
  {
    const QString saved_window = common::LayoutStore::load_filter_string(
        "cast", "overview_map_window", QStringLiteral("ALL"));
    const int idx = map_window_->findData(saved_window);
    if (idx >= 0) map_window_->setCurrentIndex(idx);
  }
  map_tools->addWidget(map_window_);
  map_tools->addWidget(explore_dial_, 1);
  body->addLayout(map_tools);
  trait_map_ = new TraitMapGrid(trait_box);
  trait_note_ = muted_label(QString(), trait_box);
  trait_note_->setWordWrap(true);
  library_note_ = muted_label(QString(), trait_box);
  library_note_->setWordWrap(true);
  body->addWidget(trait_map_);
  body->addWidget(trait_note_);
  body->addWidget(library_note_);
  layout->addWidget(trait_box);

  auto* repr_box = section(QStringLiteral("Representation"), page, &body);
  representation_field_ = new PickerBox(repr_box);
  representation_field_->setAccessibleName(QStringLiteral("Trait for representation bars"));
  representation_ = new BarChart(repr_box);
  representation_->setAccessibleName(QStringLiteral("Representation against an even spread"));
  representation_note_ = muted_label(QString(), repr_box);
  representation_note_->setWordWrap(true);
  body->addWidget(representation_field_);
  body->addWidget(representation_);
  body->addWidget(representation_note_);
  layout->addWidget(repr_box);

  auto* bottom = new QHBoxLayout;
  ui::theme_gaps(page, bottom, "18");
  auto* diversity_box =
      section(QStringLiteral("Diversity (0 = everyone alike, 1 = evenly spread)"), page, &body);
  diversity_ = new BarChart(diversity_box);
  diversity_->setAccessibleName(QStringLiteral("Diversity per field"));
  body->addWidget(diversity_);
  body->addStretch(1);
  bottom->addWidget(diversity_box, 1);

  auto* next_box = section(QStringLiteral("What to design next"), page, &body);
  body->addWidget(muted_label(QStringLiteral("Take these (Enter sends one to the Designer)"),
                              next_box));
  take_ = make_table({"Field", "Gain", "Try"}, QStringLiteral("Values to take"), next_box);
  body->addWidget(take_);
  body->addWidget(muted_label(QStringLiteral("Avoid these, they are crowded"), next_box));
  avoid_ = make_table({"Field", "Value", "Held by"}, QStringLiteral("Values to avoid"), next_box);
  body->addWidget(avoid_);
  next_note_ = muted_label(QString(), next_box);
  body->addWidget(next_note_);
  body->addStretch(1);
  bottom->addWidget(next_box, 1);
  layout->addLayout(bottom);
  layout->addStretch(1);

  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->addWidget(scroll_page(page, this));

  connect(count_field_, &QComboBox::currentIndexChanged, this, [this]() {
    const QString path = count_field();
    if (!path.isEmpty()) {
      common::LayoutStore::save_filter_string("cast", "overview_count_field", path);
    }
    fill_counts();
  });
  connect(representation_field_, &QComboBox::currentIndexChanged, this, [this]() {
    const QString path = representation_field_->currentData().toString();
    if (!path.isEmpty()) {
      common::LayoutStore::save_filter_string("cast", "overview_repr_field", path);
    }
    fill_representation();
  });
  connect(map_window_, &QComboBox::currentIndexChanged, this, [this]() {
    common::LayoutStore::save_filter_string("cast", "overview_map_window",
                                            map_window_->currentData().toString());
    fill_trait_map();
  });
  connect(explore_dial_, &QSlider::valueChanged, this, [this](int val) {
    common::LayoutStore::save_filter_int("cast", "overview_explore_dial", val);
    fill_trait_map();
  });
  connect(trait_map_, &TraitMapGrid::cell_picked, this,
          [this](const QStringList& ids, const QString&, const QString&) {
            if (!ids.isEmpty()) emit character_picked(ids.front());
            emit studio_ids_requested(ids);
          });
  connect(trait_map_, &TraitMapGrid::ring_picked, this,
          [this](const QStringList& ids, const QString&, const QString&, const QStringList& settle) {
            trait_note_->setText(
                QStringLiteral("Hollow ring: partial cards match this empty cell. Fields that would "
                               "settle it: %1. Possible matches are not summed across cells.")
                    .arg(settle.join(QStringLiteral(", "))));
            emit studio_ids_requested(ids);
          });
  connect(representation_, &Chart::character_picked, this, &ViewBase::character_picked);
  connect(representation_, &Chart::character_opened, this, &ViewBase::character_opened);
  connect(representation_, &Chart::character_picked, this, [this](const QString& id) {
    emit studio_ids_requested(QStringList{id});
  });
  for (BarChart* chart : {ages_, true_ages_, counts_}) {
    connect(chart, &Chart::character_picked, this, &ViewBase::character_picked);
    connect(chart, &Chart::character_opened, this, &ViewBase::character_opened);
  }
  connect(take_, &QTableWidget::itemActivated, this, [this](QTableWidgetItem* item) {
    const int row = item ? item->row() : -1;
    if (row < 0 || row >= static_cast<int>(view_.take.size())) return;
    const Take& take = view_.take[static_cast<size_t>(row)];
    if (!take.values.isEmpty()) emit sketch_requested(take.path, take.values.first());
  });
}

void OverviewView::set_data(const Meta& meta, const View& view) {
  const QString keep = count_field();
  meta_ = meta;
  view_ = view;
  const QStringList order = meta.category_order();
  legend_->set_categories(order, view.by_category.keys());

  int gaps = 0;
  int crowded = 0;
  for (const Coverage& c : view.coverage) {
    gaps += static_cast<int>(c.gaps.size());
    crowded += static_cast<int>(c.crowded.size());
  }
  const int values[5] = {view.n, gaps, crowded, static_cast<int>(view.flagged.size()),
                         view.tbd_total};
  for (int i = 0; i < 5; ++i) tile_values_[i]->setText(QString::number(values[i]));

  const int estimated = fill_age_bars(ages_, ages_note_, view, view.ages, order);
  ages_note_->setText(estimated ? QStringLiteral("Apparent age (the adult look). %1 estimated from the band.")
                                      .arg(estimated)
                                : QStringLiteral("Apparent age (the adult look)."));
  const int true_estimated = fill_age_bars(true_ages_, true_ages_note_, view, view.true_ages, order);
  true_ages_note_->setText(
      view.true_ages.empty()
          ? QString()
          : (true_estimated
                 ? QStringLiteral("True age (years lived). %1 estimated from the band.").arg(true_estimated)
                 : QStringLiteral("True age (years lived). Falls back to age when unset.")));

  {
    const QSignalBlocker block(count_field_);
    count_field_->clear();
    for (const Field& f : meta.fields) {
      if (f.path != QStringLiteral("category")) {
        count_field_->addItem(field_label(f.path), f.path);
      }
    }
  }
  const QString desired_count =
      keep.isEmpty()
          ? common::LayoutStore::load_filter_string("cast", "overview_count_field",
                                                    QStringLiteral("stats.hair_colour"))
          : keep;
  set_count_field(desired_count);
  fill_counts();
  fill_gaps();
  fill_diversity();
  fill_next();
  fill_trait_map();
  {
    const QString keep_repr = representation_field_->currentData().toString();
    const QSignalBlocker block(representation_field_);
    representation_field_->clear();
    for (const RepresentationField& field : view.representation.fields) {
      representation_field_->addItem(field_label(field.path), field.path);
    }
    const QString desired_repr =
        keep_repr.isEmpty()
            ? common::LayoutStore::load_filter_string("cast", "overview_repr_field")
            : keep_repr;
    const int repr_idx = representation_field_->findData(desired_repr);
    if (repr_idx >= 0) representation_field_->setCurrentIndex(repr_idx);
  }
  fill_representation();
}

void OverviewView::reset_layout() {
  common::LayoutStore::save_filter_string("cast", "overview_count_field",
                                          QStringLiteral("stats.hair_colour"));
  common::LayoutStore::save_filter_string("cast", "overview_repr_field", QString());
  common::LayoutStore::save_filter_string("cast", "overview_map_window",
                                          QStringLiteral("ALL"));
  common::LayoutStore::save_filter_int("cast", "overview_explore_dial", 50);
  set_count_field(QStringLiteral("stats.hair_colour"));
  if (representation_field_->count() > 0) representation_field_->setCurrentIndex(0);
  const int win_idx = map_window_->findData(QStringLiteral("ALL"));
  if (win_idx >= 0) map_window_->setCurrentIndex(win_idx);
  explore_dial_->setValue(50);
}

void OverviewView::fill_trait_map() {
  const QString window = map_window_ ? map_window_->currentData().toString() : QStringLiteral("ALL");
  const TraitMap& mapped = view_.trait_map_windows.contains(window)
                               ? view_.trait_map_windows.value(window)
                               : view_.trait_map;
  trait_map_->set_map(mapped);
  const int dial = explore_dial_ ? explore_dial_->value() : 50;
  trait_map_->set_overlay(view_.library, dial);
  QString note = mapped.note;
  if (note.isEmpty()) {
    note = QStringLiteral("Empty cells are hatched. A hollow ring means partial cards could fill "
                          "the cell. Possible matches are not summed across cells.");
  }
  if (!mapped.unknown_ids.isEmpty()) {
    note += QStringLiteral(" Unknown on an axis: %1.").arg(mapped.unknown_ids.size());
  }
  if (!mapped.na_ids.isEmpty()) {
    note += QStringLiteral(" Explicit n/a kept apart: %1.").arg(mapped.na_ids.size());
  }
  trait_note_->setText(note);
  if (!library_note_) return;
  QString library = view_.library.note;
  if (library.isEmpty()) {
    library = QStringLiteral("Catalog counts stay in this session. The live catalog was not opened.");
  }
  if (view_.library.cells.empty()) {
    library += QStringLiteral(" No catalog overlay; the card map is unchanged.");
  } else if (dial >= 60 && view_.library.unused_concepts.size() > 0) {
    library += QStringLiteral(" Unmined Concepts with no cell stay off the map: %1.")
                   .arg(view_.library.unused_concepts.size());
  }
  library += QStringLiteral(" Listings %1, sources %2, games %3. Concept %4, Reference %5, "
                            "Archived %6, Dropped %7. Coverage %8. Exploration ratio %9. "
                            "Explore dial %10. References with no cell: %11. "
                            "Migration applied: %12. Accepted measurements: %13.")
                 .arg(view_.library.listings)
                 .arg(view_.library.sources)
                 .arg(view_.library.games)
                 .arg(view_.library.concepts)
                 .arg(view_.library.references)
                 .arg(view_.library.archived)
                 .arg(view_.library.dropped)
                 .arg(view_.library.coverage, 0, 'f', 2)
                 .arg(view_.library.exploration_ratio, 0, 'f', 2)
                 .arg(dial)
                 .arg(view_.library.no_cell.size())
                 .arg(view_.library.migration_applied ? QStringLiteral("yes") : QStringLiteral("no"))
                 .arg(view_.accepted_measurements);
  library_note_->setText(library);
}

void OverviewView::fill_representation() {
  const QString path = representation_field_->currentData().toString();
  std::vector<Bar> bars;
  for (const RepresentationField& field : view_.representation.fields) {
    if (field.path != path) continue;
    for (const RepresentationRow& row : field.values) {
      Bar bar;
      bar.label = row.value;
      bar.value = row.delta;
      bar.value_text = QStringLiteral("%1%2")
                           .arg(row.delta >= 0 ? QStringLiteral("+") : QString())
                           .arg(row.delta, 0, 'f', 2);
      bar.ids = row.ids;
      bar.tip = QStringLiteral("%1: %2 of decided, even-spread target %3")
                    .arg(row.value)
                    .arg(row.share, 0, 'f', 2)
                    .arg(row.target, 0, 'f', 2);
      bars.push_back(std::move(bar));
    }
  }
  representation_->set_bars(std::move(bars), BarChart::Mode::Change);
  const QString label = view_.representation.label.isEmpty()
                            ? QStringLiteral("Compared against an even spread. No custom mix is set.")
                            : view_.representation.label;
  representation_note_->setText(label);
}

QString OverviewView::count_field() const { return count_field_->currentData().toString(); }

void OverviewView::set_count_field(const QString& path) {
  const int index = count_field_->findData(path);
  if (index >= 0) count_field_->setCurrentIndex(index);
}

void OverviewView::fill_counts() {
  const QString path = count_field();
  const QStringList order = meta_.category_order();
  std::vector<Bar> bars;
  for (const FieldCounts& counts : view_.counts) {
    if (counts.path != path) continue;
    auto add = [&](const ValueCount& v, const QString& label) {
      Bar bar;
      bar.label = label;
      bar.segments = segments(order, v.by_category);
      bar.value_text = QString::number(v.count);
      bar.ids = v.ids;
      bar.tip = QStringLiteral("%1 %2: %3 of %4\n%5")
                    .arg(field_label(path), label)
                    .arg(v.count)
                    .arg(counts.n)
                    .arg(names(view_, v.ids));
      const QString swatch = swatch_for(label, meta_.swatches);
      if (is_colour_field(path) && !swatch.isEmpty()) bar.swatch = QColor(swatch);
      bars.push_back(std::move(bar));
    };
    for (const ValueCount& v : counts.values) {
      if (v.count > 0) add(v, v.value);
    }
    if (counts.tbd.count > 0) add(counts.tbd, QStringLiteral("TBD"));
    if (counts.unset.count > 0) add(counts.unset, QStringLiteral("not on card"));
  }
  counts_->set_names(labels_of(view_));
  counts_->set_bars(std::move(bars), BarChart::Mode::Stacked);
}

void OverviewView::fill_gaps() {
  gaps_->setRowCount(0);
  for (const Coverage& c : view_.coverage) {
    if (c.gaps.isEmpty() && c.crowded.empty()) continue;
    QStringList crowded;
    for (const Crowd& crowd : c.crowded) {
      crowded << QStringLiteral("%1 (%2)").arg(crowd.value).arg(crowd.count);
    }
    const int row = gaps_->rowCount();
    gaps_->insertRow(row);
    gaps_->setItem(row, 0, cell(field_label(c.path)));
    gaps_->setItem(row, 1, cell(crowded.join(QStringLiteral(", "))));
    gaps_->setItem(row, 2, cell(c.gaps.join(QStringLiteral(", "))));
  }
  fit_rows(gaps_, 8);
  note_empty(gaps_, QStringLiteral("No gaps or crowded values."));
}

void OverviewView::fill_diversity() {
  std::vector<Bar> bars;
  int unjudged = 0;
  for (const Diversity& d : view_.diversity) {
    if (!d.score) {
      ++unjudged;
      continue;
    }
    Bar bar;
    bar.label = field_label(d.path);
    bar.value = *d.score;
    bar.value_text = QString::number(*d.score, 'f', 2);
    bar.tip = QStringLiteral("%1: %2 of %3 values used, %4 character(s) decided")
                  .arg(bar.label)
                  .arg(d.used)
                  .arg(d.possible)
                  .arg(d.decided);
    bars.push_back(std::move(bar));
  }
  diversity_->set_bars(std::move(bars), BarChart::Mode::Share);
  diversity_->setToolTip(QString());
  diversity_->setAccessibleDescription(
      QStringLiteral("%1 field(s) have too few decided characters to score").arg(unjudged));
}

void OverviewView::fill_next() {
  take_->setRowCount(0);
  for (const Take& take : view_.take) {
    QStringList values;
    for (const auto& v : take.values) values << value_text(v);
    const int row = take_->rowCount();
    take_->insertRow(row);
    take_->setItem(row, 0, cell(field_label(take.path)));
    take_->setItem(row, 1, cell(QStringLiteral("+%1").arg(take.gain, 0, 'f', 2)));
    auto* item = cell(values.join(QStringLiteral(", ")), {},
                      (take.unused ? QStringLiteral("Unused: ") : QStringLiteral("Rare: ")) +
                          values.join(QStringLiteral(", ")));
    if (!values.isEmpty() && is_colour_field(take.path)) {
      set_swatch(item, values.first(), meta_.swatches);
    }
    take_->setItem(row, 2, item);
  }
  fit_rows(take_, 6);
  note_empty(take_, QStringLiteral("No value would raise diversity."));
  avoid_->setRowCount(0);
  for (const Avoid& avoid : view_.avoid) {
    const int row = avoid_->rowCount();
    avoid_->insertRow(row);
    avoid_->setItem(row, 0, cell(field_label(avoid.path)));
    auto* item = cell(avoid.value);
    if (is_colour_field(avoid.path)) {
      set_swatch(item, avoid.value, meta_.swatches);
    }
    avoid_->setItem(row, 1, item);
    avoid_->setItem(row, 2, cell(QStringLiteral("%1 (%2%)")
                                     .arg(avoid.count)
                                     .arg(qRound(avoid.share * 100))));
  }
  fit_rows(avoid_, 5);
  note_empty(avoid_, QStringLiteral("No value is crowded."));
  next_note_->setText(view_.empty_age_bands.isEmpty()
                          ? QString()
                          : QStringLiteral("Empty age bands: %1")
                                .arg(view_.empty_age_bands.join(QStringLiteral(", "))));
}

void OverviewView::set_selected(const QString& id) {
  if (trait_map_) trait_map_->set_selected(id);
  if (representation_) representation_->set_selected(id);
  ages_->set_selected(id);
  true_ages_->set_selected(id);
  counts_->set_selected(id);
}

}  // namespace rp::dashboard::cast
