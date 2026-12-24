#include "screens/dataset/dataset_screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>

#include <cassert>
#include <iostream>

using rp::dashboard::dataset::DatasetWidget;

int main(int argc, char* argv[]) {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    QApplication app(argc, argv);

    DatasetWidget w;

    // Fire two requests: seq1 for ds-alpha (old), seq2 for ds-beta (new).
    const uint64_t seq_old = w.begin_stats_request("ds-alpha");
    const uint64_t seq_new = w.begin_stats_request("ds-beta");
    assert(seq_new > seq_old);

    const std::string body_new =
        R"({"route":"/catalog/stats","id":"ds-beta","dataset":"ds-beta","images":200,"filter_pass_rate":0.96})";
    const std::string body_old =
        R"({"route":"/catalog/stats","id":"ds-alpha","dataset":"ds-alpha","images":10,"filter_pass_rate":0.50})";
    const std::string body_mismatch =
        R"({"route":"/catalog/stats","id":"ds-gamma","dataset":"ds-gamma","images":999,"filter_pass_rate":0.99})";

    // Reverse completion: newer arrives first, stale earlier arrives second.
    assert(w.apply_stats_json_for_request(seq_new, "ds-beta", body_new));
    assert(w.has_stats());
    assert(w.stats().id == "ds-beta");
    assert(w.stats().images == 200);

    // Stale completion MUST be rejected and MUST NOT overwrite ds-beta.
    assert(!w.apply_stats_json_for_request(seq_old, "ds-alpha", body_old));
    assert(w.stats().id == "ds-beta");
    assert(w.stats().images == 200);

    // Even with the active sequence number, a mismatched dataset id MUST be rejected.
    assert(!w.apply_stats_json_for_request(seq_new, "ds-beta", body_mismatch));
    assert(w.stats().id == "ds-beta");
    assert(w.stats().images == 200);

    std::cout << "dataset_race_test: ALL PASSED\n";
    return 0;
}
