#include "library_dedup.hpp"

#include <QDialog>
#include <QVBoxLayout>

#include "screens/deduplicator/screen.hpp"

namespace rp::dashboard::private_catalog {
namespace {

class DedupDialog final : public QDialog {
 public:
  explicit DedupDialog(QWidget* parent) : QDialog(parent) {
    setObjectName("libraryDedupDialog");
    setWindowTitle("Review duplicate images");
    resize(1060, 740);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(review_);
  }

  void reject() override {
    if (!review_->busy()) QDialog::reject();
  }

 private:
  deduplicator::DeduplicatorWidget* review_ = new deduplicator::DeduplicatorWidget(this, true);
};

}  // namespace

void openLibraryDedup(QWidget* parent) {
  DedupDialog dialog(parent);
  dialog.exec();
}

}  // namespace rp::dashboard::private_catalog
