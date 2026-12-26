#include "app/shortcut_help_dialog.hpp"

#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPushButton>
#include <QShowEvent>

#include <algorithm>
#include <utility>

#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

namespace {

int px(const QWidget* widget, const char* name) { return ui::theme_px(widget, QString::fromLatin1(name)); }

}  // namespace

ShortcutHelpDialog::ShortcutHelpDialog(const std::string& active_screen_label,
                                       std::vector<ShortcutGroup> groups,
                                       QWidget* parent)
    : QDialog(parent), active_screen_label_(active_screen_label), all_groups_(std::move(groups)) {
  setWindowTitle(QString("Keyboard Shortcuts — %1")
                     .arg(QString::fromStdString(active_screen_label_.empty()
                                                     ? "Dashboard"
                                                     : active_screen_label_)));
  setObjectName("shortcutHelpDialog");
  setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
  setMinimumSize(620, 440);
  resize(ui::theme_scaled_size(this, QSize(720, 540)));

  // Colours and text sizes come from the theme stylesheet of the window this belongs to.
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(px(this, "space_xxl"), px(this, "space_xl"), px(this, "space_xxl"), px(this, "space_xl"));
  root->setSpacing(px(this, "space_lg"));

  auto* head = new QHBoxLayout();
  auto* title_col = new QVBoxLayout();
  title_col->setSpacing(px(this, "space_xxs"));
  auto* title = new QLabel(
      QString("Keyboard Shortcuts — %1")
          .arg(QString::fromStdString(active_screen_label_.empty() ? "Dashboard"
                                                                   : active_screen_label_)),
      this);
  title->setObjectName("shortcutTitle");
  ui::set_text_role(title, "title");
  auto* subtitle = new QLabel(
      "Active screen shortcuts and global dashboard bindings. F1 closes. Esc clears the filter, then closes.",
      this);
  ui::set_label_tone(subtitle, "muted");
  subtitle->setWordWrap(true);
  title_col->addWidget(title);
  title_col->addWidget(subtitle);
  head->addLayout(title_col, 1);
  root->addLayout(head);

  filter_edit_ = new QLineEdit(this);
  filter_edit_->setObjectName("shortcutFilter");
  filter_edit_->setPlaceholderText("Filter shortcuts (e.g. keep, frame, zoom, palette)…");
  filter_edit_->setClearButtonEnabled(true);
  filter_edit_->installEventFilter(this);
  connect(filter_edit_, &QLineEdit::textChanged, this, [this](const QString&) { rebuild_body(); });
  root->addWidget(filter_edit_);

  scroll_ = new QScrollArea(this);
  scroll_->setWidgetResizable(true);
  scroll_->setFrameShape(QFrame::NoFrame);
  body_host_ = new QWidget(scroll_);
  body_layout_ = new QVBoxLayout(body_host_);
  body_layout_->setContentsMargins(0, 0, px(this, "space_xs"), 0);
  body_layout_->setSpacing(px(this, "space_lg"));
  scroll_->setWidget(body_host_);
  root->addWidget(scroll_, 1);

  auto* foot = new QHBoxLayout();
  count_label_ = new QLabel(this);
  ui::set_label_tone(count_label_, "muted");
  foot->addWidget(count_label_, 1);

  auto* close_btn = new QPushButton("Close (Esc)", this);
  connect(close_btn, &QPushButton::clicked, this, &QDialog::accept);
  foot->addWidget(close_btn);
  root->addLayout(foot);

  rebuild_body();
}

void ShortcutHelpDialog::set_filter(const QString& query) {
  if (filter_edit_) filter_edit_->setText(query);
}

QString ShortcutHelpDialog::filter() const {
  return filter_edit_ ? filter_edit_->text() : QString();
}

int ShortcutHelpDialog::visible_group_count() const {
  return static_cast<int>(visible_groups_.size());
}

int ShortcutHelpDialog::visible_shortcut_count() const {
  int total = 0;
  for (const auto& g : visible_groups_) total += static_cast<int>(g.items.size());
  return total;
}

QStringList ShortcutHelpDialog::visible_group_titles() const {
  QStringList out;
  for (const auto& g : visible_groups_) out << QString::fromStdString(g.title);
  return out;
}

QStringList ShortcutHelpDialog::rendered_keys() const {
  QStringList out;
  for (const auto& g : visible_groups_) {
    for (const auto& item : g.items) out << QString::fromStdString(item.keys);
  }
  return out;
}

void ShortcutHelpDialog::rebuild_body() {
  while (QLayoutItem* item = body_layout_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }

  const std::string q = filter_edit_ ? filter_edit_->text().toStdString() : "";
  visible_groups_ = filter_shortcut_groups(all_groups_, q);

  if (visible_groups_.empty()) {
    auto* empty = new QLabel("No shortcuts match that filter.", body_host_);
    ui::set_boxed_tone(empty, "muted");
    empty->setAlignment(Qt::AlignCenter);
    body_layout_->addWidget(empty);
  } else {
    for (const auto& group : visible_groups_) {
      // A card of the theme stylesheet, which also gives it its padding.
      auto* card = new QFrame(body_host_);
      card->setProperty("card", true);
      auto* cl = new QVBoxLayout(card);
      cl->setContentsMargins(0, 0, 0, 0);
      cl->setSpacing(px(this, "space_md"));

      auto* gtitle = new QLabel(QString::fromStdString(group.title), card);
      ui::set_text_role(gtitle, "section");
      ui::set_label_tone(gtitle, "secondary");
      ui::set_on_surface(gtitle);
      cl->addWidget(gtitle);

      auto* grid = new QGridLayout();
      grid->setHorizontalSpacing(px(this, "space_xl"));
      grid->setVerticalSpacing(px(this, "space_sm"));
      grid->setColumnStretch(0, 0);
      grid->setColumnStretch(1, 1);

      for (size_t i = 0; i < group.items.size(); ++i) {
        const auto& hint = group.items[i];
        auto* key_lbl = new QLabel(QString::fromStdString(hint.keys), card);
        ui::set_keycap(key_lbl);
        key_lbl->setAlignment(Qt::AlignCenter);
        key_lbl->setMinimumWidth(110);

        auto* desc_lbl = new QLabel(QString::fromStdString(hint.description), card);
        ui::set_on_surface(desc_lbl);
        desc_lbl->setWordWrap(true);

        grid->addWidget(key_lbl, static_cast<int>(i), 0, Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(desc_lbl, static_cast<int>(i), 1, Qt::AlignVCenter);
      }

      cl->addLayout(grid);
      body_layout_->addWidget(card);
    }
  }

  body_layout_->addStretch(1);

  int total_all = 0;
  for (const auto& g : all_groups_) total_all += static_cast<int>(g.items.size());
  count_label_->setText(QString("%1 of %2 shortcuts shown across %3 group%4")
                            .arg(visible_shortcut_count())
                            .arg(total_all)
                            .arg(visible_group_count())
                            .arg(visible_group_count() == 1 ? "" : "s"));
}

void ShortcutHelpDialog::handle_escape() {
  if (filter_edit_ && !filter_edit_->text().isEmpty()) {
    filter_edit_->clear();
    return;
  }
  accept();
}

bool ShortcutHelpDialog::eventFilter(QObject* watched, QEvent* event) {
  if (watched == filter_edit_ && event->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (ke->key() == Qt::Key_Escape) {
      handle_escape();
      return true;
    }
  }
  return QDialog::eventFilter(watched, event);
}

void ShortcutHelpDialog::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape) {
    handle_escape();
    event->accept();
    return;
  }
  if (event->key() == Qt::Key_F1) {
    accept();
    return;
  }
  QDialog::keyPressEvent(event);
}

void ShortcutHelpDialog::center_over_parent() {
  if (QWidget* p = parentWidget()) {
    const QPoint center = p->mapToGlobal(p->rect().center());
    move(center.x() - width() / 2, std::max(24, center.y() - height() / 2 - 20));
  }
}

void ShortcutHelpDialog::showEvent(QShowEvent* event) {
  QDialog::showEvent(event);
  center_over_parent();
  if (filter_edit_) filter_edit_->setFocus(Qt::PopupFocusReason);
}

}  // namespace rp::dashboard
