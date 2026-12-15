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


void RunsPanel::rebuild_metrics() {
  const bool cmp = has_compare_;
  const QString a = cmp ? short_run(detail_.name) : tr("base");
  const QString b = cmp ? short_run(compare_.name) : tr("run");
  metrics_->setHorizontalHeaderLabels({tr("DEV %1").arg(a), tr("DEV %1").arg(b), tr("Δ DEV"),
                                       tr("EVAL %1").arg(a), tr("EVAL %1").arg(b), tr("Δ EVAL")});
  std::vector<std::string> order = metric_order(detail_);
  if (cmp) {
    for (const auto& m : metric_order(compare_)) {
      if (std::find(order.begin(), order.end(), m) == order.end()) order.push_back(m);
    }
  }
  metrics_->setRowCount(static_cast<int>(order.size()));
  QStringList vlabels;
  for (int row = 0; row < static_cast<int>(order.size()); ++row) {
    const std::string& m = order[row];
    vlabels << (m == "composite_score" ? tr("composite") : qs(m));
    int col = 0;
    for (const char* split : {"dev", "eval"}) {
      std::optional<double> left;
      std::optional<double> right;
      const auto pa = detail_.metric(split, m);
      if (cmp) {
        const auto pb = compare_.metric(split, m);
        if (pa) left = pa->value;
        if (pb) right = pb->value;
      } else if (pa) {
        left = pa->base;
        right = pa->value;
      }
      std::optional<double> delta;
      if (left && right) delta = *right - *left;
      auto cell = [&](const QString& text) {
        auto* it = new QTableWidgetItem(text);
        it->setTextAlignment(Qt::AlignCenter);
        metrics_->setItem(row, col++, it);
        return it;
      };
      cell(left ? qs(format_score(*left)) : QStringLiteral("—"));
      cell(right ? qs(format_score(*right)) : QStringLiteral("—"));
      auto* d = cell(delta ? qs(format_delta(*delta)) : QStringLiteral("—"));
      // Against its base, a split inside the noise floor is not coloured. Two runs put
      // side by side were never analysed as a pair: those keep the sign's colour.
      const SigLabel label = cmp ? SigLabel::None : detail_.significance.split(split).label;
      const QColor c = tone_color(noise_aware_metric_tone(m, delta, label));
      if (c.isValid()) d->setForeground(c);
      else if (label == SigLabel::Noise && delta) d->setToolTip(tr("Within noise: not coloured"));
      if (m == "composite_score") {
        for (int k = col - 3; k < col; ++k) {
          QFont f = metrics_->item(row, k)->font();
          f.setBold(true);
          metrics_->item(row, k)->setFont(f);
        }
      }
    }
  }
  metrics_->setVerticalHeaderLabels(vlabels);
  metrics_->setToolTip(cmp ? tr("Δ = %1 − %2. This pair was not checked against the noise floor.").arg(b, a)
                           : tr("Δ = run − base. cel_low_zdist is subtracted in the composite, "
                                "so a drop there is green. Deltas inside the noise floor are not coloured."));
}

void RunsPanel::clear_grid() {
  t1_boxes_.clear();
  while (QLayoutItem* item = grid_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }
}

QWidget* RunsPanel::make_tile(const QString& caption, const std::string& run_name,
                              const ImageRef& ref, const RunDetail* owner, bool with_delta,
                              bool with_t1, const QString& placeholder) {
  auto* tile = new ImageTile(grid_host_);
  tile->caption->setText(caption);
  if (ref.set == ImageSet::None) {
    tile->image->setText(placeholder.isEmpty() ? tr("no image") : placeholder);
    if (!placeholder.isEmpty()) {
      // An image that should be here and is not: say so, do not look like a blank tile.
      tile->image->setStyleSheet(
          "background: rgba(243,156,18,0.10); color: #f39c12; border: 1px dashed #f39c12;");
    }
    tile->setCursor(Qt::ArrowCursor);
    return tile;
  }
  tile->image->setText(tr("loading…"));
  const QString path = qs(image_route(run_name, ref));
  const QString key = qs(run_name + "/" + image_set_param(ref.set) + "/" + ref.file);
  tile->setToolTip(qs(ref.file) + "  [" + qs(image_set_param(ref.set)) + "]");
  QPointer<QLabel> label(tile->image);
  if (client_) {
    client_->load_image(path, kThumb, tile->image,
                        [this, label, key](const QImage& img, const QString& err) {
                          if (!label) return;
                          if (img.isNull()) {
                            label->setText(tr("image failed\n%1").arg(err));
                            return;
                          }
                          label->setPixmap(QPixmap::fromImage(img));
                          ++loaded_images_;
                          emit image_loaded(key);
                        });
  }
  const QString title = qs(run_name) + " — " + qs(ref.file);
  tile->on_click = [this, title, path]() { open_zoom(title, path); };

  auto* v = static_cast<QVBoxLayout*>(tile->layout());
  if (with_delta && owner) {
    const std::string file = ref.file;
    const auto dd = owner->shot_delta("dev", file);
    const auto de = owner->shot_delta("eval", file);
    if (dd || de) {
      auto* delta = new QLabel(tile);
      QStringList parts;
      if (dd) {
        parts << QStringLiteral("<span style='%1'>dino dev %2</span>")
                     .arg(tone_css(noise_aware_tone(dd, owner->significance.dev.label)), qs(format_delta(*dd, 3)));
      }
      if (de) {
        parts << QStringLiteral("<span style='%1'>eval %2</span>")
                     .arg(tone_css(noise_aware_tone(de, owner->significance.eval.label)), qs(format_delta(*de, 3)));
      }
      delta->setText(parts.join(" · "));
      delta->setToolTip(tr("Per-shot dino_cos delta against the base (grey when the split is within noise)"));
      v->addWidget(delta);
    }
  }
  if (with_t1 && owner && ref.set == ImageSet::Run) {
    auto* box = new QCheckBox(tr("T1 checked"), tile);
    auto it = owner->t1.find(ref.file);
    box->setChecked(it != owner->t1.end() && it->second);
    const std::string file = ref.file;
    connect(box, &QCheckBox::toggled, this, [this, file](bool on) { put_t1(file, on); });
    t1_boxes_[file] = box;
    v->addWidget(box);
    if (const auto ss = parse_shot_file(file)) {
      auto* mark = new QPushButton(tr("Mark this shot + seed T1-checked across runs"), tile);
      mark->setObjectName("researchMarkShotSeedT1");
      mark->setProperty("file", qs(file));
      mark->setProperty("shot", qs(ss->shot));
      mark->setProperty("seed", ss->seed);
      mark->setMaximumWidth(kThumb.width());
      mark->setToolTip(tr("After a confirm dialog, mark this shot and seed T1-checked in every run that rendered it"));
      const std::string shot = ss->shot;
      const int seed = ss->seed;
      connect(mark, &QPushButton::clicked, this, [this, shot, seed] { open_t1_batch(shot, seed); });
      v->addWidget(mark);
    }
  }
  return tile;
}

void RunsPanel::rebuild_grid() {
  clear_grid();
  loaded_images_ = 0;
  const bool cmp = has_compare_;
  const RunDetail& a = detail_;
  std::vector<std::string> shots = shots_for(a);
  // Seeds come from the images themselves, so a run on 303/404/… shows (and can
  // T1-check) every image it rendered, not only seeds 101 and 202.
  std::vector<int> seeds = seeds_for(a);
  if (cmp) {
    for (const auto& s : shots_for(compare_)) {
      if (std::find(shots.begin(), shots.end(), s) == shots.end()) shots.push_back(s);
    }
    for (int seed : seeds_for(compare_)) {
      if (std::find(seeds.begin(), seeds.end(), seed) == seeds.end()) seeds.push_back(seed);
    }
    std::sort(seeds.begin(), seeds.end());
  }
  const std::vector<MissingImage> missing_a = missing_images(a);
  const std::vector<MissingImage> missing_b = cmp ? missing_images(compare_) : missing_a;
  // Caption and placeholder for a run's own tile: reused base image, new render,
  // or an image that is gone (deleted after an T1 check, or just not there).
  struct TileText {
    QString caption;
    QString placeholder;
  };
  auto describe = [this](const ImageRef& ref, const std::vector<MissingImage>& missing, const std::string& shot,
                         int seed, bool label_new) {
    TileText out;
    if (ref.set == ImageSet::Full16) out.caption = tr("s%1 · base image reused").arg(seed);
    else if (ref.set == ImageSet::Run) out.caption = label_new ? tr("s%1 · new render").arg(seed) : tr("s%1").arg(seed);
    else out.caption = tr("s%1").arg(seed);
    if (ref.set != ImageSet::None) return out;
    const std::string file = shot_file(shot, seed);
    for (const auto& m : missing) {
      if (m.file != file) continue;
      out.caption = m.in_note ? tr("s%1 · deleted").arg(seed) : tr("s%1 · missing").arg(seed);
      out.placeholder = m.in_note ? tr("deleted\n(see the T1 note)") : tr("missing\n(not in the run folder)");
    }
    return out;
  };
  QStringList headers;
  headers << tr("Shot") << tr("OG");
  const QString left_name = cmp ? short_run(a.name) : tr("base");
  const QString right_name = cmp ? short_run(compare_.name) : tr("run");
  // Against the base, only the seeds the base has get a column (a run on extra seeds
  // would otherwise show a wall of empty base tiles).
  std::vector<int> left_seeds = seeds;
  if (!cmp) {
    std::vector<int> base_seeds;
    for (const auto& f : a.base_images) {
      const auto ss = parse_shot_file(f);
      if (ss && std::find(base_seeds.begin(), base_seeds.end(), ss->seed) == base_seeds.end()) {
        base_seeds.push_back(ss->seed);
      }
    }
    if (!base_seeds.empty()) {
      left_seeds.clear();
      for (int seed : seeds) {
        if (std::find(base_seeds.begin(), base_seeds.end(), seed) != base_seeds.end()) left_seeds.push_back(seed);
      }
      for (int seed : base_seeds) {  // a base on seeds the run does not have
        if (std::find(seeds.begin(), seeds.end(), seed) == seeds.end()) left_seeds.push_back(seed);
      }
      std::sort(left_seeds.begin(), left_seeds.end());
    }
  }
  for (int seed : left_seeds) headers << QStringLiteral("%1 s%2").arg(left_name, QString::number(seed));
  for (int seed : seeds) headers << QStringLiteral("%1 s%2").arg(right_name, QString::number(seed));
  for (int c = 0; c < headers.size(); ++c) {
    auto* h = new QLabel(headers[c], grid_host_);
    QFont f = h->font();
    f.setBold(true);
    h->setFont(f);
    grid_->addWidget(h, 0, c, Qt::AlignLeft | Qt::AlignBottom);
  }
  int row = 1;
  for (const auto& shot : shots) {
    auto* shot_label = new QLabel(qs(shot), grid_host_);
    shot_label->setWordWrap(true);
    shot_label->setMaximumWidth(130);
    grid_->addWidget(shot_label, row, 0, Qt::AlignTop);
    const ImageRef og = og_image_for(a, shot);
    grid_->addWidget(make_tile(tr("OVA frame"), a.name, og, nullptr, false, false), row, 1);
    int col = 2;
    for (int seed : left_seeds) {
      if (cmp) {
        const ImageRef ref = run_image_for(a, shot, seed);
        const TileText d = describe(ref, missing_a, shot, seed, false);
        grid_->addWidget(make_tile(d.caption, a.name, ref, &a, true, true, d.placeholder), row, col++);
      } else if (std::find(left_seeds.begin(), left_seeds.end(), seed) != left_seeds.end()) {
        const ImageRef ref = base_image_for(a, shot, seed);
        grid_->addWidget(make_tile(tr("base s%1").arg(seed), a.name, ref, nullptr, false, false),
                         row, col++);
      }
    }
    const RunDetail& b = cmp ? compare_ : a;
    for (int seed : seeds) {
      const ImageRef ref = run_image_for(b, shot, seed);
      const TileText d = describe(ref, missing_b, shot, seed, true);
      grid_->addWidget(make_tile(d.caption, b.name, ref, &b, true, !cmp, d.placeholder), row, col++);
    }
    ++row;
  }
  // Images that are not named <shot>_s<seed>.png have no cell above: list them below,
  // so they can be looked at and T1-checked too.
  const RunDetail& b = cmp ? compare_ : a;
  const std::vector<std::string> others = other_images(b);
  if (!others.empty()) {
    auto* h = new QLabel(tr("Other images of %1 (%2)").arg(right_name, QString::number(others.size())), grid_host_);
    QFont f = h->font();
    f.setBold(true);
    h->setFont(f);
    const int span = std::max(1, static_cast<int>(headers.size()) - 1);
    grid_->addWidget(h, row++, 1, 1, span, Qt::AlignLeft | Qt::AlignBottom);
    int col = 1;
    for (const auto& file : others) {
      const bool own = std::find(b.images.begin(), b.images.end(), file) != b.images.end();
      const ImageRef ref{own ? ImageSet::Run : ImageSet::Full16, file};
      grid_->addWidget(make_tile(qs(file), b.name, ref, &b, true, !cmp), row, col++);
      if (col > span) {
        col = 1;
        ++row;
      }
    }
  }
}

int RunsPanel::image_tile_count() const {
  int n = 0;
  for (int i = 0; i < grid_->count(); ++i) {
    if (grid_->itemAt(i)->widget() && dynamic_cast<QFrame*>(grid_->itemAt(i)->widget()) &&
        grid_->itemAt(i)->widget()->findChild<QLabel*>("researchTileImage")) {
      ++n;
    }
  }
  return n;
}

int RunsPanel::t1_checkbox_count() const { return static_cast<int>(t1_boxes_.size()); }

int RunsPanel::t1_batch_button_count() const {
  return static_cast<int>(findChildren<QPushButton*>("researchMarkShotSeedT1").size());
}

bool RunsPanel::trigger_t1_batch(const QString& file) {
  for (auto* button : findChildren<QPushButton*>("researchMarkShotSeedT1")) {
    if (button->property("file").toString() == file) {
      button->click();
      return true;
    }
  }
  return false;
}


bool RunsPanel::toggle_t1(const QString& file, bool checked) {
  auto it = t1_boxes_.find(file.toStdString());
  if (it == t1_boxes_.end()) return false;
  it->second->setChecked(checked);
  return true;
}

QString RunsPanel::notes_text() const { return notes_->isVisible() ? notes_->text() : QString(); }

void RunsPanel::put_t1(const std::string& file, bool checked) {
  if (!client_ || detail_.name.empty()) return;
  const std::string run = detail_.name;
  const QString path = "/research/runs/" + qs(url_encode_component(run)) + "/t1";
  client_->put(path, t1_put_body_json({{file, checked}}), this,
               [this, run, file, checked](const HttpResult& r) {
                 auto box = t1_boxes_.find(file);
                 if (!r.ok) {
                   if (run == detail_.name && box != t1_boxes_.end()) {
                     QSignalBlocker b(box->second);
                     box->second->setChecked(!checked);
                     box->second->setToolTip(tr("Not saved: %1").arg(r.error));
                   }
                   status_strip_->set_error(tr("T1 check not saved: %1").arg(r.error));
                   return;
                 }
                 if (run == detail_.name) {
                   detail_.t1[file] = checked;
                   if (box != t1_boxes_.end()) box->second->setToolTip(QString());
                 }
                 for (auto& s : runs_) {
                   if (s.name != run) continue;
                   int c = 0;
                   for (const auto& f : detail_.images) {
                     auto it = detail_.t1.find(f);
                     if (it != detail_.t1.end() && it->second) ++c;
                   }
                   if (run == detail_.name) s.t1_checked = c;
                 }
                 rebuild_run_table();
                 emit t1_saved(qs(file), checked);
               });
}

}  // namespace rp::dashboard::research
