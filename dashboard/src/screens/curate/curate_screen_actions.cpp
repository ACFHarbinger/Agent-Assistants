#include "curate_screen.hpp"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

namespace rp::dashboard::curate {

void CurateWidget::on_create_set() {
    const std::string name = new_set_name_->text().trimmed().toStdString();
    if (name.empty()) return;
    post_json_str(sets_url(), create_set_request_json(name),
                  [this](bool ok, const std::string& body, const QString& err) {
                      if (!ok) {
                          set_status("Create set failed: " + err);
                          return;
                      }
                      new_set_name_->clear();
                      apply_art_set_json(body);
                      refresh_all();
                  });
}

void CurateWidget::on_set_selected() {
    auto* item = sets_list_->currentItem();
    if (!item) return;
    load_set_detail(item->data(Qt::UserRole).toString().toStdString());
}

void CurateWidget::on_upload_png() {
    if (!current_set_.has_value()) return;
    const QString path = QFileDialog::getOpenFileName(this, "Upload PNG to Set", QString(), "PNG Images (*.png)");
    if (path.isEmpty()) return;
    upload_png_file(path);
}

void CurateWidget::upload_png_file(const QString& path) {
    if (!current_set_.has_value() || path.isEmpty()) return;
    QByteArray png_bytes;
    QImage img(path);
    if (!img.isNull()) {
        // Normalize to 8-bit RGB/RGBA PNG so 16-bit HEVC-extracted or indexed PNGs
        // pass the stdlib control server's 8-bit PNG decoder cleanly.
        const QImage norm = img.convertToFormat(
            img.hasAlphaChannel() ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
        QBuffer buf(&png_bytes);
        buf.open(QIODevice::WriteOnly);
        norm.save(&buf, "PNG");
    } else {
        QFile fh(path);
        if (!fh.open(QIODevice::ReadOnly)) {
            set_status("Could not open PNG file.");
            return;
        }
        png_bytes = fh.readAll();
    }
    const std::string safe_name = sanitize_upload_name(QFileInfo(path).fileName().toStdString());
    const std::string set_id = current_set_->id;

    // Server reads X-Image-Name header with raw image/png bytes (control/src/server/handler.py).
    rp::dashboard::ApiRequest request;
    request.verb = "POST";
    request.path = QString::fromStdString(set_image_upload_url(set_id));
    request.body = png_bytes;
    request.content_type = "image/png";
    request.headers = {{kImageNameHeaderTitle, QByteArray::fromStdString(safe_name)}};

    QPointer<CurateWidget> guard(this);
    api_.send(request, [guard](const rp::dashboard::ApiResponse& r) {
        const bool ok = r.ok;
        const QString err = r.json.object().value("error").toString(r.transport_error);
        if (!guard) return;
        if (!ok) {
            guard->set_status("PNG upload failed: " + err);
            return;
        }
        guard->set_status("Uploaded PNG into set.");
        guard->refresh_all();
    });
}

void CurateWidget::on_save_caption() {
    if (!editing_) return;
    const std::string set_id = editing_->set;
    post_json_str(set_url(set_id) + "/caption",
                  caption_request_json(editing_->image, caption_edit_->toPlainText().toStdString()),
                  [this, set_id](bool ok, const std::string&, const QString& err) {
                      if (!ok) set_status("Caption save failed: " + err);
                      else {
                          set_status("Caption saved.");
                          reload_if_open(set_id);
                      }
                  });
}

void CurateWidget::on_save_tags() {
    if (!editing_) return;
    const std::string set_id = editing_->set;
    post_json_str(set_url(set_id) + "/tags",
                  tags_request_json(editing_->image, split_tags(tags_edit_->text())),
                  [this, set_id](bool ok, const std::string&, const QString& err) {
                      if (!ok) set_status("Tags save failed: " + err);
                      else {
                          set_status("Tags saved.");
                          reload_if_open(set_id);
                      }
                  });
}

void CurateWidget::on_save_rating() {
    if (!editing_) return;
    const int rating = rating_spin_->value();
    if (!is_valid_rating(rating)) return;
    const std::string set_id = editing_->set;
    post_json_str(set_url(set_id) + "/rating",
                  rating_request_json(editing_->image, rating),
                  [this, set_id](bool ok, const std::string&, const QString& err) {
                      if (!ok) set_status("Rating save failed: " + err);
                      else {
                          set_status("Overseer rating saved.");
                          reload_if_open(set_id);
                      }
                  });
}

void CurateWidget::on_move_bucket(int bucket_idx) {
    const auto img = selected_image();
    if (!current_set_.has_value() || !img.has_value()) return;
    const Bucket target = (bucket_idx == 1) ? Bucket::Kept : (bucket_idx == 2 ? Bucket::Rejected : Bucket::Inbox);
    const std::string set_id = current_set_->id;
    post_json_str(set_url(set_id) + "/move",
                  move_request_json(img->name, target),
                  [this, set_id, target](bool ok, const std::string&, const QString& err) {
                      if (!ok) set_status("Move failed: " + err);
                      else {
                          set_status("Moved image to " + QString::fromStdString(bucket_id(target)));
                          reload_if_open(set_id);
                      }
                  });
}

void CurateWidget::on_check_warnings() {
    if (!current_set_.has_value()) return;
    get_raw(set_warnings_url(current_set_->id), [this](bool ok, const QByteArray& bytes, const QString& err) {
        if (!ok) set_status("Warnings request failed: " + err);
        else apply_warnings_json(bytes.toStdString());
    });
}

void CurateWidget::on_check_diversity() {
    if (!current_set_.has_value()) return;
    get_raw(set_diversity_url(current_set_->id), [this](bool ok, const QByteArray& bytes, const QString& err) {
        if (!ok) set_status("Diversity request failed: " + err);
        else apply_diversity_json(bytes.toStdString());
    });
}

void CurateWidget::on_promote_set() {
    if (!current_set_.has_value()) return;
    post_json_str(set_url(current_set_->id) + "/promote",
                  promote_request_json(promote_adult_check_->isChecked()),
                  [this](bool ok, const std::string&, const QString& err) {
                      if (!ok) set_status("Promote failed: " + err);
                      else set_status("Promoted kept images to training manifest.");
                  });
}

void CurateWidget::on_refresh_catalog() {
    const std::string state_filter = catalog_state_combo_->currentData().toString().toStdString();
    catalog_images_.clear();
    rebuild_catalog_table();
    fetch_catalog_page(state_filter, "", 0, ++catalog_epoch_);
}

void CurateWidget::fetch_catalog_page(const std::string& state_filter, const std::string& cursor,
                                      int pages, unsigned epoch) {
    get_raw(catalog_images_url(state_filter, 200, cursor),
            [this, state_filter, pages, epoch](bool ok, const QByteArray& bytes, const QString& err) {
                if (epoch != catalog_epoch_) return;
                if (!ok) {
                    catalog_status_label_->setText("Catalog unavailable (broker offline or empty): " + err);
                    return;
                }
                const CatalogImagesPage page = catalog_images_page_from_json(bytes.toStdString());
                catalog_images_.insert(catalog_images_.end(), page.images.begin(), page.images.end());
                rebuild_catalog_table();
                constexpr int kMaxCatalogPages = 40;
                if (!page.cursor.empty() && pages + 1 < kMaxCatalogPages) {
                    catalog_status_label_->setText(
                        QString("Loaded %1 catalog image(s); fetching the rest…")
                            .arg(catalog_images_.size()));
                    fetch_catalog_page(state_filter, page.cursor, pages + 1, epoch);
                    return;
                }
                if (!page.cursor.empty()) {
                    catalog_status_label_->setText(
                        QString("Loaded the first %1 catalog image(s); more remain.")
                            .arg(catalog_images_.size()));
                    return;
                }
                catalog_status_label_->setText(
                    QString("Loaded %1 catalog image(s).").arg(catalog_images_.size()));
            });
}

void CurateWidget::on_adult_review(const QString& state) {
    const int row = catalog_table_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= catalog_images_.size()) return;
    const std::string id = catalog_images_[static_cast<size_t>(row)].id;
    post_json_str(catalog_adult_review_url(id), adult_review_request_json(state.toStdString()),
                  [this, state](bool ok, const std::string&, const QString& err) {
                      if (!ok) catalog_status_label_->setText("Adult review failed: " + err);
                      else {
                          catalog_status_label_->setText("Adult review set to " + state);
                          on_refresh_catalog();
                      }
                  });
}

void CurateWidget::on_export_dataset() {
    std::vector<std::string> ids;
    for (const auto& idx : catalog_table_->selectionModel()->selectedRows()) {
        if (idx.row() >= 0 && static_cast<size_t>(idx.row()) < catalog_images_.size()) {
            ids.push_back(catalog_images_[static_cast<size_t>(idx.row())].id);
        }
    }
    if (ids.empty()) {
        catalog_status_label_->setText("Select one or more catalog rows to export.");
        return;
    }
    const std::string name_raw = export_name_edit_->text().trimmed().toStdString();
    const std::optional<std::string> name_opt = name_raw.empty() ? std::nullopt : std::optional<std::string>(name_raw);
    post_json_str(catalog_datasets_url(),
                  dataset_export_request_json(ids,
                                              purpose_combo_->currentText().toStdString(),
                                              name_opt,
                                              trigger_edit_->text().trimmed().toStdString(),
                                              export_adult_check_->isChecked()),
                  [this](bool ok, const std::string&, const QString& err) {
                      if (!ok) catalog_status_label_->setText("Dataset export failed: " + err);
                      else catalog_status_label_->setText("Dataset export requested.");
                  });
}

}  // namespace rp::dashboard::curate
