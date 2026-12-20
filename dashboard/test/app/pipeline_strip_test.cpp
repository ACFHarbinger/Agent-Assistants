#include "app/pipeline_status_strip.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QPushButton>

#include <cassert>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    QApplication app(argc, argv);

    rp::dashboard::PipelineStatusStrip strip;
    assert(strip.isHidden());

    // Terminal-only jobs keep the strip hidden.
    strip.apply_pipeline_jobs_json(
        R"({"jobs":[{"id":"done-1","kind":"stitch","state":"succeeded","progress":1.0}]})");
    assert(strip.active_jobs().empty());
    assert(strip.isHidden());

    // Active jobs display progress and allow cancel for the exact selected job ID.
    QString cancelled_id;
    QObject::connect(&strip, &rp::dashboard::PipelineStatusStrip::cancel_requested, &strip,
                     [&](const QString& id) { cancelled_id = id; });

    strip.apply_pipeline_jobs_json(R"({"jobs":[
        {"id":"extract-abc123","kind":"extract","state":"running","progress":0.42,"status_text":"frame 42/100"},
        {"id":"stitch-def456","kind":"stitch","state":"queued","progress":-1},
        {"id":"old-done","kind":"crawl","state":"cancelled"}
    ]})");
    assert(strip.active_jobs().size() == 2);
    assert(!strip.isHidden());
    assert(strip.summary_text().contains("extract"));
    assert(strip.summary_text().contains("42%"));
    assert(strip.summary_text().contains("+1 more"));
    assert(strip.selected_job_id() == "extract-abc123");
    assert(strip.cancel_button()->isEnabled());

    strip.cancel_button()->click();
    assert(cancelled_id == "extract-abc123");

    // Cancelling state disables cancel button.
    strip.apply_pipeline_jobs_json(R"({"jobs":[
        {"id":"extract-abc123","kind":"extract","state":"cancelling","progress":0.45}
    ]})");
    assert(!strip.cancel_button()->isEnabled());
    assert(strip.cancel_button()->text().contains("Cancelling"));

    // Returning to idle hides the strip again.
    strip.apply_pipeline_jobs_json(R"({"jobs":[]})");
    assert(strip.isHidden());

    std::cout << "pipeline_strip_test: ALL PASSED\n";
    return 0;
}
