#pragma once

#include "workspace_model.hpp"
#include "pan_labeler_model.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include <QJsonObject>

#include <QImage>
#include <QWidget>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/screen.h"

#include "net/api_link.hpp"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QResizeEvent;
class QScrollArea;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTableWidget;
class QThreadPool;
class QTimer;

namespace rp::dashboard::stitch {

// Interactive QPainter Match Graph widget: dynamic unclipped height for span >= 4,
// haloed edge labels, color-coded inlier/weak/disabled dashed edges, clickable toggle.
class MatchGraphWidget : public QWidget {
    Q_OBJECT

  public:
    explicit MatchGraphWidget(QWidget* parent = nullptr);

    void set_layout_data(const MatchGraphLayout& layout);
    const MatchGraphLayout& layout_data() const { return layout_; }
    QSize sizeHint() const override;

  signals:
    void edge_toggled(const QString& edge_key);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

  private:
    MatchGraphLayout layout_;
};

// Interactive Hybrid HITL overlap canvas: draws Reference frame + Target frame
// at their effective poses with Onion-Skin / Difference / Checkerboard modes
// and drag-to-nudge dtx/dty feedback.
class HitlOverlayWidget : public QWidget {
    Q_OBJECT

  public:
    enum class BlendMode { OnionSkin, Difference, Checkerboard };

    explicit HitlOverlayWidget(QWidget* parent = nullptr);

    void set_pair(const QImage& ref_img, double ref_tx, double ref_ty, double ref_scale,
                  const QImage& tgt_img, double tgt_tx, double tgt_ty, double tgt_scale);
    void set_blend_mode(BlendMode mode);
    void set_alpha(double alpha);

  signals:
    void nudged_delta(double dx_px, double dy_px);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private:
    QImage ref_img_;
    QImage tgt_img_;
    double ref_tx_{0.0}, ref_ty_{0.0}, ref_scale_{1.0};
    double tgt_tx_{0.0}, tgt_ty_{0.0}, tgt_scale_{1.0};
    BlendMode blend_{BlendMode::OnionSkin};
    double alpha_{0.5};
    double last_scale_fit_{1.0};
    bool dragging_{false};
    QPointF last_pos_;
};

// Renders the overlap region of two frames with detected foreground animation clusters.
class ClusterPreviewWidget : public QWidget {
    Q_OBJECT

  public:
    explicit ClusterPreviewWidget(QWidget* parent = nullptr);

    void set_cluster_view(const QImage& base_img, const QImage& diff_overlay,
                          const std::vector<MotionClusterBox>& clusters,
                          int overlap_x, int overlap_y);

  protected:
    void paintEvent(QPaintEvent* event) override;

  private:
    QImage base_img_;
    QImage diff_overlay_;
    std::vector<MotionClusterBox> clusters_;
    int overlap_x_{0};
    int overlap_y_{0};
};

struct PanLabelUndoEntry {
    std::vector<PanCutMark> cuts;
    std::vector<PanSpanMark> pans;
    std::vector<PanSpanMark> suggestions;
    std::optional<int> pan_start;
    std::optional<int> pan_end;
    std::optional<int> trimming_suggestion_idx;
};

class PanLabelerWidget : public QWidget {
    Q_OBJECT

  public:
    enum class ViewMode { SideBySide = 0, Single = 1, OnionSkin = 2, MotionDiff = 3 };

    explicit PanLabelerWidget(QWidget* parent = nullptr);
    ~PanLabelerWidget() override;

    const PanLabelSession& session() const { return session_; }
    PanLabelSession& session() { return session_; }
    const PanSuggestionLoadReport& last_suggestion_report() const { return last_sug_report_; }
    void jump_to(int idx);
    bool load_folder_path(const QString& folder, int start_idx = 0, int end_idx = -1);
    bool save_to_dir(const QString& dir);
    bool load_suggestions_path(const QString& path);
    bool busy() const { return busy_; }
    bool side_by_side() const { return view_mode_ == ViewMode::SideBySide; }
    void set_side_by_side(bool on);
    ViewMode view_mode() const { return view_mode_; }
    void set_view_mode(ViewMode mode);
    bool filmstrip_paged() const { return filmstrip_paged_; }
    int filmstrip_page_size() const { return filmstrip_page_size_; }
    void set_filmstrip_paged(bool paged);
    void set_filmstrip_page_size(int page_size);
    std::vector<int> filmstrip_painted_indices() const;
    int filmstrip_decode_requests() const;
    QString feedback_text() const;
    bool can_undo() const { return !undo_stack_.empty(); }
    void undo();
    void step_suggestion(int direction);
    void accept_current_suggestion(const QString& axis_override = {});
    void reject_current_suggestion();
    void trim_current_suggestion();
    void toggle_playback();
    void toggle_cut_at(int after_idx);
    void save_labels();

  protected:
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

  private:
    void browse_folder();
    void browse_export_dir();
    void browse_suggestions();
    void load_folder();
    void cancel_work();
    void load_suggestions();
    void load_labels();
    void load_existing_for_folder();
    void refresh_preview();
    void refresh_lists();
    void refresh_all();
    void refresh_scrubber();
    void refresh_kpis();
    void refresh_triage_bar();
    void refresh_cut_gutter();
    void set_status(const QString& msg);
    void set_feedback(const QString& msg, const char* tone = "info");
    void set_busy(bool busy, const QString& status);
    void wait_until_idle();
    void push_undo();
    void mark_dirty(bool dirty);
    int selected_row() const;
    void jump_from_row(int row);
    void apply_inline_edit(int row);
    void delete_selected();
    int active_suggestion_index() const;
    void accept_selected_suggestion(const std::string& axis_override = {});
    void trim_selected_suggestion();
    void reject_selected_suggestion();
    void step_cut(int direction);
    void toggle_cut();
    void set_span_start();
    void set_span_end();
    void clear_span();
    void commit_axis(const std::string& axis);
    void request_preview(int idx, const QSize& bound);
    void apply_preview_image(int idx, const QImage& image, int generation);
    void compose_single_preview(const QImage& curr, const QImage* next);
    void apply_filmstrip_settings();
    void persist_filmstrip_settings();
    void refresh_filmstrip_page_label();
    void step_filmstrip_page(int direction);
    void on_playback_tick();
    void stop_playback();

    PanLabelSession session_;
    PanSuggestionLoadReport last_sug_report_;
    std::vector<PanLabelUndoEntry> undo_stack_;
    bool syncing_table_{false};
    bool syncing_scrubber_{false};
    bool busy_{false};
    bool dirty_{false};
    ViewMode view_mode_{ViewMode::SideBySide};
    bool filmstrip_paged_{false};
    int filmstrip_page_size_{64};
    int filter_mode_{0};  // 0=All, 1=Suggestions, 2=Pans, 3=Cuts
    bool loop_span_{false};
    int playback_fps_{8};
    std::atomic<int> work_generation_{0};
    QLineEdit* folder_edit_{nullptr};
    QLineEdit* suggestions_edit_{nullptr};
    QLineEdit* export_dir_edit_{nullptr};
    QSpinBox* start_spin_{nullptr};
    QSpinBox* end_spin_{nullptr};
    QSpinBox* jump_spin_{nullptr};
    QLabel* preview_left_header_{nullptr};
    QLabel* preview_right_header_{nullptr};
    QWidget* preview_right_card_{nullptr};
    QLabel* preview_{nullptr};
    QLabel* preview_next_{nullptr};
    QPushButton* cut_gutter_{nullptr};
    QLabel* feedback_banner_{nullptr};
    QPushButton* load_existing_btn_{nullptr};
    QLabel* kpi_hash_{nullptr};
    QLabel* kpi_counts_{nullptr};
    QLabel* kpi_dirty_{nullptr};
    QLabel* triage_summary_{nullptr};
    QLabel* draft_card_label_{nullptr};
    QLabel* status_{nullptr};
    QLabel* frame_label_{nullptr};
    QLabel* span_label_{nullptr};
    QTableWidget* marks_table_{nullptr};
    QWidget* overview_bar_{nullptr};
    QWidget* filmstrip_{nullptr};
    QSlider* scrubber_{nullptr};
    QProgressBar* progress_{nullptr};
    QPushButton* cancel_btn_{nullptr};
    QPushButton* save_btn_{nullptr};
    QPushButton* play_btn_{nullptr};
    QPushButton* cut_btn_{nullptr};
    QPushButton* clear_span_btn_{nullptr};
    QPushButton* commit_v_btn_{nullptr};
    QPushButton* commit_h_btn_{nullptr};
    QPushButton* undo_btn_{nullptr};
    QPushButton* accept_btn_{nullptr};
    QPushButton* accept_v_btn_{nullptr};
    QPushButton* accept_h_btn_{nullptr};
    QPushButton* trim_btn_{nullptr};
    QPushButton* reject_btn_{nullptr};
    QPushButton* del_btn_{nullptr};
    QPushButton* prev_sug_btn_{nullptr};
    QPushButton* next_sug_btn_{nullptr};
    QPushButton* preview_end_btn_{nullptr};
    QCheckBox* side_by_side_chk_{nullptr};
    QCheckBox* loop_span_chk_{nullptr};
    QComboBox* view_mode_combo_{nullptr};
    QComboBox* fps_combo_{nullptr};
    QComboBox* filter_combo_{nullptr};
    QComboBox* film_mode_combo_{nullptr};
    QSpinBox* film_page_spin_{nullptr};
    QPushButton* film_prev_page_{nullptr};
    QPushButton* film_next_page_{nullptr};
    QLabel* film_page_label_{nullptr};
    QTimer* play_timer_{nullptr};
    QThreadPool* pool_{nullptr};
    QObject* preview_bank_{nullptr};
    std::atomic<bool> cancel_{false};
};

class StitchWorkspaceWidget : public QWidget {
    Q_OBJECT

  public:
    explicit StitchWorkspaceWidget(QWidget* parent = nullptr);

    void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }

    void set_path_draft(const QString& path);
    void load_workspace(const QString& output_path);
    // Reloads the path currently in the box (health re-activation), or shows
    // the empty state when nothing has been loaded yet (#252).
    void reload_current();
    void apply_workspace_json(const std::string& json_text);
    void apply_saved_adjustments_json(const std::string& json_text);
    void apply_rerun_json(const std::string& json_text);

    // Programmatic accessors for verification & testing
    const WorkspaceData& data() const { return data_; }
    const std::optional<RerunResult>& rerun_result() const { return rerun_; }
    const std::vector<FramePairMotionSummary>& motion_summaries() const { return motion_summaries_; }
    const BlindAbSession& blind_ab() const { return blind_ab_; }
    QTabWidget* feature_tabs() { return tabs_; }
    PanLabelerWidget* pan_labeler() { return pan_labeler_; }
    EditValidationResult current_validation() const;

    void set_frame_delta(int frame_index, double dtx, double dty, double dscale = 0.0,
                         std::optional<bool> enabled = std::nullopt,
                         std::optional<std::string> note = std::nullopt);
    void save_and_rerun();
    void analyze_animation_clusters();
    void start_blind_ab(const QString& path_x, const QString& path_y,
                        std::optional<bool> force_swap = std::nullopt);
    void record_blind_ab_rating(const QString& preference, int score_a, int score_b,
                                bool a_torn_face, bool a_dup_body,
                                bool b_torn_face, bool b_dup_body,
                                const QString& note);
    void reveal_blind_ab();
    QString current_blind_pack_id() const;
    QString current_blind_inspect_uri() const;
    static QString blind_ratings_path();

  signals:
    void load_workspace_requested(const QString& output_path);
    void save_adjustments_requested(const QString& json_body);
    void rerun_requested(const QString& json_body);
    void inspect_ab_requested(const QString& target);
    void open_blind_packs_requested(const QString& pack_id);
    void status_message(const QString& msg);

  private slots:
    void on_browse_output();
    void on_load_clicked();
    void on_edge_toggled(const QString& key);
    void on_edge_table_changed(int row, int column);
    void on_table_cell_changed(int row, int column);
    void on_reset_all();
    void on_save_and_rerun();
    void on_load_rerun_output();
    void on_open_ab();
    void on_compare_pixels();

    // Hybrid HITL slots
    void on_hitl_selection_changed();
    void on_hitl_jump_worst();
    void on_hitl_nudge(double dx, double dy, double dscale);
    void on_hitl_toggle_enabled();

    // Animation Clusters slots
    void on_cluster_pair_selected();
    void on_cluster_disable_frame();
    void on_cluster_annotate_frame();

    // Blind A/B slots
    void on_ab_browse_x();
    void on_ab_browse_y();
    void on_ab_find_sibling();
    void on_ab_start_clicked();
    void on_ab_view_mode_changed();
    void on_ab_record_clicked();
    void on_ab_reveal_clicked();
    void on_ab_open_inspect_clicked();

  private:
    void build_match_graph_tab();
    void build_adjustments_tab();
    void build_hitl_tab();
    void build_clusters_tab();
    void build_blind_ab_tab();
    void build_pan_labeler_tab();
    void sync_panorama_chrome();

    void rebuild_graph();
    void rebuild_edge_table();
    void rebuild_table();
    void update_validation_ui();
    void update_adjustment_previews();
    void rebuild_hitl_combos();
    void refresh_hitl_canvas();
    void refresh_blind_ab_ui();
    void set_status(const QString& msg);

    void get_raw(const std::string& path,
                 std::function<void(bool, const QByteArray&, const QString&)> cb);
    void post_json_raw(const std::string& path, const std::string& body,
                       std::function<void(bool, const std::string&, const QString&)> cb);

    rp::dashboard::ApiLink api_{this};

    WorkspaceData data_;
    FrameEditsMap edits_;
    std::set<std::string> disabled_edges_;
    quint64 edit_generation_{0};
    quint64 workspace_load_generation_{0};
    std::optional<SavedAdjustmentsResult> saved_;
    std::optional<RerunResult> rerun_;
    std::vector<FramePairMotionSummary> motion_summaries_;
    BlindAbSession blind_ab_;
    QJsonObject ab_identity_;
    QLineEdit* ab_reviewer_edit_{nullptr};
    QLineEdit* ab_revision_edit_{nullptr};
    QCheckBox* ab_a_seam_chk_{nullptr};
    QCheckBox* ab_b_seam_chk_{nullptr};
    QLabel* unapplied_edges_label_{nullptr};
    std::vector<std::string> blind_history_;

    bool syncing_table_{false};
    bool syncing_edges_{false};

    // Shared header
    QWidget* panorama_bar_{nullptr};
    QLineEdit* path_edit_{nullptr};
    QLabel* summary_label_{nullptr};
    QLabel* status_label_{nullptr};
    rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
    int in_flight_ = 0;
    QTabWidget* tabs_{nullptr};

    // Tab 1: Match Graph
    QScrollArea* graph_scroll_{nullptr};
    MatchGraphWidget* graph_widget_{nullptr};
    QTableWidget* edges_table_{nullptr};

    // Tab 2: Adjustments
    QTableWidget* frames_table_{nullptr};
    QLabel* validation_label_{nullptr};
    QLabel* versions_label_{nullptr};
    QLabel* orig_preview_label_{nullptr};
    QLabel* rerun_preview_label_{nullptr};
    QLabel* result_label_{nullptr};
    QPushButton* rerun_btn_{nullptr};
    QPushButton* compare_pixels_btn_{nullptr};
    QPushButton* load_rerun_btn_{nullptr};
    QPushButton* ab_btn_{nullptr};

    // Tab 3: Hybrid HITL
    QComboBox* hitl_ref_combo_{nullptr};
    QComboBox* hitl_tgt_combo_{nullptr};
    QComboBox* hitl_blend_combo_{nullptr};
    HitlOverlayWidget* hitl_canvas_{nullptr};
    QLabel* hitl_pose_label_{nullptr};
    QLineEdit* hitl_note_edit_{nullptr};

    // Tab 4: Animation Clusters
    QSpinBox* cluster_thresh_spin_{nullptr};
    QLabel* cluster_summary_label_{nullptr};
    QTableWidget* cluster_table_{nullptr};
    ClusterPreviewWidget* cluster_preview_{nullptr};

    // Tab 5: Blind A/B
    QLineEdit* ab_x_edit_{nullptr};
    QLineEdit* ab_y_edit_{nullptr};
    QComboBox* ab_severity_a_{nullptr};
    QComboBox* ab_severity_b_{nullptr};
    QComboBox* ab_view_combo_{nullptr};
    QLabel* ab_img_a_label_{nullptr};
    QLabel* ab_img_b_label_{nullptr};
    QLabel* ab_title_a_label_{nullptr};
    QLabel* ab_title_b_label_{nullptr};
    QComboBox* ab_pref_combo_{nullptr};
    QSpinBox* ab_score_a_spin_{nullptr};
    QSpinBox* ab_score_b_spin_{nullptr};
    QCheckBox* ab_a_torn_chk_{nullptr};
    QCheckBox* ab_a_dup_chk_{nullptr};
    QCheckBox* ab_b_torn_chk_{nullptr};
    QCheckBox* ab_b_dup_chk_{nullptr};
    QLineEdit* ab_note_edit_{nullptr};
    QPushButton* ab_record_btn_{nullptr};
    QPushButton* ab_reveal_btn_{nullptr};
    QPushButton* ab_inspect_btn_{nullptr};
    QLabel* ab_result_label_{nullptr};

    // Tab 6: Pan & Cut Labeler
    PanLabelerWidget* pan_labeler_{nullptr};
};

class StitchWorkspaceScreen : public rp::dashboard::Screen {
  public:
    rp::dashboard::ScreenDescriptor descriptor() const override;
    QWidget* widget() override;
    void attach(const rp::dashboard::ScreenContext& ctx) override;
    void on_activated(const rp::dashboard::NavigationRequest& req) override;
    void on_deactivated() override;
    std::vector<rp::dashboard::ShortcutHint> shortcuts() const override;
    std::vector<rp::dashboard::ScreenCommand> commands() override;

  private:
    StitchWorkspaceWidget* widget_{nullptr};
    rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::stitch
