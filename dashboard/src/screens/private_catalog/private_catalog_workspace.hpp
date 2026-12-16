#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

#include "net/api_client.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTabWidget;

namespace rp::dashboard::private_catalog {

class DiscoveryPage;
class LibraryPage;

// All private display state, including edits and request callbacks, is scoped to this widget.
class CatalogWorkspace : public QWidget {
 public:
  using Fetch = std::function<void(const QString&, const QJsonObject&, ApiCallback)>;
  explicit CatalogWorkspace(Fetch fetch, QWidget* parent, bool personal = false);
  void open();

 private:
  using JsonDone = std::function<void(const QJsonObject&)>;
  void query(const QJsonObject& request, JsonDone done);
  void load_overview(const QString& selected_ref = {});
  void apply_overview(const QJsonObject& overview, const QString& selected_ref = {});
  QWidget* make_references(bool personal);
  void add_reference();
  QWidget* make_cards();
  QWidget* make_review_queue();
  void refresh_review_queue();
  void open_queued_review();
  QWidget* make_trace();
  QWidget* make_seed();
  void select_ref();
  void update_draft();
  void load_card(const QString& selected_ref = {});
  void show_curator_fields();
  using CardKey = QPair<QString, QString>;
  CardKey review_key() const;
  CardKey pair_key() const;
  void show_attribution();
  void show_distinction();
  void update_card_drafts();
  void update_reference_choices();
  void load_trace();
  void load_seed();
  void clear_reports();
  void refresh_visible_report();
  void confirmDeleteReference(const QString& id, QWidget* host, bool personal);
  void mutate(const QJsonObject& request, std::function<void()> refresh);
  QString ref_id() const;

  Fetch fetch_;
  QString diskNotice_;
  QJsonArray refs_;
  QJsonArray cards_;
  QJsonObject card_;
  quint64 overview_request_ = 0, ref_request_ = 0, card_request_ = 0;
  quint64 trace_request_ = 0, seed_request_ = 0;
  bool loading_choices_ = false, writing_ = false;
  QTabWidget* pages_;
  DiscoveryPage* discovery_;
  LibraryPage* library_;
  QLabel* message_;
  QListWidget* references_;
  QWidget* ref_fields_;
  QLabel* preview_;
  struct ReferenceDraft {
    QString label, note, tags;
  };
  ReferenceDraft saved_;
  QHash<QString, ReferenceDraft> drafts_;
  QPushButton* discard_;
  QLineEdit* label_;
  QLineEdit* note_;
  QLineEdit* reviewed_tags_;
  QComboBox* card_choice_;
  struct ReviewDraft {
    QString decision, reason;
  };
  QHash<CardKey, ReviewDraft> review_drafts_;
  QHash<CardKey, QHash<QString, QString>> donor_drafts_;
  QHash<CardKey, QString> pair_drafts_;
  QPushButton* revert_review_;
  QPushButton* revert_donor_;
  QPushButton* revert_pair_;
  QTabWidget* card_tabs_;
  QComboBox* queue_filter_;
  QLabel* queue_totals_;
  QTableWidget* queue_rows_;
  QPushButton* queue_open_;
  QComboBox* donor_ref_;
  QCheckBox* candidates_only_;
  QComboBox* slot_;
  QLineEdit* attribution_;
  QComboBox* decision_;
  QLineEdit* reason_;
  QComboBox* other_;
  QLabel* form_id_;
  QLineEdit* distinction_;
  QWidget* card_fields_;
  QComboBox* trace_direction_;
  QComboBox* trace_start_;
  QTableWidget* trace_rows_;
  QLabel* trace_detail_;
  QTableWidget* seed_rows_;
  QLabel* seed_counts_;
};

}  // namespace rp::dashboard::private_catalog
