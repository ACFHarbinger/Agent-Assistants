#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_saved_views_panel.hpp"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace rp::dashboard::atlas_shell {

AtlasSavedViewsDialog::AtlasSavedViewsDialog(ViewsSupplier supplier, SaveCallback on_save,
                                             OpenCallback on_open, RenameCallback on_rename,
                                             DeleteCallback on_delete,
                                             const QString& active_view_name, QWidget* parent)
    : QDialog(parent),
      supplier_(std::move(supplier)),
      on_save_(std::move(on_save)),
      on_open_(std::move(on_open)),
      on_rename_(std::move(on_rename)),
      on_delete_(std::move(on_delete)) {
  setWindowTitle(QStringLiteral("Atlas Saved Views"));
  setMinimumHeight(390);  // the row of buttons says how narrow it may get
  resize(540, 420);
  atlas::set_style(this,
      "QDialog { background: @surface_alt; color: @text; }"
      "QLabel { color: @text; }"
      "QLineEdit { background: @surface; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_sm @space_lg; font-size: @fs_body; }"
      "QLineEdit:focus { border-color: @accent; }"
      "QListWidget { background: @surface; color: @text; border: 1px solid @border; "
      "border-radius: @radius_md; padding: @space_xs; }"
      "QListWidget::item { padding: @space_sm @space_lg; border-radius: @radius_sm; }"
      "QListWidget::item:selected { background: @selection_bg; color: @selection_text; border: 1px solid @accent; }"
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_sm @space_xl; font-weight: bold; font-size: @fs_small; }"
      "QPushButton:hover { border-color: @accent; color: @accent; }"
      "QPushButton:disabled { color: @disabled_text; border-color: @button_border; }");

  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_lg", {"space_xxl", "space_xl"});

  auto* header = new QLabel(
      QStringLiteral("Save the current Map/Graph view (zoom, pan, layers, selection, Safe Share) "
                     "under a name. Stored in LayoutStore — never in the repo."),
      this);
  header->setWordWrap(true);
  atlas::set_style(header, QStringLiteral("color: @text_secondary; font-size: @fs_small;"));
  root->addWidget(header);

  auto* save_row = new QHBoxLayout();
  ui::theme_gaps(this, save_row, "space_md");
  name_edit_ = new QLineEdit(this);
  name_edit_->setPlaceholderText(QStringLiteral("View name (e.g. Causeway Deep Dive)…"));
  name_edit_->setMaxLength(static_cast<int>(kMaxSavedViewNameLength));
  if (!active_view_name.isEmpty()) {
    name_edit_->setText(active_view_name);
  }
  save_btn_ = new QPushButton(QStringLiteral("Save Current"), this);
  atlas::set_style(save_btn_,
      "QPushButton { background: @accent; color: @accent_text; border: none; border-radius: @radius_sm; "
      "padding: @space_sm @space_xl; font-weight: bold; font-size: @fs_small; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(save_btn_, &QPushButton::clicked, this, &AtlasSavedViewsDialog::handle_save);
  connect(name_edit_, &QLineEdit::returnPressed, this, &AtlasSavedViewsDialog::handle_save);
  save_row->addWidget(name_edit_, 1);
  save_row->addWidget(save_btn_);
  root->addLayout(save_row);

  list_widget_ = new QListWidget(this);
  list_widget_->setSelectionMode(QAbstractItemView::SingleSelection);
  connect(list_widget_, &QListWidget::currentItemChanged, this,
          [this](QListWidgetItem*, QListWidgetItem*) { update_button_states(); });
  connect(list_widget_, &QListWidget::itemDoubleClicked, this,
          [this](QListWidgetItem*) { handle_open(); });
  root->addWidget(list_widget_, 1);

  auto* actions = new QHBoxLayout();
  ui::theme_gaps(this, actions, "space_md");
  open_btn_ = new QPushButton(QStringLiteral("Open"), this);
  atlas::set_style(open_btn_,
      "QPushButton { background: @accent; color: @accent_text; border: none; border-radius: @radius_sm; "
      "padding: @space_sm @space_xl; font-weight: bold; font-size: @fs_small; }"
      "QPushButton:hover { background: @button_hover; }"
      "QPushButton:disabled { background: @disabled_bg; color: @disabled_text; }");
  copy_link_btn_ = new QPushButton(QStringLiteral("Copy Deep Link"), this);
  rename_btn_ = new QPushButton(QStringLiteral("Rename…"), this);
  delete_btn_ = new QPushButton(QStringLiteral("Delete"), this);
  auto* close_btn = new QPushButton(QStringLiteral("Close"), this);

  connect(open_btn_, &QPushButton::clicked, this, &AtlasSavedViewsDialog::handle_open);
  connect(copy_link_btn_, &QPushButton::clicked, this, &AtlasSavedViewsDialog::handle_copy_link);
  connect(rename_btn_, &QPushButton::clicked, this, &AtlasSavedViewsDialog::handle_rename);
  connect(delete_btn_, &QPushButton::clicked, this, &AtlasSavedViewsDialog::handle_delete);
  connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);

  actions->addWidget(open_btn_);
  actions->addWidget(copy_link_btn_);
  actions->addWidget(rename_btn_);
  actions->addWidget(delete_btn_);
  actions->addStretch(1);
  actions->addWidget(close_btn);
  root->addLayout(actions);

  feedback_lbl_ = new QLabel(this);
  feedback_lbl_->setWordWrap(true);
  atlas::set_style(feedback_lbl_, QStringLiteral("color: @text_secondary; font-size: @fs_caption;"));
  root->addWidget(feedback_lbl_);

  refresh_list(active_view_name);
}

void AtlasSavedViewsDialog::focus_save_input() {
  if (name_edit_) {
    name_edit_->setFocus();
    name_edit_->selectAll();
  }
}

void AtlasSavedViewsDialog::refresh_list(const QString& select_name) {
  list_widget_->clear();
  const auto views = supplier_ ? supplier_() : std::vector<SavedAtlasView>{};
  int select_row = -1;
  for (int i = 0; i < static_cast<int>(views.size()); ++i) {
    const auto& v = views[static_cast<std::size_t>(i)];
    const QString qname = QString::fromStdString(v.name);
    const QString summary = QString::fromStdString(format_saved_view_summary(v));
    auto* item = new QListWidgetItem(QStringLiteral("%1\n%2").arg(qname, summary), list_widget_);
    item->setData(Qt::UserRole, qname);
    item->setToolTip(QString::fromStdString(format_atlas_saved_view_uri(v.name)));
    if (!select_name.isEmpty() && qname.compare(select_name, Qt::CaseInsensitive) == 0) {
      select_row = i;
    }
  }
  if (views.empty()) {
    feedback_lbl_->setText(
        QStringLiteral("No saved views yet. Enter a name above and click Save Current."));
  } else if (select_row >= 0) {
    list_widget_->setCurrentRow(select_row);
  } else if (list_widget_->count() > 0) {
    list_widget_->setCurrentRow(0);
  }
  update_button_states();
}

QString AtlasSavedViewsDialog::selected_view_name() const {
  if (!list_widget_ || !list_widget_->currentItem()) return {};
  return list_widget_->currentItem()->data(Qt::UserRole).toString();
}

void AtlasSavedViewsDialog::update_button_states() {
  const bool has_sel = !selected_view_name().isEmpty();
  open_btn_->setEnabled(has_sel);
  copy_link_btn_->setEnabled(has_sel);
  rename_btn_->setEnabled(has_sel);
  delete_btn_->setEnabled(has_sel);
}

void AtlasSavedViewsDialog::handle_save() {
  if (!on_save_) return;
  const QString name = name_edit_->text().trimmed();
  QString err;
  if (!on_save_(name, &err)) {
    atlas::set_style(feedback_lbl_, QStringLiteral("color: @error; font-size: @fs_caption;"));
    feedback_lbl_->setText(err.isEmpty() ? QStringLiteral("Could not save view.") : err);
    return;
  }
  atlas::set_style(feedback_lbl_, QStringLiteral("color: @ok; font-size: @fs_caption;"));
  const QString uri = QString::fromStdString(format_atlas_saved_view_uri(name.toStdString()));
  feedback_lbl_->setText(QStringLiteral("Saved '%1' (%2)").arg(name, uri));
  refresh_list(name);
}

void AtlasSavedViewsDialog::handle_open() {
  const QString name = selected_view_name();
  if (name.isEmpty() || !on_open_) return;
  QString notice;
  if (on_open_(name, &notice)) {
    accept();
  } else if (!notice.isEmpty()) {
    atlas::set_style(feedback_lbl_, QStringLiteral("color: @accent; font-size: @fs_caption;"));
    feedback_lbl_->setText(notice);
  }
}

void AtlasSavedViewsDialog::handle_copy_link() {
  const QString name = selected_view_name();
  if (name.isEmpty()) return;
  const QString uri = QString::fromStdString(format_atlas_saved_view_uri(name.toStdString()));
  if (QClipboard* cb = QApplication::clipboard()) {
    cb->setText(uri);
  }
  atlas::set_style(feedback_lbl_, QStringLiteral("color: @ok; font-size: @fs_caption;"));
  feedback_lbl_->setText(QStringLiteral("Copied deep link: %1").arg(uri));
}

void AtlasSavedViewsDialog::handle_rename() {
  const QString old_name = selected_view_name();
  if (old_name.isEmpty() || !on_rename_) return;
  bool ok = false;
  const QString next = QInputDialog::getText(
      this, QStringLiteral("Rename Saved View"),
      QStringLiteral("New name for '%1':").arg(old_name), QLineEdit::Normal, old_name, &ok);
  if (!ok) return;
  QString err;
  if (!on_rename_(old_name, next, &err)) {
    atlas::set_style(feedback_lbl_, QStringLiteral("color: @error; font-size: @fs_caption;"));
    feedback_lbl_->setText(err.isEmpty() ? QStringLiteral("Rename failed.") : err);
    return;
  }
  const QString trimmed = next.trimmed();
  name_edit_->setText(trimmed);
  atlas::set_style(feedback_lbl_, QStringLiteral("color: @ok; font-size: @fs_caption;"));
  feedback_lbl_->setText(QStringLiteral("Renamed '%1' → '%2'.").arg(old_name, trimmed));
  refresh_list(trimmed);
}

void AtlasSavedViewsDialog::handle_delete() {
  const QString name = selected_view_name();
  if (name.isEmpty() || !on_delete_) return;
  if (on_delete_(name)) {
    atlas::set_style(feedback_lbl_, QStringLiteral("color: @accent; font-size: @fs_caption;"));
    feedback_lbl_->setText(QStringLiteral("Deleted saved view '%1'.").arg(name));
    refresh_list();
  }
}

}  // namespace rp::dashboard::atlas_shell
