#include "blind_screen.hpp"

#include <QCryptographicHash>
#include <QGraphicsPixmapItem>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QSignalBlocker>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QMouseEvent>
#include <QShortcut>
#include <QSizePolicy>
#include <QTabWidget>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "core/json/json_lite.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::blind {

namespace {
class PairCanvas final : public QGraphicsView {
 public:
  explicit PairCanvas(QWidget* parent) : QGraphicsView(parent) {
    setScene(new QGraphicsScene(this));
    setObjectName("blindPair");
    setAccessibleName(tr("Blind comparison, left and right"));
    setToolTip(tr("Double-click for actual size or fit. Scroll to zoom, drag to pan."));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTransformationAnchor(NoAnchor);
    setMinimumHeight(140);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
  }

  void set_pair(const QPixmap& pix = {}) {
    scene()->clear();
    resetTransform();
    image_ = {};
    if (!pix.isNull()) {
      auto* item = scene()->addPixmap(pix);
      item->setShapeMode(QGraphicsPixmapItem::BoundingRectShape);
      image_ = item->boundingRect();
    }
    scene()->setSceneRect(image_);
    fit();
  }

 protected:
  void resizeEvent(QResizeEvent* event) override {
    QGraphicsView::resizeEvent(event);
    if (fitting_) fit();
  }

  void mouseDoubleClickEvent(QMouseEvent* event) override {
    if (image_.isEmpty() || event->button() != Qt::LeftButton)
      return QGraphicsView::mouseDoubleClickEvent(event);
    if (fitting_) inspect(1.0 / devicePixelRatioF(), event->position().toPoint());
    else fit();
    event->accept();
  }

  void wheelEvent(QWheelEvent* event) override {
    const auto delta = event->pixelDelta().y() ? event->pixelDelta().y() : event->angleDelta().y();
    if (!delta || image_.isEmpty()) return event->ignore();
    const auto native = 1.0 / devicePixelRatioF();
    const auto scale = transform().m11() * std::pow(1.25, delta / 120.0);
    if (scale <= fit_scale_ && fit_scale_ <= native) fit();
    else inspect(std::clamp(scale, std::min(fit_scale_, native / 8), std::max(fit_scale_, native * 16)),
                 event->position().toPoint());
    event->accept();
  }

 private:
  void fit() {
    fitting_ = true;
    setDragMode(NoDrag);
    setRenderHint(QPainter::SmoothPixmapTransform);
    setSceneRect(image_);
    if (!image_.isEmpty()) fitInView(image_, Qt::KeepAspectRatio);
    fit_scale_ = transform().m11();
  }

  void inspect(qreal scale, QPoint pointer) {
    if (!image_.contains(mapToScene(pointer))) pointer = viewport()->rect().center();
    // Include the visible margins so Qt can keep the target under the cursor
    // even while the pair is smaller than the viewport in one dimension.
    const QRectF visible(mapToScene(pointer) - QPointF(pointer) / scale,
                         QSizeF(viewport()->size()) / scale);
    fitting_ = false;
    setDragMode(ScrollHandDrag);
    setRenderHint(QPainter::SmoothPixmapTransform, scale * devicePixelRatioF() < 1.0);
    setTransform(QTransform::fromScale(scale, scale));
    setSceneRect(image_.united(visible));
    centerOn(visible.center());
  }

  QRectF image_;
  bool fitting_ = true;
  qreal fit_scale_ = 1.0;
};

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
// Use a QObject context for every callback, including post-reveal requests.
void request(ApiClient* api, QWidget* context, const QString& path, ApiCallback callback,
             const QJsonObject& body = {}, bool binary = false) {
  ApiRequest req;
  req.path = path;
  req.timeout_ms = 30000;
  req.parse_json = !binary;
  if (!body.isEmpty()) {
    req.verb = "POST";
    req.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
    req.content_type = "application/json";
  }
  api->send(req, context, std::move(callback));
}

// Store edits in the existing settings file using the review payload. Bind them
// to the confirmed server draft so a later server save cannot be overwritten by
// stale local changes. Never put a session token or reviewer name in the key.
QString recovery_key(const ApiClient& api, const std::string& pack, const QString& reviewer,
                     const std::map<std::string, Pick>& confirmed) {
  const auto& auth = api.auth();
  if (auth.account_name == "env-token" ||
      (auth.account_name.empty() && (auth.accounts_initialized || !auth.authorization_header.empty())))
    return {};
  const QJsonArray scope{QString::fromStdString(api.base_url().origin),
                         QString::fromStdString(auth.account_name), reviewer,
                         QString::fromStdString(pack)};
  QCryptographicHash sha(QCryptographicHash::Sha256);
  sha.addData(QJsonDocument(scope).toJson(QJsonDocument::Compact));
  sha.addData(QByteArray::fromStdString(json_lite::dump(build_review_payload("", {}, confirmed, false))));
  return "blind/edits/" + QString::fromLatin1(sha.result().toHex());
}
#endif
}  // namespace

BlindWidget::BlindWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void BlindWidget::build_ui() {
  auto* outer = new QVBoxLayout(this);
  tabs_ = new QTabWidget(this);
  outer->addWidget(tabs_);
  auto* pair_page = new QWidget(tabs_);
  auto* layout = new QVBoxLayout(pair_page);
  tabs_->addTab(pair_page, "A/B pairs");
  best_of_four_ = new BestOfFourWidget(tabs_);
  tabs_->addTab(best_of_four_, "Best of 4");
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload_packs(); });

  error_label_ = new QLabel(this);
  error_label_->setWordWrap(true);
  error_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  ui::set_label_tone(error_label_, "error");
  error_label_->hide();
  layout->addWidget(error_label_);

  auto* top = new QHBoxLayout();
  packs_box_ = new QComboBox(this);
  packs_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  packs_box_->setMinimumContentsLength(18);
  packs_box_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  reviewer_edit_ = new QLineEdit(this);
  reviewer_edit_->setPlaceholderText("reviewer name");
  top->addWidget(new QLabel("Pack", this));
  top->addWidget(packs_box_, 1);
  top->addWidget(new QLabel("Reviewer", this));
  top->addWidget(reviewer_edit_, 1);
  layout->addLayout(top);

  auto* nav_row = new QHBoxLayout();
  prev_pair_btn_ = new QPushButton("Prev pair", this);
  prev_pair_btn_->setToolTip("Previous pair (Alt+Up)");
  next_pair_btn_ = new QPushButton("Next pair", this);
  next_pair_btn_->setToolTip("Next pair (Alt+Down)");
  progress_label_ = new QLabel("Picked 0 / 0 pairs", this);
  progress_label_->setObjectName("mutedLabel");
  nav_row->addWidget(prev_pair_btn_);
  nav_row->addWidget(next_pair_btn_);
  auto* inspect_hint = new QLabel(tr("Double-click for 1:1 or fit · Scroll to zoom · Drag to pan"), this);
  inspect_hint->setObjectName("mutedLabel");
  inspect_hint->setAlignment(Qt::AlignCenter);
  inspect_hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  nav_row->addWidget(inspect_hint, 1);
  nav_row->addWidget(progress_label_);
  layout->addLayout(nav_row);

  pairs_list_ = new QListWidget(this);
  pairs_list_->setTextElideMode(Qt::ElideMiddle);
  pairs_list_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  pairs_list_->setMaximumHeight(96);
  layout->addWidget(pairs_list_);
  target_hint_ = new QLabel(this);
  target_hint_->setObjectName("blindTarget");
  target_hint_->setWordWrap(true);
  target_hint_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  target_hint_->hide();
  layout->addWidget(target_hint_);
  canvas_ = new PairCanvas(this);
  layout->addWidget(canvas_, 3);
  retry_pair_ = new QPushButton(tr("Retry image"), this);
  retry_pair_->hide();
  connect(retry_pair_, &QPushButton::clicked, this, &BlindWidget::load_pair);
  layout->addWidget(retry_pair_, 0, Qt::AlignHCenter);

  auto* pick_row = new QHBoxLayout();
  choice_box_ = new QComboBox(this);
  choice_box_->setObjectName("blindChoice");
  choice_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  choice_box_->setMinimumContentsLength(18);
  choice_box_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  for (Choice c : kChoices) choice_box_->addItem(QString::fromStdString(choice_label(c)));
  note_edit_ = new QLineEdit(this);
  note_edit_->setPlaceholderText("note (optional)");
  pick_row->addWidget(new QLabel("Choice", this));
  pick_row->addWidget(choice_box_);
  note_edit_->setMaxLength(2000);
  pick_row->addWidget(note_edit_, 1);
  wrong_ = new QCheckBox(tr("Wrong for this character"), this);
  wrong_->setToolTip(tr("Record fit separately from the left/right comparison."));
  pick_row->addWidget(wrong_);
  layout->addLayout(pick_row);

  criteria_row_ = new QWidget(pair_page);
  auto* details = new QHBoxLayout(criteria_row_);
  details->setContentsMargins(0, 0, 0, 0);
  details->addWidget(new QLabel(tr("Optional"), criteria_row_));
  auto add_criterion = [this, details](const char* name, const QString& label) {
    auto* caption = new QLabel(label, criteria_row_);
    auto* box = new QComboBox(criteria_row_);
    box->setObjectName(QString::fromLatin1(name));
    box->setAccessibleName(label);
    box->setToolTip(tr("After the overall choice, compare this detail. Skip clears it."));
    box->addItem(tr("Skip"));
    for (Choice c : kChoices)
      box->addItem(QString::fromStdString(choice_label(c)), static_cast<int>(c));
    caption->setBuddy(box);
    details->addWidget(caption);
    details->addWidget(box, 1);
    criterion_boxes_.push_back(box);
    return caption;
  };
  add_criterion("identity", tr("Identity"));
  add_criterion("wardrobe", tr("Wardrobe"));
  add_criterion("cel_edges", tr("Cel edges"));
  pose_label_ = add_criterion("pose", tr("Pose"));
  criteria_row_->hide();
  layout->addWidget(criteria_row_);

  auto* btn_row = new QHBoxLayout();
  save_btn_ = new QPushButton("Save draft", this);
  submit_btn_ = new QPushButton("Submit review", this);
  reveal_btn_ = new QPushButton("Reveal", this);
  btn_row->addWidget(save_btn_);
  btn_row->addWidget(submit_btn_);
  btn_row->addWidget(reveal_btn_);
  btn_row->addStretch();
  layout->addLayout(btn_row);

  status_label_ = new QLabel(this);
  status_label_->setObjectName("mutedLabel");
  status_label_->setWordWrap(true);
  status_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  layout->addWidget(status_label_);

  reveal_view_ = new QTextEdit(this);
  reveal_view_->setReadOnly(true);
  reveal_view_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  reveal_view_->hide();
  layout->addWidget(reveal_view_, 1);

  pooled_view_ = new QTextEdit(this);
  pooled_view_->setObjectName("blindPooledResults");
  pooled_view_->setAccessibleName(tr("Pooled blind results"));
  pooled_view_->setReadOnly(true);
  pooled_view_->setMaximumHeight(160);
  pooled_view_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  layout->addWidget(pooled_view_);
  render_pooled_results();
  connect(reviewer_edit_, &QLineEdit::textChanged, this, [this] { clear_review(); });
  connect(reviewer_edit_, &QLineEdit::editingFinished, this, [this] {
    if (!ready_ && !pack_.empty()) load_info(pack_);
  });

  auto* prev_sc = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_Up), this);
  prev_sc->setContext(Qt::WidgetWithChildrenShortcut);
  connect(prev_sc, &QShortcut::activated, this, &BlindWidget::select_prev_pair);

  auto* next_sc = new QShortcut(QKeySequence(Qt::ALT | Qt::Key_Down), this);
  next_sc->setContext(Qt::WidgetWithChildrenShortcut);
  connect(next_sc, &QShortcut::activated, this, &BlindWidget::select_next_pair);

  connect(prev_pair_btn_, &QPushButton::clicked, this, &BlindWidget::select_prev_pair);
  connect(next_pair_btn_, &QPushButton::clicked, this, &BlindWidget::select_next_pair);

  connect(packs_box_, &QComboBox::currentTextChanged, this, [this](const QString& name) {
    if (!name.isEmpty()) load_info(name.toStdString());
  });
  connect(pairs_list_, &QListWidget::currentItemChanged, this,
          [this](QListWidgetItem*, QListWidgetItem*) {
            sync_current_pair_controls();
            update_nav_buttons();
            load_pair();
          });
  auto store_pick = [this] {
    if (syncing_pair_ui_ || choice_box_->currentIndex() < 0 ||
        (api_ && (digest_.empty() || sealed_ || !ready_ || saving_))) return;
    QListWidgetItem* item = pairs_list_->currentItem();
    const std::string pair = pair_id_for_item(item);
    if (pair.empty()) return;
    Pick& p = picks_[pair];
    p.sha256 = digest_;
    p.wrong_for_character = wrong_->isChecked();
    p.choice = static_cast<Choice>(choice_box_->currentIndex());
    p.note = note_edit_->text().toStdString();
    if (!criteria_row_->isHidden()) {
      for (auto* box : criterion_boxes_) {
        const auto key = box->objectName().toStdString();
        if (box->currentIndex() > 0)
          p.criteria[key] = static_cast<Choice>(box->currentData().toInt());
        else
          p.criteria.erase(key);
      }
    }
    if (api_) {
      edits_[pair] = p;
      store_edits();
    }
    refresh_pair_item(item);
    update_progress();
    update_enabled();
  };
  connect(choice_box_, &QComboBox::currentIndexChanged, this, [store_pick] { store_pick(); });
  for (auto* box : criterion_boxes_)
    connect(box, &QComboBox::currentIndexChanged, this, [store_pick] { store_pick(); });
  connect(note_edit_, &QLineEdit::textEdited, this, [store_pick] { store_pick(); });
  connect(wrong_, &QCheckBox::toggled, this, [store_pick] { store_pick(); });
  connect(save_btn_, &QPushButton::clicked, this, [this] { save(false); });
  connect(submit_btn_, &QPushButton::clicked, this, [this] { save(true); });
  connect(reveal_btn_, &QPushButton::clicked, this, [this] {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
    // The server can only check drafts it has received before locking a pack.
    if (!api_ || pack_.empty() || !ready_ || saving_ || info_.revealed || !edits_.empty()) return;
    saving_ = true;
    update_enabled();
    request(api_, this, QString::fromStdString("/blind/" + pack_ + "/reveal"),
            [this, gen = generation_](const ApiResponse& resp) {
      if (gen != generation_) return;
      saving_ = false;
      json_lite::Value root;
      Reveal reveal;
      if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
          !parse_reveal(root, reveal)) {
        set_error_text(tr("Reveal failed. ") + resp.error);
      } else {
        set_error_text({});
        set_reveal(reveal);
      }
      update_enabled();
    }, QJsonObject{{"confirm", true}});
#endif
  });

  update_nav_buttons();
  update_enabled();
}

void BlindWidget::set_error_text(const QString& text) {
  error_label_->setText(text);
  error_label_->setVisible(!text.isEmpty());
}

std::string BlindWidget::pair_id_for_item(const QListWidgetItem* item) const {
  if (!item) return "";
  const QVariant raw = item->data(Qt::UserRole);
  if (raw.isValid() && !raw.toString().isEmpty()) {
    return raw.toString().toStdString();
  }
  return item->text().toStdString();
}

void BlindWidget::refresh_pair_item(QListWidgetItem* item) {
  if (!item) return;
  const std::string pair = pair_id_for_item(item);
  const QString qpair = QString::fromStdString(pair);
  const auto it = picks_.find(pair);
  if (it != picks_.end()) {
    const QString choice = QString::fromStdString(choice_label(it->second.choice));
    item->setText(QString::fromUtf8("✓ %1 · %2").arg(qpair, choice));
    QString tip = QString("Pair %1 — Picked: %2").arg(qpair, choice);
    if (!it->second.note.empty()) {
      tip += QString("\nNote: %1").arg(QString::fromStdString(it->second.note));
    }
    item->setToolTip(tip);
  } else {
    item->setText(qpair);
    item->setToolTip(QString("Pair %1 — Unpicked").arg(qpair));
  }
}

void BlindWidget::refresh_all_pair_items() {
  for (int i = 0; i < pairs_list_->count(); ++i) {
    refresh_pair_item(pairs_list_->item(i));
  }
}

void BlindWidget::configure_criteria() {
  const auto& pack = info_.pack;
  const std::string prefix = "confluence-";
  const bool confluence = pack.rfind(prefix, 0) == 0;
  criteria_row_->setVisible(confluence);
  const auto mode = pack.substr(0, pack.find('-', prefix.size()));
  const bool placement = mode == "confluence-left" || mode == "confluence-right";
  pose_label_->setText(placement ? tr("Placement") : tr("Pose"));
  criterion_boxes_.back()->setObjectName(placement ? "side_placement" : "pose");
  criterion_boxes_.back()->setAccessibleName(pose_label_->text());
  QString hint;
  if (mode == "confluence-watch") {
    hint = tr("Look for Charlotte in an indigo uniform and cap, with her arms crossed.");
  } else if (placement) {
    hint = mode == "confluence-left"
               ? tr("In each image, Charlotte in indigo should be on your left and Scarlett in crimson on your right.")
               : tr("In each image, Charlotte in indigo should be on your right and Scarlett in crimson on your left.");
  }
  target_hint_->setText(hint);
  target_hint_->setVisible(!hint.isEmpty());
}

void BlindWidget::sync_current_pair_controls() {
  const std::string pair = pair_id_for_item(pairs_list_->currentItem());
  if (pair.empty()) return;
  syncing_pair_ui_ = true;
  const auto it = picks_.find(pair);
  for (auto* box : criterion_boxes_) {
    int index = 0;
    if (it != picks_.end()) {
      const auto& criteria = it->second.criteria;
      const auto found = criteria.find(box->objectName().toStdString());
      if (found != criteria.end()) index = box->findData(static_cast<int>(found->second));
    }
    box->setCurrentIndex(index);
  }
  wrong_->setChecked(it != picks_.end() && it->second.wrong_for_character);
  if (it != picks_.end()) {
    choice_box_->setCurrentIndex(static_cast<int>(it->second.choice));
    note_edit_->setText(QString::fromStdString(it->second.note));
  } else {
    choice_box_->setCurrentIndex(-1);
    choice_box_->setPlaceholderText(tr("Choose…"));
    note_edit_->clear();
  }
  syncing_pair_ui_ = false;
}

void BlindWidget::update_progress() {
  if (!progress_label_) return;
  const size_t total = info_.pairs.size();
  size_t picked = 0;
  for (const auto& pair : info_.pairs) {
    if (picks_.find(pair) != picks_.end()) ++picked;
  }
  progress_label_->setText(QString("Picked %1 / %2 pairs").arg(picked).arg(total));
}

void BlindWidget::update_nav_buttons() {
  const int count = pairs_list_ ? pairs_list_->count() : 0;
  const int row = pairs_list_ ? pairs_list_->currentRow() : -1;
  if (prev_pair_btn_) prev_pair_btn_->setEnabled(count > 0 && row > 0);
  if (next_pair_btn_) next_pair_btn_->setEnabled(count > 0 && row >= 0 && row + 1 < count);
}

void BlindWidget::select_prev_pair() {
  if (!pairs_list_ || pairs_list_->count() == 0) return;
  const int row = pairs_list_->currentRow();
  if (row > 0) {
    pairs_list_->setCurrentRow(row - 1);
  }
}

void BlindWidget::select_next_pair() {
  if (!pairs_list_ || pairs_list_->count() == 0) return;
  const int row = pairs_list_->currentRow();
  if (row >= 0 && row + 1 < pairs_list_->count()) {
    pairs_list_->setCurrentRow(row + 1);
  } else if (row < 0) {
    pairs_list_->setCurrentRow(0);
  }
}

int BlindWidget::current_pair_row() const {
  return pairs_list_ ? pairs_list_->currentRow() : -1;
}

std::string BlindWidget::current_pair_id() const {
  return pairs_list_ ? pair_id_for_item(pairs_list_->currentItem()) : "";
}

QString BlindWidget::progress_text() const {
  return progress_label_ ? progress_label_->text() : QString();
}

QString BlindWidget::pooled_results_text() const {
  return pooled_view_ ? pooled_view_->toPlainText() : QString();
}

void BlindWidget::set_api(ApiClient* api) {
  if (api_ == api) return;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_) {
    disconnect(api_, nullptr, this, nullptr);
    reviewer_edit_->clear();
    pack_.clear();
    requested_pack_.clear();
  }
  if (api) {
    connect(api, &ApiClient::target_changed, this, [this] {
      reviewer_edit_->clear();
      pack_.clear();
      requested_pack_.clear();
      reload_packs();
    });
    connect(api, &ApiClient::session_rejected, this, [this] {
      reviewer_edit_->clear();
      pack_.clear();
      requested_pack_.clear();
      packs_box_->clear();
      clear_review();
    });
    connect(api, &QObject::destroyed, this, [this] {
      api_ = nullptr;
      reviewer_edit_->clear();
      pack_.clear();
      requested_pack_.clear();
      packs_box_->clear();
      clear_review();
    });
  }
#endif
  api_ = api;
  clear_review();
  if (best_of_four_) best_of_four_->set_api(api);
}

void BlindWidget::clear_review() {
  ++generation_;
  ++image_generation_;
  picks_.clear();
  edits_.clear();
  recovery_key_.clear();
  criteria_.clear();
  info_ = {};
  configure_criteria();
  sealed_ = ready_ = saving_ = false;
  digest_.clear();
  pairs_list_->clear();
  static_cast<PairCanvas*>(canvas_)->set_pair();
  retry_pair_->hide();
  reveal_view_->clear();
  reveal_view_->hide();
  pooled_board_.reset();
  pooled_verdicts_.reset();
  pooled_next_.reset();
  pooled_pending_ = 0;
  pooled_board_error_.clear();
  pooled_verdicts_error_.clear();
  pooled_next_error_.clear();
  render_pooled_results();
  status_label_->clear();
  set_error_text({});
  update_progress();
  update_nav_buttons();
  update_enabled();
  syncing_pair_ui_ = true;
  choice_box_->setCurrentIndex(-1);
  wrong_->setChecked(false);
  note_edit_->clear();
  syncing_pair_ui_ = false;
}

void BlindWidget::update_enabled() {
  const bool active = ready_ && !saving_ && !sealed_ && !info_.revealed &&
                      (!api_ || !reviewer_edit_->text().trimmed().isEmpty());
  const bool visible = active && (!api_ || !digest_.empty());
  const bool picked = visible && choice_box_->currentIndex() >= 0;
  choice_box_->setEnabled(visible);
  criteria_row_->setEnabled(picked);
  wrong_->setEnabled(picked);
  note_edit_->setEnabled(picked);
  save_btn_->setEnabled(active && !picks_.empty());
  submit_btn_->setEnabled(active && !picks_.empty() && picks_.size() == info_.pairs.size());
  reveal_btn_->setEnabled(ready_ && !saving_ && !info_.revealed && edits_.empty());
  reveal_btn_->setToolTip(edits_.empty() ? tr("Reveal locks this pack for all reviewers.")
                                       : tr("Submit your choices before revealing this pack."));
  reviewer_edit_->setEnabled(!saving_);
  packs_box_->setEnabled(!saving_);
}

void BlindWidget::open_pack(const std::string& requested) {
  tabs_->setCurrentIndex(0);
  if (requested == pack_ && !current_pair_id().empty()) return;
  requested_pack_ = requested;
  reload_packs();
}

void BlindWidget::reload_packs() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto previous = requested_pack_.empty() ? pack_ : requested_pack_;
  pack_.clear();
  clear_review();
  packs_box_->clear();
  reviewer_edit_->setEnabled(false);
  status_strip_->set_loading(tr("Loading blind packs…"));
  request(api_, this, "/blind", [this, previous, gen = generation_](const ApiResponse& resp) {
    if (gen != generation_) return;
    reviewer_edit_->setEnabled(true);
    json_lite::Value root;
    std::vector<std::string> packs;
    if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
        !parse_pack_list(root, packs)) {
      status_strip_->set_error(tr("Cannot load blind packs. ") + resp.error);
      return;
    }
    status_strip_->settle();
    if (packs.empty()) {
      status_strip_->set_empty(tr("No blind packs yet"), tr("Build one from Stitch first."));
      return;
    }
    const auto selected = std::find(packs.begin(), packs.end(), previous);
    if (!requested_pack_.empty() && selected == packs.end()) {
      // A stale link must never send a reviewer to the first unrelated pack.
      set_packs(packs, {});
      status_strip_->set_error(tr("Requested pack unavailable. Select a pack or retry."));
      return;
    }
    set_packs(packs, selected == packs.end() ? packs.front() : *selected);
  });
#endif
}

void BlindWidget::set_packs(const std::vector<std::string>& packs, const std::string& selected) {
  const QSignalBlocker block(packs_box_);
  packs_box_->clear();
  for (const auto& p : packs) packs_box_->addItem(QString::fromStdString(p));
  packs_box_->setCurrentIndex(packs_box_->findText(QString::fromStdString(selected)));
  load_info(selected);
}

void BlindWidget::load_info(const std::string& pack) {
  clear_review();
  pack_ = pack;
  if (!pack.empty()) {
    requested_pack_.clear();
    status_strip_->clear();
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || pack.empty()) return;
  request(api_, this, QString::fromStdString("/blind/" + pack),
          [this, gen = generation_](const ApiResponse& resp) {
    if (gen != generation_) return;
    json_lite::Value root;
    PackInfo info;
    if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
        !parse_pack_info(root, info) || info.pack != pack_) {
      status_strip_->set_error(tr("Cannot load the pack. ") + resp.error);
      return;
    }
    set_info(info);
    load_review();
  });
#endif
}

void BlindWidget::load_review() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  auto reviewer = reviewer_edit_->text().trimmed().toStdString();
  if (info_.revealed) {
    load_results();
    return;
  }
  if (reviewer.empty()) {
    ready_ = false;
    status_label_->setText(tr("Enter a reviewer name to load or start a draft."));
    return;
  }
  request(api_, this, QString::fromStdString("/blind/" + pack_ + "/review?reviewer=" +
                                            url_encode(reviewer)),
          [this, gen = generation_, reviewer](const ApiResponse& resp) {
    if (gen != generation_) return;
    json_lite::Value root;
    ReviewDraft draft;
    if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
        !parse_review(root, draft)) {
      status_strip_->set_error(tr("Draft unavailable. ") + resp.error);
      return;
    }
    // Distinct names can resolve to the same review filename on the server.
    const auto owner = root.string_or("reviewer");
    if (!owner.empty() && owner != reviewer) {
      ready_ = false;
      update_enabled();
      status_strip_->set_error(tr("This name matches another reviewer. Enter the exact name "
                                  "used to save your draft or choose a different name."));
      return;
    }
    criteria_ = draft.criteria;
    for (const auto& pair : info_.pairs) {
      auto it = draft.picks.find(pair);
      if (it != draft.picks.end() && !it->second.sha256.empty()) picks_[pair] = it->second;
    }
    sealed_ = draft.submitted;
    if (!sealed_) {
      recovery_key_ = recovery_key(*api_, pack_, reviewer_edit_->text().trimmed(), picks_);
      restore_edits();
    }
    ready_ = true;
    refresh_all_pair_items();
    update_progress();
    sync_current_pair_controls();
    update_enabled();
    if (sealed_) status_label_->setText(tr("Review submitted and locked."));
    if (!sealed_ && draft.exists) status_label_->setText(tr("Draft restored."));
    if (!edits_.empty()) status_label_->setText(tr("Unsaved choices restored. Save to sync."));
    load_pair();
  });
#endif
}

void BlindWidget::restore_edits() {
  if (recovery_key_.isEmpty()) return;
  const auto settings = common::LayoutStore::make_settings();
  const auto data = settings->value(recovery_key_).toByteArray();
  if (data.isEmpty()) return;
  json_lite::Value root;
  ReviewDraft edits;
  if (!json_lite::parse(data.toStdString(), root) || !parse_review(root, edits)) return;
  for (const auto& pair : info_.pairs) {
    const auto it = edits.picks.find(pair);
    if (it == edits.picks.end() || it->second.sha256.empty()) continue;
    picks_[pair] = edits_[pair] = it->second;
  }
}

void BlindWidget::store_edits() {
  if (recovery_key_.isEmpty()) {
    status_label_->setText(tr("Save the draft to keep these choices across restarts."));
    return;
  }
  auto settings = common::LayoutStore::make_settings();
  if (edits_.empty()) {
    settings->remove(recovery_key_);
  } else {
    const auto data = json_lite::dump(build_review_payload("", {}, edits_, false));
    settings->setValue(recovery_key_, QByteArray::fromStdString(data));
  }
  settings->sync();
  if (settings->status() != QSettings::NoError)
    status_label_->setText(tr("Local recovery unavailable. Save the draft before closing."));
  else if (!edits_.empty())
    status_label_->setText(tr("Choices kept locally. Save to sync."));
}

void BlindWidget::load_pair() {
  ++image_generation_;
  digest_.clear();
  static_cast<PairCanvas*>(canvas_)->set_pair();
  retry_pair_->hide();
  update_enabled();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  const auto pair = current_pair_id();
  if (!api_ || pair.empty() || !ready_) return;
  canvas_->scene()->addText(tr("Loading comparison…"));
  request(api_, this, QString::fromStdString("/blind/" + pack_ + "/pair?n=" + url_encode(pair)),
          [this, session = generation_, gen = image_generation_, pack = pack_, pair](const ApiResponse& resp) {
    if (session != generation_ || gen != image_generation_ ||
        pack != pack_ || pair != current_pair_id()) return;
    QPixmap pix;
    if (!resp.ok || !pix.loadFromData(resp.raw_body, "PNG")) {
      canvas_->scene()->clear();
      set_error_text(tr("Could not display this pair. ") + resp.error);
      retry_pair_->show();
      return;
    }
    static_cast<PairCanvas*>(canvas_)->set_pair(pix);
    digest_ = QCryptographicHash::hash(resp.raw_body, QCryptographicHash::Sha256).toHex().toStdString();
    const auto it = picks_.find(pair);
    if (it != picks_.end() && it->second.sha256 != digest_) {
      picks_.erase(it);
      if (edits_.erase(pair)) store_edits();
      refresh_pair_item(pairs_list_->currentItem());
      update_progress();
      sync_current_pair_controls();
      set_error_text(tr("This image changed. Review it again before submitting."));
    } else {
      set_error_text({});
    }
    update_enabled();
  }, {}, true);
#endif
}

void BlindWidget::set_info(const PackInfo& info) {
  info_ = info;
  configure_criteria();
  ready_ = !api_ || info.revealed;
  update_enabled();
  pairs_list_->clear();
  for (const auto& p : info.pairs) {
    auto* item = new QListWidgetItem(QString::fromStdString(p), pairs_list_);
    item->setData(Qt::UserRole, QString::fromStdString(p));
    refresh_pair_item(item);
  }
  if (!info.pairs.empty()) {
    pairs_list_->setCurrentRow(0);
    sync_current_pair_controls();
  }
  update_progress();
  update_nav_buttons();
  status_label_->setText(QString::fromStdString(
      std::to_string(info.pairs.size()) + " pairs · " +
      std::to_string(info.reviewers.size()) + " reviewers · " +
      (info.revealed ? "revealed" : "blind")));
  render_pooled_results();
}

void BlindWidget::set_pick(const std::string& pair, const Pick& pick) {
  picks_[pair] = pick;
  for (int i = 0; i < pairs_list_->count(); ++i) {
    QListWidgetItem* item = pairs_list_->item(i);
    if (pair_id_for_item(item) == pair) {
      refresh_pair_item(item);
      if (item == pairs_list_->currentItem()) {
        sync_current_pair_controls();
      }
      break;
    }
  }
  update_progress();
  update_enabled();
}

void BlindWidget::trigger_save_draft() {
  if (save_btn_) save_btn_->click();
}

void BlindWidget::trigger_submit() {
  if (submit_btn_) submit_btn_->click();
}

void BlindWidget::trigger_reveal() {
  if (reveal_btn_) reveal_btn_->click();
}

void BlindWidget::set_reveal(const Reveal& reveal) {
  QString text = QString::fromStdString(reveal.note + "\n");
  for (const auto& p : reveal.pairs) {
    text += QString::fromStdString(p.pair + ": left_is=" + p.left_is + " variant=" + p.variant +
                                   " seed=" + p.seed) +
            "\n";
  }
  text += QString::fromStdString(reveal.csv);
  info_.revealed = true;
  reveal_view_->show();
  reveal_view_->setPlainText(text);
  update_enabled();
  load_results();
}

void BlindWidget::render_pooled_results() {
  if (!pooled_view_) return;
  if (!info_.revealed) {
    pooled_view_->setPlainText(QString::fromStdString(format_pooled_results(false, nullptr, nullptr, nullptr)));
    return;
  }
  if (pooled_pending_ > 0 && !pooled_board_ && !pooled_verdicts_ && !pooled_next_ &&
      pooled_board_error_.isEmpty() && pooled_verdicts_error_.isEmpty() && pooled_next_error_.isEmpty()) {
    pooled_view_->setPlainText(tr("Loading pooled results…"));
    return;
  }
  QString text = QString::fromStdString(format_pooled_results(
      true, pooled_board_ ? &*pooled_board_ : nullptr,
      pooled_verdicts_ ? &*pooled_verdicts_ : nullptr,
      pooled_next_ ? &*pooled_next_ : nullptr));
  if (!pooled_board_error_.isEmpty())
    text += tr("Leaderboard unavailable. %1\n").arg(pooled_board_error_);
  if (!pooled_next_error_.isEmpty())
    text += tr("Next pair unavailable. %1\n").arg(pooled_next_error_);
  if (!pooled_verdicts_error_.isEmpty())
    text += tr("Verdicts unavailable. %1\n").arg(pooled_verdicts_error_);
  pooled_view_->setPlainText(text);
}

void BlindWidget::load_results() {
  render_pooled_results();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || !info_.revealed) return;
  reveal_view_->show();
  // These routes name variants. Pack visibility alone must never trigger this.
  pooled_board_.reset();
  pooled_verdicts_.reset();
  pooled_next_.reset();
  pooled_board_error_.clear();
  pooled_verdicts_error_.clear();
  pooled_next_error_.clear();
  pooled_pending_ = 3;
  render_pooled_results();
  const QString suffix = "?pack=" + QString::fromStdString(url_encode(pack_));
  const QString base = "/research/bench/blind/";
  auto finish = [this, gen = generation_] {
    if (gen != generation_ || !info_.revealed) return;
    if (pooled_pending_ > 0) --pooled_pending_;
    render_pooled_results();
  };
  request(api_, this, base + "leaderboard" + suffix, [this, gen = generation_, finish](const ApiResponse& resp) {
    if (gen != generation_ || !info_.revealed) return;
    json_lite::Value root;
    Leaderboard board;
    if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
        !parse_leaderboard(root, board) || board.pack != pack_ || !board.revealed) {
      pooled_board_.reset();
      pooled_board_error_ = resp.ok ? tr("unreadable reply") : resp.error;
    } else {
      pooled_board_ = std::move(board);
    }
    finish();
  });
  request(api_, this, base + "next-pair" + suffix, [this, gen = generation_, finish](const ApiResponse& resp) {
    if (gen != generation_ || !info_.revealed) return;
    json_lite::Value root;
    NextPair next;
    if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
        !parse_next_pair(root, next) || next.pack != pack_) {
      pooled_next_.reset();
      pooled_next_error_ = resp.ok ? tr("unreadable reply") : resp.error;
    } else {
      pooled_next_ = std::move(next);
    }
    finish();
  });
  request(api_, this, base + "verdicts", [this, gen = generation_, finish](const ApiResponse& resp) {
    if (gen != generation_ || !info_.revealed) return;
    json_lite::Value root;
    VerdictSummary verdicts;
    if (!resp.ok || !json_lite::parse(resp.json.toJson().toStdString(), root) ||
        !parse_verdict_summary(root, verdicts)) {
      pooled_verdicts_.reset();
      pooled_verdicts_error_ = resp.ok ? tr("unreadable reply") : resp.error;
    } else {
      pooled_verdicts_ = std::move(verdicts);
    }
    finish();
  });
#endif
}

void BlindWidget::save(bool submit) {
  (void)submit;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || pack_.empty() || saving_ || !ready_ || sealed_ || info_.revealed) return;
  const std::string reviewer = reviewer_edit_->text().trimmed().toStdString();
  if (reviewer.empty()) {
    set_error_text("reviewer name required");
    return;
  }
  auto criteria = criteria_;
  if (!criteria_row_->isHidden()) {
    for (auto* box : criterion_boxes_) {
      const auto key = box->objectName().toStdString();
      if (std::find(criteria.begin(), criteria.end(), key) == criteria.end())
        criteria.push_back(key);
    }
  }
  const auto payload = build_review_payload(reviewer, criteria, picks_, submit);
  const QJsonObject obj = QJsonDocument::fromJson(
                              QString::fromStdString(json_lite::dump(payload)).toUtf8())
                              .object();
  saving_ = true;
  update_enabled();
  request(api_, this, QString::fromStdString("/blind/" + pack_ + "/review"),
          [this, submit, gen = generation_](const ApiResponse& resp) {
    if (gen != generation_) return;
    saving_ = false;
    if (!resp.ok) {
      set_error_text(tr("Save failed. ") + resp.error);
    } else {
      set_error_text({});
      edits_.clear();
      store_edits();
      sealed_ = resp.json.object().value("submitted").toBool();
      recovery_key_ = sealed_ ? QString() :
          recovery_key(*api_, pack_, reviewer_edit_->text().trimmed(), picks_);
      status_label_->setText(submit ? tr("Review submitted and locked.") : tr("Draft saved."));
    }
    update_enabled();
  }, obj);
#endif
}

BlindScreen::BlindScreen(QWidget* parent) { widget_ = new BlindWidget(parent); }

rp::dashboard::ScreenDescriptor BlindScreen::descriptor() const {
  return {"blind", "Blind", "Art Review",
          "Blind A/B comparisons and randomized best-of-4 pick sheets"};
}

void BlindScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void BlindScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto pack = request.params.find("pack");
  if (pack != request.params.end() && !pack->second.empty()) widget_->open_pack(pack->second);
  else if (widget_->current_pair_id().empty()) widget_->reload_packs();
}

std::vector<rp::dashboard::ScreenCommand> BlindScreen::commands() {
  if (!widget_) return {};
  return {
      {"blind.reload", "Reload Blind Packs", "Blind", "F5", "refresh packs list",
       [this]() { if (widget_) widget_->reload_packs(); }},
      {"blind.save_draft", "Save Blind Draft", "Blind", "", "draft save picks",
       [this]() { if (widget_) widget_->trigger_save_draft(); }},
      {"blind.submit", "Submit Blind Review", "Blind", "", "submit seal lock review",
       [this]() { if (widget_) widget_->trigger_submit(); }},
      {"blind.reveal", "Reveal Pack", "Blind", "", "reveal unblind csv results",
       [this]() { if (widget_) widget_->trigger_reveal(); }},
  };
}

std::vector<rp::dashboard::ShortcutHint> BlindScreen::shortcuts() const {
  return {
      {"↑ / ↓", "Move between pairs in the active blind pack", "Blind A/B"},
      {"Alt+↑ / Alt+↓", "Previous / next pair from any control on Blind", "Blind A/B"},
      {"Enter", "Commit note edit on the current pair", "Blind A/B"},
  };
}

}  // namespace rp::dashboard::blind
