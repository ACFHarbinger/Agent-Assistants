#include "app/command_palette_dialog.hpp"

#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPushButton>
#include <QRect>
#include <QShowEvent>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

namespace {

constexpr int kRoleCategory = Qt::UserRole + 1;
constexpr int kRoleShortcut = Qt::UserRole + 2;
constexpr int kRoleKind = Qt::UserRole + 3;

int px(const QWidget* widget, const char* name) { return ui::theme_px(widget, QString::fromLatin1(name)); }

QColor colour(const QWidget* widget, const char* token) {
  return ui::theme_color(widget, QString::fromLatin1(token));
}

// A category chip or a key cap: on a selected row a wash of the row's text colour, elsewhere a
// raised plate.
void plate(QPainter* painter, const QWidget* widget, const QRect& rect, bool selected, bool outlined) {
  const int radius = px(widget, "radius_xs");
  if (selected) {
    QColor wash = colour(widget, "selection_text");
    painter->setPen(outlined ? QPen(wash, 1.0) : QPen(Qt::NoPen));
    wash.setAlpha(42);
    painter->setBrush(wash);
  } else {
    painter->setBrush(colour(widget, "surface"));
    painter->setPen(QPen(colour(widget, "border_strong"), 1.0));
  }
  painter->drawRoundedRect(rect, radius, radius);
}

// One row: [category] label ........ [key cap]. The row's own fill (idle, hover, selected) is
// the list rule of the theme stylesheet, as in any list. Every colour and size is read from
// the theme when the row is measured or painted, so a theme change needs no rebuild.
class PaletteItemDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    const QWidget* w = option.widget;
    QSize s = QStyledItemDelegate::sizeHint(option, index);
    const int text = QFontMetrics(ui::theme_font(w, QStringLiteral("fs_body"))).height();
    s.setHeight(std::max(px(w, "row_height") + px(w, "space_xl"), text + 2 * px(w, "space_md")));
    return s;
  }

  void paint(QPainter* painter,
             const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    const QWidget* w = option.widget;
    QStyleOptionViewItem row = option;
    initStyleOption(&row, index);
    row.text.clear();
    row.state &= ~QStyle::State_HasFocus;
    (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &row, painter, w);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const QColor text = colour(w, selected ? "selection_text" : "text");
    const QRect r = option.rect.adjusted(px(w, "space_md"), 0, -px(w, "space_md"), 0);
    const int gap = px(w, "space_lg");

    const QString label = index.data(Qt::DisplayRole).toString();
    const QString category = index.data(kRoleCategory).toString();
    const QString shortcut = index.data(kRoleShortcut).toString();
    const int kind_int = index.data(kRoleKind).toInt();
    const bool is_screen_action = (kind_int == static_cast<int>(PaletteKind::ScreenAction));

    int left = r.left();
    int right = r.right();

    // The shortcut, as a key cap at the right edge.
    if (!shortcut.isEmpty()) {
      QFont mono = ui::theme_font(w, QStringLiteral("fs_small"));
      mono.setFamily("Monospace");
      mono.setStyleHint(QFont::Monospace);
      mono.setBold(true);
      const QFontMetrics fm(mono);
      const int cap_w = fm.horizontalAdvance(shortcut) + 2 * px(w, "space_md");
      const int cap_h = std::min(r.height() - px(w, "space_md"), fm.height() + 2 * px(w, "space_xs"));
      const QRect cap(right - cap_w, r.center().y() - cap_h / 2, cap_w, cap_h);
      plate(painter, w, cap, selected, true);
      painter->setFont(mono);
      painter->setPen(text);
      painter->drawText(cap, Qt::AlignCenter, shortcut);
      right = cap.left() - gap;
    }

    // The category, as a chip at the left. The open screen's own commands are set in bold.
    if (!category.isEmpty()) {
      QFont cat_font = ui::theme_font(w, QStringLiteral("fs_caption"));
      cat_font.setBold(is_screen_action);
      const QFontMetrics cfm(cat_font);
      const int pad = px(w, "space_sm");
      const int chip_w = std::min(std::max(40, r.width() / 3), cfm.horizontalAdvance(category) + 2 * pad + 2);
      const int chip_h = std::min(r.height() - gap, cfm.height() + px(w, "space_xs"));
      const QRect chip(left, r.center().y() - chip_h / 2, chip_w, chip_h);
      plate(painter, w, chip, selected, false);
      painter->setFont(cat_font);
      painter->setPen(selected ? text : colour(w, is_screen_action ? "text_secondary" : "muted"));
      painter->drawText(chip.adjusted(pad, 0, -pad, 0), Qt::AlignCenter,
                        cfm.elidedText(category, Qt::ElideRight, chip_w - 2 * pad));
      left = chip.right() + gap;
    }

    // The command itself.
    QFont label_font = ui::theme_font(w, QStringLiteral("fs_body"));
    label_font.setBold(selected || is_screen_action);
    painter->setFont(label_font);
    painter->setPen(text);
    const QRect label_rect(left, r.top(), std::max(40, right - left), r.height());
    const QFontMetrics lfm(label_font);
    painter->drawText(label_rect, Qt::AlignVCenter | Qt::AlignLeft,
                      lfm.elidedText(label, Qt::ElideRight, label_rect.width()));

    painter->restore();
  }
};

}  // namespace

CommandPaletteDialog::CommandPaletteDialog(std::vector<PaletteEntry> entries,
                                           ExecuteCallback on_execute,
                                           QWidget* parent)
    : QDialog(parent), all_entries_(std::move(entries)), on_execute_(std::move(on_execute)) {
  setWindowTitle("Command Palette");
  setObjectName("commandPaletteDialog");
  setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
  setMinimumSize(580, 380);
  resize(ui::theme_scaled_size(this, QSize(650, 440)));

  // Colours and text sizes come from the theme stylesheet of the window this belongs to.
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_lg", {"space_xxl", "space_xl"});

  auto* head = new QHBoxLayout();
  auto* title = new QLabel("Command Palette", this);
  title->setObjectName("paletteTitle");
  ui::set_text_role(title, "title");
  head->addWidget(title);
  head->addStretch(1);

  auto* hint = new QLabel("↑/↓ select · Enter run · Esc close", this);
  ui::set_label_tone(hint, "muted");
  head->addWidget(hint);
  root->addLayout(head);

  search_edit_ = new QLineEdit(this);
  search_edit_->setObjectName("paletteSearch");
  search_edit_->setPlaceholderText(
      "Jump to a screen, run, set, task, or command (e.g. Review, a run name)…");
  search_edit_->setClearButtonEnabled(true);
  search_edit_->installEventFilter(this);
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString&) { rebuild_results(); });
  root->addWidget(search_edit_);

  list_ = new QListWidget(this);
  list_->setObjectName("paletteList");
  list_->setSelectionMode(QAbstractItemView::SingleSelection);
  list_->setMouseTracking(true);
  list_->setUniformItemSizes(true);
  list_->setItemDelegate(new PaletteItemDelegate(list_));
  connect(list_, &QListWidget::itemActivated, this, [this](QListWidgetItem*) { execute_selected(); });
  connect(list_, &QListWidget::itemDoubleClicked, this,
          [this](QListWidgetItem*) { execute_selected(); });
  root->addWidget(list_, 1);

  empty_label_ = new QLabel(QStringLiteral("No matching screens or commands."), this);
  empty_label_->setObjectName(QStringLiteral("paletteEmpty"));
  ui::set_boxed_tone(empty_label_, "muted");
  empty_label_->setAlignment(Qt::AlignCenter);
  empty_label_->setWordWrap(true);
  empty_label_->hide();
  root->addWidget(empty_label_, 1);

  auto* foot = new QHBoxLayout();
  count_label_ = new QLabel(this);
  ui::set_label_tone(count_label_, "muted");
  foot->addWidget(count_label_, 1);

  auto* run_btn = new QPushButton("Run", this);
  connect(run_btn, &QPushButton::clicked, this, [this]() { execute_selected(); });
  foot->addWidget(run_btn);

  auto* close_btn = new QPushButton("Close", this);
  connect(close_btn, &QPushButton::clicked, this, &QDialog::reject);
  foot->addWidget(close_btn);
  root->addLayout(foot);

  rebuild_results();
}

void CommandPaletteDialog::set_query(const QString& query) {
  if (search_edit_) search_edit_->setText(query);
}

void CommandPaletteDialog::append_entries(std::vector<PaletteEntry> extra) {
  if (extra.empty()) return;
  all_entries_.insert(all_entries_.end(), extra.begin(), extra.end());
  rebuild_results();
}

void CommandPaletteDialog::set_usage(PaletteUsage usage) {
  usage_ = std::move(usage);
  rebuild_results();
}

QString CommandPaletteDialog::query() const {
  return search_edit_ ? search_edit_->text() : QString();
}

int CommandPaletteDialog::result_count() const {
  return static_cast<int>(filtered_.size());
}

QStringList CommandPaletteDialog::result_labels() const {
  QStringList out;
  out.reserve(static_cast<int>(filtered_.size()));
  for (const auto& r : filtered_) {
    out << QString::fromStdString(r.entry.label);
  }
  return out;
}

std::string CommandPaletteDialog::selected_entry_id() const {
  if (!list_) return {};
  const int row = list_->currentRow();
  if (row < 0 || static_cast<size_t>(row) >= filtered_.size()) return {};
  return filtered_[static_cast<size_t>(row)].entry.id;
}

void CommandPaletteDialog::select_row(int row) {
  if (!list_ || filtered_.empty()) return;
  const int clamped = std::clamp(row, 0, static_cast<int>(filtered_.size()) - 1);
  list_->setCurrentRow(clamped);
}

bool CommandPaletteDialog::execute_selected() {
  if (!list_) return false;
  int row = list_->currentRow();
  if (row < 0 && !filtered_.empty()) row = 0;
  return execute_row(row);
}

bool CommandPaletteDialog::execute_row(int row) {
  if (row < 0 || static_cast<size_t>(row) >= filtered_.size()) return false;
  const PaletteEntry chosen = filtered_[static_cast<size_t>(row)].entry;
  note_palette_use(usage_, chosen.id);
  const auto cb = on_execute_;
  accept();
  if (cb) cb(chosen);
  return true;
}

void CommandPaletteDialog::rebuild_results() {
  const std::string q = search_edit_ ? search_edit_->text().toStdString() : "";
  filtered_ = filter_palette_entries(all_entries_, q, usage_);

  list_->clear();
  for (const auto& r : filtered_) {
    auto* item = new QListWidgetItem(QString::fromStdString(r.entry.label), list_);
    item->setData(kRoleCategory, QString::fromStdString(r.entry.category));
    item->setData(kRoleShortcut, QString::fromStdString(r.entry.shortcut));
    item->setData(kRoleKind, static_cast<int>(r.entry.kind));
    if (!r.entry.keywords.empty()) {
      item->setToolTip(QString::fromStdString(r.entry.category + " — " + r.entry.label));
    }
  }

  const bool any = !filtered_.empty();
  if (any) {
    list_->setCurrentRow(0);
    count_label_->setText(
        QString("Showing %1 of %2 commands").arg(filtered_.size()).arg(all_entries_.size()));
  } else {
    count_label_->setText(QStringLiteral("No matching screens or commands"));
  }
  list_->setVisible(any);
  if (empty_label_) empty_label_->setVisible(!any);
}

void CommandPaletteDialog::move_selection(int delta) {
  if (!list_ || filtered_.empty()) return;
  const int count = static_cast<int>(filtered_.size());
  int cur = list_->currentRow();
  if (cur < 0) cur = 0;
  const int next = (cur + delta % count + count) % count;
  list_->setCurrentRow(next);
  list_->scrollToItem(list_->item(next));
}

bool CommandPaletteDialog::eventFilter(QObject* watched, QEvent* event) {
  if (watched == search_edit_ && event->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (ke->key() == Qt::Key_Down) {
      move_selection(1);
      return true;
    }
    if (ke->key() == Qt::Key_Up) {
      move_selection(-1);
      return true;
    }
    if (ke->key() == Qt::Key_PageDown) {
      move_selection(6);
      return true;
    }
    if (ke->key() == Qt::Key_PageUp) {
      move_selection(-6);
      return true;
    }
    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
      execute_selected();
      return true;
    }
    if (ke->key() == Qt::Key_Escape) {
      reject();
      return true;
    }
    if ((ke->modifiers() & Qt::ControlModifier) && ke->key() == Qt::Key_K) {
      reject();
      return true;
    }
  }
  return QDialog::eventFilter(watched, event);
}

void CommandPaletteDialog::center_over_parent() {
  if (QWidget* p = parentWidget()) {
    const QPoint center = p->mapToGlobal(p->rect().center());
    move(center.x() - width() / 2, std::max(24, center.y() - height() / 2 - 40));
  }
}

void CommandPaletteDialog::showEvent(QShowEvent* event) {
  QDialog::showEvent(event);
  center_over_parent();
  if (search_edit_) {
    search_edit_->setFocus(Qt::PopupFocusReason);
    search_edit_->selectAll();
  }
}

}  // namespace rp::dashboard
