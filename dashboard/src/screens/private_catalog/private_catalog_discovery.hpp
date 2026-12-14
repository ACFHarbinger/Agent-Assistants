#pragma once

#include "private_catalog_workspace.hpp"

class QPushButton;
class QSpinBox;
class QTimer;

namespace rp::dashboard::private_catalog {

// One instance per unlocked workspace. The transport scopes all replies to that workspace.
class DiscoveryPage final : public QWidget {
 public:
  enum class Destination { Reference, Trace, Review };
  using Navigate = std::function<void(const QString&, Destination)>;
  DiscoveryPage(CatalogWorkspace::Fetch fetch, Navigate navigate, QWidget* parent);
  void set_choices(const QJsonArray& refs, const QJsonArray& cards, bool hybrid_available);
  void use_seed(const QString& ref);
  QString selected_card() const;
  void invalidate();
  void search();

 private:
  void update_blend();
  void schedule();
  void populate(const QJsonObject& response);
  void compare(int row);
  void preview(QLabel* target, const QString& id);

  CatalogWorkspace::Fetch fetch_;
  QTimer* debounce_;
  QLineEdit *include_, *exclude_;
  QComboBox *seed_, *family_, *card_, *vocabulary_;
  QWidget* blend_;
  QCheckBox* hybrid_;
  QSpinBox *tags_, *dino_, *siglip_;
  QJsonObject weights_;
  QTableWidget* results_;
  QLabel *status_, *seed_image_, *result_image_, *details_, *heading_;
  QPushButton *open_, *trace_, *review_;
  quint64 search_serial_ = 0, selection_serial_ = 0;
  QString selection_;
  QStringList query_tags_;
};

}  // namespace rp::dashboard::private_catalog
