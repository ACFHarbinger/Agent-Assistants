// Offscreen GUI smoke & widget-state test for the Economy & Card Designer screen (#230, #643).

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStyleFactory>
#include <iostream>
#include <string>

#include "core/theme.hpp"
#include "screens/economy/economy_screen.hpp"
#include "screens/economy/register.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

using namespace rp::dashboard::economy;

namespace {

void apply_theme_for_capture(QWidget* w, const std::string& theme_id) {
  rp::dashboard::ThemeOptions opts;
  opts.theme_id = theme_id;
  w->setProperty("theme_id", QString::fromStdString(theme_id));
  w->setProperty(rp::dashboard::ui::kThemeColorsProperty,
                 rp::dashboard::ui::theme_colors_map(opts));
  w->setProperty(rp::dashboard::ui::kThemeMetricsProperty,
                 rp::dashboard::ui::theme_metrics_map(opts));
  w->setStyleSheet(QString::fromStdString(rp::dashboard::stylesheet_for_theme(opts)));
  w->ensurePolished();
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

  QString screenshot_dir;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--screenshot-dir") {
      screenshot_dir = QString::fromLocal8Bit(argv[i + 1]);
    }
  }

  auto screen = create_economy_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };

  check(screen->descriptor().id == "economy", "descriptor id");
  auto* widget = qobject_cast<EconomyWidget*>(screen->widget());
  check(widget != nullptr, "EconomyWidget exists");
  if (!widget) return 1;

  // Verify zero AI card-generation controls exist anywhere in the designer.
  for (auto* btn : widget->findChildren<QPushButton*>()) {
    const QString text = btn->text().toLower();
    check(!text.contains("generate") && !text.contains("ai "),
          "no AI generate-card button allowed");
  }

  auto* template_combo = widget->findChild<QComboBox*>("cardTemplateCombo");
  auto* id_edit = widget->findChild<QLineEdit*>("cardIdEdit");
  auto* name_edit = widget->findChild<QLineEdit*>("cardNameEdit");
  auto* cost_spin = widget->findChild<QSpinBox*>("cardCostSpin");
  auto* dmg_spin = widget->findChild<QSpinBox*>("cardDamageSpin");
  auto* blk_spin = widget->findChild<QSpinBox*>("cardBlockSpin");
  auto* drw_spin = widget->findChild<QSpinBox*>("cardDrawSpin");
  auto* eng_spin = widget->findChild<QSpinBox*>("cardEnergyGainSpin");
  auto* text_edit = widget->findChild<QPlainTextEdit*>("cardTextEdit");
  auto* eval_mode = widget->findChild<QLabel*>("cardEvalModeLabel");
  auto* dmg_per_e = widget->findChild<QLabel*>("cardDmgPerEnergyLabel");
  auto* blk_per_e = widget->findChild<QLabel*>("cardBlkPerEnergyLabel");
  auto* win_delta = widget->findChild<QLabel*>("cardWinDeltaLabel");
  auto* tempo_delta = widget->findChild<QLabel*>("cardTempoDeltaLabel");
  auto* warnings_list = widget->findChild<QListWidget*>("cardOutlierWarningsList");
  auto* json_preview = widget->findChild<QPlainTextEdit*>("cardJsonPreview");

  check(template_combo && id_edit && name_edit && cost_spin && dmg_spin && blk_spin &&
            drw_spin && eng_spin && text_edit && eval_mode && dmg_per_e && blk_per_e &&
            win_delta && tempo_delta && warnings_list && json_preview,
        "all card designer widgets present");

  CardCatalog catalog;
  catalog.notice = "Hand-authored card designer only.";
  catalog.rp_sim_available = true;
  catalog.rp_sim_status = "rp_sim binary ready (live simulation)";
  catalog.loadouts = {"p_a_start", "p_a_full"};
  catalog.encounters = {"stage_3/michiko_izumi_tsuki.json", "sample_encounter.json"};
  CardDraft blank;
  CardDraft strike;
  strike.id = "strike";
  strike.name = "Strike";
  strike.cost = 1;
  strike.damage = 6;
  strike.text = "Deal 6 damage to one enemy";
  strike.source = "p_a";
  catalog.templates = {blank, strike};
  widget->apply_card_catalog(catalog);

  check(template_combo->count() == 2, "template combo populated");
  template_combo->setCurrentIndex(1);
  check(id_edit->text() == "strike", "selecting Strike sets card id");
  check(dmg_spin->value() == 6, "selecting Strike sets damage");

  int edit_signals = 0;
  int eval_signals = 0;
  QObject::connect(widget, &EconomyWidget::card_edited, [&](const CardDraft&) { ++edit_signals; });
  QObject::connect(widget, &EconomyWidget::evaluation_updated,
                   [&](const CardEvalResult&) { ++eval_signals; });

  // Hand-edit stats to trigger live balance metrics + outlier warnings.
  cost_spin->setValue(0);
  dmg_spin->setValue(12);
  blk_spin->setValue(4);
  drw_spin->setValue(1);
  eng_spin->setValue(1);
  text_edit->setPlainText("Deal 12 damage. Gain 4 block. Draw 1. Gain 1 energy.");
  QApplication::processEvents();

  check(edit_signals >= 5, "card_edited signal fired on hand edits");
  check(eval_signals >= 5, "evaluation_updated signal fired on hand edits");
  check(dmg_per_e->text().contains("24.00"), "dmg/E updated live");
  check(blk_per_e->text().contains("8.00"), "blk/E updated live");
  check(warnings_list->count() >= 2, "outlier warnings populated");
  check(json_preview->toPlainText().contains("\"cost\":0"), "JSON preview reflects hand edits");

  // Verify analytical fallback labeling when rp_sim is absent.
  CardEvalResult fallback = evaluate_card_locally(widget->current_card_draft());
  fallback.evaluator_mode = "analytical_fallback";
  fallback.rp_sim_available = false;
  fallback.evaluator_label = "Analytical fallback (rp_sim binary absent)";
  widget->apply_card_eval_result(fallback);
  check(eval_mode->text().contains("Analytical fallback"), "fallback mode clearly labeled");

  // Verify live rp_sim mode labeling and delta display.
  CardEvalResult sim_res = fallback;
  sim_res.evaluator_mode = "rp_sim";
  sim_res.rp_sim_available = true;
  sim_res.evaluator_label = "Live rp_sim (greedy, 16 games, seed 7)";
  sim_res.metrics.win_rate_baseline = 0.8125;
  sim_res.metrics.win_rate_with_card = 0.9375;
  sim_res.metrics.win_rate_delta = 0.125;
  sim_res.metrics.avg_turns_baseline = 11.94;
  sim_res.metrics.avg_turns_with_card = 9.25;
  sim_res.metrics.tempo_delta = 2.69;
  widget->apply_card_eval_result(sim_res);
  check(eval_mode->text().contains("Live rp_sim"), "rp_sim mode clearly labeled");
  check(win_delta->text().contains("+12.5 pp"), "win-rate delta rendered");
  check(tempo_delta->text().contains("+2.69 turns"), "tempo delta rendered");

  if (!screenshot_dir.isEmpty()) {
    QDir().mkpath(screenshot_dir);
    widget->resize(1280, 800);
    widget->show();
    apply_theme_for_capture(widget, "velvet");
    QApplication::processEvents();
    widget->grab().save(screenshot_dir + "/economy_card_designer_velvet.png");

    apply_theme_for_capture(widget, "parchment");
    QApplication::processEvents();
    widget->grab().save(screenshot_dir + "/economy_card_designer_parchment.png");
    widget->hide();
  }

  if (failures == 0) std::cout << "economy_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
