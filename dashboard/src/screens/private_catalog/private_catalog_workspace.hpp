#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

#include "net/api_client.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QTableWidget;

namespace rp::dashboard::private_catalog {

// All private display state, including edits and request callbacks, is scoped to this widget.
class CatalogWorkspace : public QWidget {
 public:
  using Fetch = std::function<void(const QString&, const QJsonObject&, ApiCallback)>;
  explicit CatalogWorkspace(Fetch fetch, QWidget* parent);
  void open();

 private:
  using JsonDone = std::function<void(const QJsonObject&)>;
  void query(const QJsonObject& request, JsonDone done);
  void load_overview(const QString& selected_ref = {});
  QWidget* make_references();
  QWidget* make_cards();
  QWidget* make_trace();
  QWidget* make_seed();
  void select_ref();
  void load_card();
  void show_curator_fields();
  void load_trace();
  void load_seed();
  void mutate(const QJsonObject& request, std::function<void()> refresh);
  QString ref_id() const;

  Fetch fetch_;
  QJsonArray refs_;
  QJsonArray cards_;
  QJsonObject card_;
  quint64 ref_request_ = 0, card_request_ = 0, trace_request_ = 0;
  bool loading_choices_ = false, writing_ = false;
  QLabel* message_;
  QListWidget* references_;
  QWidget* ref_fields_;
  QLabel* preview_;
  QLineEdit* label_;
  QLineEdit* note_;
  QComboBox* card_choice_;
  QComboBox* donor_ref_;
  QComboBox* slot_;
  QLineEdit* attribution_;
  QComboBox* decision_;
  QLineEdit* reason_;
  QComboBox* other_;
  QLineEdit* distinction_;
  QWidget* card_fields_;
  QComboBox* trace_direction_;
  QComboBox* trace_start_;
  QTableWidget* trace_rows_;
  QTableWidget* seed_rows_;
  QLabel* seed_counts_;
};

}  // namespace rp::dashboard::private_catalog
