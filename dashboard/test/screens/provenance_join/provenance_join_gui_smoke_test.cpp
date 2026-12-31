#include "screens/provenance_join/provenance_join_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTest>

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  rp::dashboard::provenance_join::ProvenanceJoinWidget widget;
  widget.resize(900, 640);
  widget.show();

  rp::dashboard::provenance_join::JoinView view;
  view.image = "sample_seed_47.png";
  view.links = {
      {"seed", "11", "recorded", "png-metadata", true},
      {"seed", "47", "guessed", "filename", false},
  };
  view.facts_text = "seed: 11 (recorded)\nsampler: unknown (unknown)";
  view.guessed_text = "guessed seed=47";
  widget.apply_join(view);

  auto* table = widget.findChild<QTableWidget*>("provenanceJoinTable");
  auto* facts = widget.findChild<QLabel*>("provenanceJoinFacts");
  auto* guessed = widget.findChild<QLabel*>("provenanceJoinGuessed");
  auto* rerun = widget.findChild<QPlainTextEdit*>("provenanceJoinRerunView");
  if (!table || table->rowCount() != 2) qFatal("join table missing rows");
  if (table->item(1, 2)->text() != "guessed") qFatal("guessed link not labelled");
  if (!facts->text().contains("seed: 11 (recorded)")) qFatal("fact seed missing");
  if (facts->text().contains("47")) qFatal("guessed seed shown as fact");
  if (!guessed->text().contains("guessed seed=47")) qFatal("guessed list missing");

  rp::dashboard::provenance_join::RerunPreview preview;
  preview.complete = true;
  preview.matches_original = true;
  preview.queued = true;
  preview.submission_text = "{\"seed\":11}";
  widget.apply_rerun(preview);
  if (!rerun->toPlainText().contains("queued: false")) qFatal("preview queued a job");
  if (!rerun->toPlainText().contains("matches original: true")) qFatal("preview mismatch");
  return 0;
}
