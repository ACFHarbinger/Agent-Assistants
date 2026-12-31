#include "screens/dataset/dataset_screen.hpp"

#include <QApplication>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <cassert>
#include <clocale>
#include <filesystem>
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::dataset;

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");

    const auto tmp = std::filesystem::temp_directory_path() / "rp-dataset-gui-smoke";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);

    rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
    DatasetWidget w;
    w.set_api_client(&api);
    w.set_data_root(tmp.string());
    const bool ok = w.apply_stats_json(R"({
      "route": "/catalog/stats",
      "images": 120,
      "by_review_state": {"approved": 90, "pending": 30},
      "by_content_tier": {"T0": 80, "T1": 40},
      "by_media_type": {"still": 100, "stitch": 20},
      "tag_histogram": [{"tag": "1girl", "count": 115}],
      "missing_captions": 3,
      "near_dup_clusters": 2,
      "widths": [512, 1920],
      "aesthetic_waifu_v3": {"min": 0.4, "max": 0.9, "mean": 0.72},
      "filter_pass_rate": 0.85,
      "blocking_tags": [{"tag": "blurry", "count": 5}],
      "allowlist_as_blocker": ["ribbon"],
      "skip_log_by_rule": {"short_side": 4},
      "list_version": "v2"
    })");
    assert(ok && w.has_stats());
    assert(w.stats().images == 120);
    assert(pass_rate_below_alarm(w.stats().filter_pass_rate));
    assert(has_allowlist_defect(w.stats()));

    assert(w.apply_warnings_json(R"({
      "warnings": [
        {"image":"a.png","bucket":"inbox","code":"missing_caption","message":"caption is empty"},
        {"image":"","bucket":"kept","code":"soft","message":"unnamed"}
      ]
    })"));
    assert(w.finding_card_count() == 2);
    assert(w.cards()[0].warning.code == "missing_caption");
    assert(w.cards()[0].warning.message == "caption is empty");
    assert(w.finding_action_button_count() == 1);
    auto* select = w.findChild<QPushButton*>("datasetFindingSelect");
    assert(select);
    select->click();
    assert(w.selected_images().size() == 1 && w.selected_images()[0] == "a.png");

    FieldChange change;
    change.asset = "demo";
    change.field = "caption";
    change.old_value = "old";
    change.new_value = "new";
    change.expected_effect = "clearer";
    assert(w.note_field_change(change));
    assert(w.record_edit_verdict(EditVerdict::Same));
    assert(w.note_field_change(change));
    assert(w.record_edit_verdict(EditVerdict::Same));
    assert(w.structural_hint().find("structural change") != std::string::npos);
    assert(w.citation().find("caption=Same") != std::string::npos);

    w.begin_review_timing("a.png");
    assert(w.end_review_timing());
    const std::string today = utc_now_iso().substr(0, 10);
    const auto sums = sum_review_ms_for_week(load_review_spans(tmp.string()), today);
    assert(sums.find("a.png") != sums.end());

    std::filesystem::remove_all(tmp);
    return 0;
}
