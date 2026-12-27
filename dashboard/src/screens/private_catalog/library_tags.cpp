#include "library_tags.hpp"
#include "private_catalog_controls.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QGroupBox>
#include <QListWidget>
#include <QSplitter>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {

LibraryTags::LibraryTags(QWidget* parent) : QWidget(parent) {
  setObjectName("libraryTagBrowser");
  auto* layout = new QHBoxLayout(this);
  auto* split = new QSplitter(Qt::Horizontal, this);
  split->setChildrenCollapsible(false);
  layout->addWidget(split);

  auto* left = new QGroupBox(tr("Categories"), split);
  auto* filters = new QVBoxLayout(left);
  ui::theme_gaps(left, filters, nullptr, {"space_lg", "20", "space_lg", "space_lg"});
  auto* actions = new QHBoxLayout;
  filters->addLayout(actions);
  for (bool all : {true, false}) {
    auto* choice = button(all ? tr("Select all") : tr("Clear selection"),
                          all ? "libraryTagAll" : "libraryTagNone", left);
    actions->addWidget(choice);
    connect(choice, &QPushButton::clicked, this, [this, all] {
      const QSignalBlocker block(categories_);
      for (int i = 0; i < categories_->count(); ++i)
        categories_->item(i)->setCheckState(all ? Qt::Checked : Qt::Unchecked);
      filterTags();
    });
  }
  categories_ = new QListWidget(left);
  categories_->setObjectName("libraryTagCategories");
  categories_->setAccessibleName(tr("Filter by category"));
  filters->addWidget(categories_, 1);
  newCategory_ = edit("libraryNewCategory", left);
  newCategory_->setPlaceholderText(tr("New category name"));
  filters->addWidget(newCategory_);
  addCategory_ = button(tr("Add category"), "libraryAddCategory", left);
  filters->addWidget(addCategory_);

  auto* right = new QGroupBox(tr("Tags"), split);
  auto* browser = new QVBoxLayout(right);
  ui::theme_gaps(right, browser, nullptr, {"space_lg", "20", "space_lg", "space_lg"});
  auto* create = new QHBoxLayout;
  target_ = new QComboBox(right);
  target_->setObjectName("libraryTagTarget");
  target_->setAccessibleName(tr("Category for new tag"));
  target_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  target_->setMinimumContentsLength(12);
  create->addWidget(target_, 1);
  newTag_ = edit("libraryNewTag", right);
  newTag_->setPlaceholderText(tr("New tag name"));
  create->addWidget(newTag_, 2);
  addTag_ = button(tr("Add tag"), "libraryCreateTag", right);
  create->addWidget(addTag_);
  browser->addLayout(create);
  search_ = edit("libraryTagSearch", right);
  search_->setPlaceholderText(tr("Search tags in checked categories…"));
  search_->setClearButtonEnabled(true);
  browser->addWidget(search_);
  summary_ = plain_label(right);
  browser->addWidget(summary_);
  tags_ = table({tr("Tag"), tr("Category"), tr("Entries")}, "libraryTagTable", right);
  tags_->setAlternatingRowColors(false);
  tags_->setSelectionMode(QAbstractItemView::SingleSelection);
  tags_->horizontalHeader()->setStretchLastSection(false);
  tags_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  tags_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  browser->addWidget(tags_, 3);
  selection_ = plain_label(right);
  browser->addWidget(selection_);
  matches_ = table({tr("Type"), tr("Entry")}, "libraryTagMatches", right);
  matches_->setAlternatingRowColors(false);
  browser->addWidget(matches_, 2);
  split->setStretchFactor(1, 1);

  connect(categories_, &QListWidget::itemChanged, this, &LibraryTags::filterTags);
  connect(categories_, &QListWidget::currentTextChanged, target_, &QComboBox::setCurrentText);
  connect(search_, &QLineEdit::textChanged, this, &LibraryTags::filterTags);
  connect(tags_, &QTableWidget::currentCellChanged, this, &LibraryTags::showMatches);
  connect(target_, &QComboBox::currentTextChanged, this, &LibraryTags::validate);
  connect(newCategory_, &QLineEdit::textChanged, this, &LibraryTags::validate);
  connect(newTag_, &QLineEdit::textChanged, this, &LibraryTags::validate);
  connect(newCategory_, &QLineEdit::returnPressed, addCategory_, &QPushButton::click);
  connect(newTag_, &QLineEdit::returnPressed, addTag_, &QPushButton::click);
  connect(addCategory_, &QPushButton::clicked, this, [this] {
    if (write) write({{"op", "add-library-tag"}, {"category", newCategory_->text().trimmed()}, {"tag", ""}});
  });
  connect(addTag_, &QPushButton::clicked, this, [this] {
    if (write) write({{"op", "add-library-tag"}, {"category", target_->currentText()},
                      {"tag", newTag_->text().trimmed()}});
  });
  validate();
}

void LibraryTags::populate(const QJsonObject& categories, const QJsonArray& listings) {
  const QSignalBlocker block(categories_);
  const QSignalBlocker hold(target_);
  QString target = target_->currentText();
  const auto category = newCategory_->text().trimmed();
  const auto tag = newTag_->text().trimmed();
  const bool creatingCategory = !index_.contains(category);
  const bool creatingTag = !index_.value(target).contains(tag);
  index_.clear();
  for (auto it = categories.begin(); it != categories.end(); ++it) {
    auto& tags = index_[it.key()];
    for (const auto& name : tag_names(it.value().toArray())) tags.insert(name, {});
  }
  for (const auto& listing : listings) {
    const auto row = listing.toObject();
    const auto groups = row.value("tags").toObject();
    const Entry entry{row.value("name").toString(),
                      row.value("kind") == "source" ? tr("Source") : tr("Character")};
    for (auto it = groups.begin(); it != groups.end(); ++it) {
      auto names = tag_names(it.value().toArray());
      names.removeDuplicates();
      for (const auto& name : names) index_[it.key()][name].append(entry);
    }
  }

  QStringList unchecked;
  for (int i = 0; i < categories_->count(); ++i) {
    auto* item = categories_->item(i);
    if (item->checkState() == Qt::Unchecked) unchecked.append(item->text());
  }
  if (creatingTag && index_.value(target).contains(tag)) {
    newTag_->clear();
    unchecked.removeAll(target);
    const QSignalBlocker quiet(search_);
    search_->clear();
  }
  if (creatingCategory && index_.contains(category)) {
    target = category;
    newCategory_->clear();
  }
  categories_->clear();
  target_->clear();
  for (const auto& name : index_.keys()) {
    auto* item = new QListWidgetItem(name, categories_);
    item->setCheckState(unchecked.contains(name) ? Qt::Unchecked : Qt::Checked);
    target_->addItem(name);
  }
  target_->setCurrentText(target);
  validate();
  filterTags();
}

void LibraryTags::validate() {
  const auto category = newCategory_->text().trimmed();
  const auto tag = newTag_->text().trimmed();
  addCategory_->setEnabled(!category.isEmpty() && !index_.contains(category));
  addTag_->setEnabled(target_->currentIndex() >= 0 && !tag.isEmpty() &&
                      !index_.value(target_->currentText()).contains(tag));
}

void LibraryTags::filterTags() {
  const QSignalBlocker block(tags_);
  const auto row = tags_->currentRow();
  const auto selectedTag = row < 0 ? QString{} : tags_->item(row, 0)->text();
  const auto selectedCategory = row < 0 ? QString{} : tags_->item(row, 1)->text();
  tags_->setRowCount(0);
  const auto query = search_->text().trimmed();
  int checked = 0, selected = 0;
  for (int i = 0; i < categories_->count(); ++i) {
    auto* item = categories_->item(i);
    if (item->checkState() != Qt::Checked) continue;
    ++checked;
    const auto category = item->text();
    const auto& group = index_[category];
    for (auto it = group.begin(); it != group.end(); ++it) {
      if (!it.key().contains(query, Qt::CaseInsensitive)) continue;
      if (category == selectedCategory && it.key() == selectedTag) selected = tags_->rowCount();
      add_row(tags_, {it.key(), category, QString::number(it.value().size())});
    }
  }
  if (index_.isEmpty()) summary_->setText(tr("Add a category to start creating tags."));
  else if (!checked) summary_->setText(tr("Check a category to browse its tags."));
  else if (!tags_->rowCount()) summary_->setText(query.isEmpty() ? tr("No tags in these categories.")
                                                                 : tr("No tags match your search."));
  else {
    summary_->setText(tr("Tags shown: %1").arg(tags_->rowCount()));
    tags_->setCurrentCell(selected, 0);
  }
  showMatches();
}

void LibraryTags::showMatches() {
  matches_->setRowCount(0);
  const int row = tags_->currentRow();
  if (row < 0) {
    selection_->setText(tr("Select a tag to see its entries."));
    return;
  }
  const auto tag = tags_->item(row, 0)->text();
  const auto category = tags_->item(row, 1)->text();
  const auto& entries = index_[category][tag];
  selection_->setText(entries.isEmpty() ? tr("No entries use “%1” yet.").arg(tag)
                                        : tr("Entries tagged “%1”").arg(tag));
  for (const auto& entry : entries) add_row(matches_, {entry.kind, entry.name});
}

}  // namespace rp::dashboard::private_catalog
