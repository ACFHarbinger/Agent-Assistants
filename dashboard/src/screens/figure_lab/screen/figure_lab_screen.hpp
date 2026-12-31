#pragma once
// Figure Lab screen (VIZ-STUDIO): measure a character's concept art and 3D model against her
// card, and preview other proportions in both at once. A draft tool for Overseer Cross; it
// writes no card, schema, catalog or status. What it stores (landmarks, proposals) goes to the
// studio store through /figure-lab/*.
//
// Layout (Studio tab):
//   left    subjects from GET /figure-lab/subjects (name, category, height, grades)
//   centre  the 2D canvas (concept from the subject's art_url, front/side) and the 3D view
//           (model bytes from GET /figure-lab/model, view picker) side by side, each with an
//           empty-state text when the subject has no concept or no model; the readings table
//           under them (band, 2D, 3D, confidence, scale basis, card grade or "no target")
//   right   sliders: height, and width + depth for bust, waist and hips; the waist:hip ratio
//           lock; ghost and opacity; overlay; reset; "Save as proposal"
// Trait map tab: GET /figure-lab/traitmap with x / y / split pickers.
//
// Both views get the same FigureProfile on every slider change. Slider press/release begin
// and end the frozen ruler on both views. Canvas landmark edits are POSTed (debounced).
//
// All requests go through ApiClient, or through a transport a test puts in its place.

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>

#include "core/screen.h"
#include "net/api_client.hpp"
#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/core/m3.hpp"
#include "screens/figure_lab/screen/figure_lab_api.hpp"
#include "screens/figure_lab/screen/figure_lab_m3.hpp"
#include "screens/figure_lab/screen/figure_lab_m4.hpp"

class QCheckBox;
class QComboBox;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QFormLayout;
class QVBoxLayout;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QTreeWidget;

namespace rp::dashboard::figure_lab {

class Pane2D;
class Pane3D;
class ArtInspector;
class SketchCheckPanel;
class TraitMapGrid;

// Slider ranges, in tenths of a percent (1000 = unchanged).
inline constexpr int kBandSliderMin = 850;
inline constexpr int kBandSliderMax = 1150;
inline constexpr int kHeightSliderMin = 900;
inline constexpr int kHeightSliderMax = 1100;
inline constexpr int kLandmarkPostDelayMs = 700;

class FigureLabWidget : public QWidget {
  Q_OBJECT

 public:
  using Transport = std::function<void(const ApiRequest&, ApiCallback)>;

  explicit FigureLabWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void set_transport(Transport transport);  // tests answer requests themselves
  void set_status_callback(std::function<void(const std::string&)> callback);

  void reload();           // subjects
  void reload_traitmap();  // with the pickers' fields
  bool subjects_loaded() const { return !subjects_.isEmpty(); }
  void show_studio();
  void show_traitmap();
  void show_sketch_check();
  SketchCheckPanel* sketch_check_panel() const { return sketch_check_; }

  // Selection. select_subject loads that subject; select_subjects selects several in the list
  // and loads the first (a trait-map cell click).
  bool select_subject(const QString& id);
  void select_subjects(const QStringList& ids);
  // Selects `id` now if the list holds it, else once the subjects reply has filled the list
  // (a navigation that arrives before the first reload has answered).
  void request_subject(const QString& id);
  QString pending_subject() const { return pending_id_; }
  QString current_id() const;
  QStringList selected_ids() const;
  const Subject* current_subject() const;
  const QVector<Subject>& subjects() const { return subjects_; }
  int concept_index() const { return concept_; }
  void set_art_mode(bool enabled);
  void set_art_reference(double height_cm, double tolerance);
  void choose_concept(int index);
  void ensure_art_model();
  void fetch_art_data(const QString& path, bool json, std::function<void(const LabReply&)> done);

 signals:
  void subjectsChanged();
  void leavingSubject();
  void subjectChanged(const QString& id);
  void conceptReady(const QString& key);

 public:

  // The profile both views were last given (sliders + band heights from landmarks).
  FigureProfile shared_profile() const { return shared_; }
  FigureProfile slider_profile() const;
  void reset_profile();
  void set_ratio_lock(bool on);
  bool ratio_locked() const;
  void set_side(bool side);
  void begin_edit();  // slider press: frozen ruler on both views
  void end_edit();    // slider release

  // Proposal: which view's readings make before/after. 0 = 2D concept, 1 = 3D model.
  void set_proposal_source(int source);
  int proposal_source() const;
  QString proposal_asset() const;
  QJsonObject proposal_body_now(const QString& note) const;
  void save_proposal();

  // Landmarks: POST now if an edit is waiting (otherwise the debounce timer does it).
  void flush_landmarks();
  bool landmarks_pending() const { return landmark_timer_.isActive(); }
  QString concept_asset() const { return concept_asset_; }
  bool concept_may_be_masked() const { return safe_image_; }
  QString model_asset() const { return model_asset_; }

  void refresh_readings();
  void replay_proposal();
  void show_evidence(int row, int column);
  void measure_makers();
  void refresh_m3();
  void apply_m3_profile(FigureProfile profile);
  M3Panel* m3_panel() const { return m3_; }
  void refresh_m4();
  void apply_m4_profile(FigureProfile profile);
  M4Panel* m4_panel() const { return m4_; }

  // Parts, for tests and screenshots.
  Pane2D* pane2d() const { return pane2d_; }
  Pane3D* pane3d() const { return pane3d_; }
  QSlider* height_slider() const { return height_; }
  QSlider* band_slider(Band band, bool depth) const;
  QCheckBox* ratio_lock_box() const { return ratio_lock_; }
  QPushButton* save_button() const { return save_; }
  QLineEdit* note_edit() const { return note_; }
  QLabel* reply_label() const { return reply_; }
  QLabel* status_label() const { return status_; }
  QLabel* budget_label() const { return budget_; }
  QLabel* honest_label() const { return honest_; }
  QLabel* evidence_label() const { return evidence_; }
  QLabel* empty2d_label() const { return empty2d_; }
  QLabel* empty3d_label() const { return empty3d_; }
  bool showing_canvas() const;
  bool showing_model() const;
  QTableWidget* readings_table() const { return readings_; }
  QTreeWidget* subject_list() const { return subjects_list_; }
  QTabWidget* tabs() const { return tabs_; }
  TraitMapGrid* trait_grid() const { return grid_; }
  QLabel* unknown_label() const { return unknown_; }
  QListWidget* empty_cells() const { return empty_list_; }
  QComboBox* x_picker() const { return x_box_; }
  QComboBox* y_picker() const { return y_box_; }
  QComboBox* split_picker() const { return split_box_; }

 private:
  QWidget* build_studio();
  QWidget* build_sliders();
  QWidget* build_traitmap();
  void keyPressEvent(QKeyEvent* event) override;
  QSlider* make_slider(int lo, int hi);
  void connect_slider(QSlider* slider, QLabel* value);

  void request(const QByteArray& verb, const QString& path, const QJsonObject* body,
               bool json, int timeout_ms, std::function<void(const LabReply&)> done,
               const QString& what);
  void send(const ApiRequest& request, ApiCallback callback);
  void set_status(const QString& text);

  void apply_subjects(const QVector<Subject>& subjects);
  void reset_views();  // drop the shown concept, model and their state; replies in flight go stale
  void load_subject(int index);
  void load_concept(int index);
  void load_model(int index);
  void load_concept_landmarks();
  void load_model_landmarks();
  void apply_image(const QByteArray& bytes);
  void post_landmarks();
  void on_landmarks_changed();
  void on_slider_moved(QSlider* slider);
  void push_profile();
  void update_empty_states();
  void apply_traitmap(const TraitMap& map);
  void refresh_pickers(const TraitMap* map);

  ApiClient* api_ = nullptr;
  Transport transport_;
  std::function<void(const std::string&)> status_callback_;

  QVector<Subject> subjects_;
  QString pending_id_;  // asked for before the list was filled
  int current_ = -1;
  int concept_ = -1;
  int model_ = -1;
  QString concept_asset_;
  QString model_asset_;
  QString image_sha_;
  // The concept was fetched with Safe Share on: /cast/art may have sent a mask in place of
  // any art that is not T0, so its marks and 2D readings are not saved. Bytes whose sha256
  // equals the card's lock are the art itself, so they are not counted as a mask.
  bool safe_image_ = false;
  QString image_note_;  // e.g. the served bytes do not match the card's lock sha256
  QJsonObject last_landmarks_;  // canvas JSON last loaded or saved for concept_asset_
  // Model landmarks (GET only): band heights and which were placed.
  std::optional<std::array<double, 3>> model_bands_;
  std::array<bool, 3> model_placed_{false, false, false};
  FigureProfile shared_;
  double lock_ratio_ = 1.0;  // waist width factor / hip width factor while locked
  bool applying_ = false;    // loading landmarks or an image: not a user edit
  bool pushing_ = false;
  bool syncing_ = false;     // the ratio lock moves a slider
  int edits_ = 0;            // sliders held down
  std::optional<TraitMap> traitmap_;
  bool traitmap_requested_ = false;

  quint64 subjects_gen_ = 0;
  quint64 subject_gen_ = 0;
  quint64 concept_gen_ = 0;
  quint64 model_gen_ = 0;
  quint64 traitmap_gen_ = 0;
  quint64 proposal_gen_ = 0;
  QTimer landmark_timer_;
  QTimer readings_timer_;

  QTabWidget* tabs_ = nullptr;
  bool art_mode_ = false;
  ArtInspector* art_inspector_ = nullptr;
  QVBoxLayout* controls_ = nullptr;
  QFormLayout* shape_form_ = nullptr;
  QWidget* view3d_box_ = nullptr;
  QWidget* lower_panel_ = nullptr;
  QWidget* proposal_group_ = nullptr;
  void update_art_controls();
  QTreeWidget* subjects_list_ = nullptr;
  QComboBox* concept_box_ = nullptr;
  QComboBox* side_box_ = nullptr;
  QPushButton* fit_edges_ = nullptr;
  QStackedWidget* stack2d_ = nullptr;
  QLabel* empty2d_ = nullptr;
  QComboBox* model_box_ = nullptr;
  QComboBox* view_box_ = nullptr;
  QCheckBox* turntable_ = nullptr;
  QStackedWidget* stack3d_ = nullptr;
  QLabel* empty3d_ = nullptr;
  Pane2D* pane2d_ = nullptr;
  Pane3D* pane3d_ = nullptr;
  QTableWidget* readings_ = nullptr;
  QLabel* budget_ = nullptr;
  QLabel* honest_ = nullptr;
  QLabel* evidence_ = nullptr;
  QCheckBox* heels_ = nullptr;
  QCheckBox* mirror_ = nullptr;
  QCheckBox* parts_ = nullptr;
  QPushButton* replay_ = nullptr;
  std::optional<double> heel_offset_;
  std::optional<double> maker_score_a_;
  std::optional<double> maker_score_b_;
  std::array<double, 3> shared_bands_{0.72, 0.62, 0.52};

  QSlider* height_ = nullptr;
  std::array<QSlider*, 3> width_{};
  std::array<QSlider*, 3> depth_{};
  QCheckBox* ratio_lock_ = nullptr;
  QCheckBox* ghost_ = nullptr;
  QSlider* ghost_opacity_ = nullptr;
  QCheckBox* overlay_ = nullptr;
  QPushButton* reset_ = nullptr;
  QComboBox* source_box_ = nullptr;
  QLineEdit* note_ = nullptr;
  QPushButton* save_ = nullptr;
  QLabel* reply_ = nullptr;
  QLabel* status_ = nullptr;

  QComboBox* x_box_ = nullptr;
  QComboBox* y_box_ = nullptr;
  QComboBox* split_box_ = nullptr;
  TraitMapGrid* grid_ = nullptr;
  QLabel* unknown_ = nullptr;
  QListWidget* empty_list_ = nullptr;
  QLabel* traitmap_status_ = nullptr;
  M3Panel* m3_ = nullptr;
  M4Panel* m4_ = nullptr;
  SketchCheckPanel* sketch_check_ = nullptr;
  double lineup_station_ = 0.62;
};

class FigureLabScreen : public rp::dashboard::Screen {
 public:
  explicit FigureLabScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  FigureLabWidget* lab_widget() const { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;
  std::vector<rp::dashboard::ScreenCommand> commands() override;
  std::vector<rp::dashboard::ShortcutHint> shortcuts() const override;

 private:
  FigureLabWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::figure_lab
