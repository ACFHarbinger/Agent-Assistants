#include "caption_review_screen.hpp"

#include "member_gallery.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

#include <utility>

#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::caption_review {
namespace {

QLabel* label(const QString& text, const char* name = nullptr) {
    auto* out = new QLabel(text);
    out->setTextFormat(Qt::PlainText);
    if (name) out->setObjectName(name);
    return out;
}

QPushButton* button(const QString& text, const char* name, bool check = false) {
    auto* out = new QPushButton(text);
    out->setObjectName(name);
    out->setCheckable(check);
    return out;
}

QPlainTextEdit* editor(const char* name, const QString& title, int lines) {
    auto* out = new QPlainTextEdit;
    out->setObjectName(name);
    out->setAccessibleName(title);
    out->setTabChangesFocus(true);
    out->setMinimumHeight(out->fontMetrics().lineSpacing() * lines + 22);
    out->setMaximumHeight(out->minimumHeight() + out->fontMetrics().lineSpacing() * 2);
    return out;
}

QComboBox* choice(const char* name, const QString& title) {
    auto* out = new QComboBox;
    out->setObjectName(name);
    out->setAccessibleName(title);
    out->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    out->setMinimumContentsLength(12);
    return out;
}

}  // namespace

QString CaptionReviewWidget::bundle_id() const {
    return QString::fromStdString(review_.bundle);
}

CaptionReviewWidget::CaptionReviewWidget(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(label(tr("Review bundle")));
    bundles_ = choice("captionBundle", tr("Review bundle"));
    bundles_->setPlaceholderText(tr("Select a bundle"));
    toolbar->addWidget(bundles_, 1);
    reload_ = button(tr("Refresh"), "captionReload");
    reload_->setToolTip(tr("Find bundles again and reload the saved captions"));
    toolbar->addWidget(reload_);
    dirty_ = label({}, "captionDirty");
    toolbar->addWidget(dirty_);
    save_ = button(tr("Save review"), "captionSave");
    save_->setProperty("role", "primary");
    save_->setToolTip(tr("Save every group, update the drafts and refresh the audit (Ctrl+S)"));
    toolbar->addWidget(save_);
    root->addLayout(toolbar);

    content_ = new QWidget;
    auto* body = new QVBoxLayout(content_);
    body->setContentsMargins(0, 0, 0, 0);
    build_brief(body);
    build_workspace(body);
    root->addWidget(content_, 1);
    status_ = label({}, "captionStatus");
    status_->setWordWrap(true);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(status_);
    bind_actions();
    set_busy(false);
    update_summary();
    select_group(-1);
}

void CaptionReviewWidget::build_brief(QVBoxLayout* layout) {
    auto* row = new QHBoxLayout;
    row->addWidget(label(tr("Adapter brief")));
    brief_state_ = label({}, "captionBriefState");
    row->addWidget(brief_state_);
    row->addStretch();
    progress_ = label({}, "captionProgress");
    row->addWidget(progress_);
    approve_brief_ = button(tr("Approve"), "captionApproveBrief", true);
    revise_brief_ = button(tr("Revise"), "captionReviseBrief", true);
    approve_brief_->setAccessibleName(tr("Approve brief"));
    revise_brief_->setAccessibleName(tr("Revise brief"));
    row->addWidget(approve_brief_);
    row->addWidget(revise_brief_);
    layout->addLayout(row);
    brief_ = editor("captionBrief", tr("Adapter brief"), 2);
    layout->addWidget(brief_);
    bar_ = new QProgressBar;
    bar_->setTextVisible(false);
    bar_->setAccessibleName(tr("Groups approved"));
    bar_->setFixedHeight(5);
    layout->addWidget(bar_);
}

void CaptionReviewWidget::build_workspace(QVBoxLayout* layout) {
    auto* split = new QSplitter;
    split->setChildrenCollapsible(false);
    auto* pane = new QWidget;
    auto* left = new QVBoxLayout(pane);
    ui::theme_gaps(pane, left, nullptr, {"0", "0", "space_md", "0"});
    filter_ = choice("captionFilter", tr("Filter groups"));
    filter_->addItems({tr("All"), tr("Pending"), tr("Approved"), tr("Needs Revision"),
                       tr("Flagged")});
    left->addWidget(filter_);
    groups_ = new QListWidget;
    groups_->setObjectName("captionGroups");
    groups_->setAccessibleName(tr("Caption groups"));
    groups_->setIconSize(QSize(54, 54));
    ui::theme_list_gap(groups_, "space_xxs");
    groups_->setUniformItemSizes(true);
    groups_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    left->addWidget(groups_, 1);
    split->addWidget(pane);

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto* right = new QWidget;
    auto* body = new QVBoxLayout(right);
    ui::theme_gaps(right, body, nullptr, {"space_md", "0", "0", "0"});
    empty_ = label(tr("No groups match this filter. Choose another filter to continue."));
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);
    body->addWidget(empty_);
    detail_ = new QWidget;
    auto* detail = new QVBoxLayout(detail_);
    detail->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    heading_ = label({}, "captionHeading");
    row->addWidget(heading_);
    state_ = label({}, "captionState");
    row->addWidget(state_);
    row->addStretch();
    approve_ = button(tr("Approve"), "captionApprove", true);
    revise_ = button(tr("Revise"), "captionRevise", true);
    reset_ = button(tr("Reset"), "captionReset");
    approve_->setToolTip(tr("Approve this group (Ctrl+Enter)"));
    revise_->setToolTip(tr("Mark this group for revision (Ctrl+Shift+Enter)"));
    reset_->setToolTip(tr("Restore this group's saved caption, decision and image edits (Alt+Backspace)"));
    row->addWidget(approve_);
    row->addWidget(revise_);
    row->addWidget(reset_);
    detail->addLayout(row);
    shared_ = editor("captionShared", tr("Shared caption"), 3);
    shared_->setPlaceholderText(tr("Caption shared by the group"));
    detail->addWidget(shared_, 1);
    tokens_ = label({}, "captionTokens");
    tokens_->setWordWrap(true);
    detail->addWidget(tokens_);
    gallery_ = new MemberGallery;
    detail->addWidget(gallery_, 3);

    auto* per_image = new QHBoxLayout;
    per_image->addWidget(label(tr("Image override")));
    member_ = choice("captionMember", tr("Image to edit"));
    per_image->addWidget(member_, 1);
    clear_ = button(tr("Use shared"), "captionClearOverride");
    per_image->addWidget(clear_);
    detail->addLayout(per_image);
    override_ = editor("captionOverride", tr("Caption for the selected image"), 2);
    override_->setToolTip(tr("An individual caption becomes a separate group on save."));
    detail->addWidget(override_);
    override_tokens_ = label({}, "captionOverrideTokens");
    override_tokens_->setWordWrap(true);
    detail->addWidget(override_tokens_);
    body->addWidget(detail_);
    scroll->setWidget(right);
    split->addWidget(scroll);
    split->setSizes({280, 720});
    split->setStretchFactor(1, 1);
    layout->addWidget(split, 1);
}

void CaptionReviewWidget::set_api_client(ApiClient* api) {
    api_.use(api);
    gallery_->set_api_client(api);
}

bool CaptionReviewWidget::dirty() const {
    return !(review_ == original_);
}

bool CaptionReviewWidget::confirm_discard() {
    if (saving_) {
        status(tr("Wait for the review to finish saving."), "warn");
        return false;
    }
    if (!dirty()) return true;
    return QMessageBox::question(
        this, tr("Unsaved caption changes"),
        tr("Discard the edits to this review? Cancel to return and save them."),
        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Discard;
}

void CaptionReviewWidget::activate(const QString& bundle) {
    // Switching screens keeps the current editor alive, including its undo history.
    if (busy_) {
        setProperty("pendingCaptionBundle", bundle);
        setProperty("hasPendingCaptionBundle", true);
        return;
    }
    if (review_.bundle.empty()) {
        discover(bundle);
    } else if (!bundle.isEmpty() && bundle != bundle_id() && confirm_discard()) {
        discover(bundle);
    }
}

void CaptionReviewWidget::set_busy(bool busy) {
    busy_ = busy;
    bundles_->setEnabled(!busy && bundles_->count());
    reload_->setEnabled(!busy);
    content_->setEnabled(!busy && !review_.bundle.empty());
    save_->setEnabled(!busy && dirty());
    if (!busy && property("hasPendingCaptionBundle").toBool()) {
        const QString pending = property("pendingCaptionBundle").toString();
        setProperty("hasPendingCaptionBundle", false);
        setProperty("pendingCaptionBundle", QString());
        activate(pending);
    }
}

void CaptionReviewWidget::discover(const QString& requested) {
    set_busy(true);
    status(tr("Finding caption reviews…"));
    ApiRequest request;
    request.path = "/caption-review/bundles";
    request.timeout_ms = 30000;
    api_.send(request, [this, requested](const ApiResponse& response) {
        if (!response.ok) {
            set_busy(false);
            status(tr("Could not list reviews. %1").arg(response.error), "error");
            return;
        }
        const QSignalBlocker block(bundles_);
        bundles_->clear();
        for (const auto& value : response.json.object().value("bundles").toArray()) {
            const auto info = value.toObject();
            const auto id = info.value("id").toString();
            if (!id.isEmpty()) bundles_->addItem(info.value("label").toString(id), id);
        }
        const int index = requested.isEmpty() ? 0 : bundles_->findData(requested);
        if (!bundles_->count() || index < 0) {
            bundles_->setCurrentIndex(bundles_->findData(bundle_id()));
            set_busy(false);
            status(tr("Review unavailable. Check ROGUE_PLAY_CAPTION_ROOTS on the server and refresh."),
                   "warn");
            return;
        }
        bundles_->setCurrentIndex(index);
        gallery_->clear_cache();
        request_review(bundles_->currentData().toString(), false);
    });
}

void CaptionReviewWidget::request_review(const QString& bundle, bool save) {
    saving_ = save;
    set_busy(true);
    ApiRequest request;
    request.timeout_ms = 60000;
    if (save) {
        status(tr("Saving captions and drafts…"));
        request.verb = "POST";
        request.content_type = "application/json";
        request.path = "/caption-review/save";
        request.body = QByteArray::fromStdString(save_body(review_));
    } else {
        status(tr("Loading review…"));
        request.path = "/caption-review/load?bundle=" + QUrl::toPercentEncoding(bundle);
    }
    api_.send(request, [this, bundle, save](const ApiResponse& response) {
        receive(response, bundle, save);
    });
}

void CaptionReviewWidget::receive(const ApiResponse& response, const QString& bundle, bool save) {
    saving_ = false;
    Review received;
    if (!response.ok || !parse_review(response.raw_body.toStdString(), received)
            || QString::fromStdString(received.bundle) != bundle) {
        const QSignalBlocker block(bundles_);
        bundles_->setCurrentIndex(bundles_->findData(bundle_id()));
        set_busy(false);
        const auto reason = response.ok ? tr("Unexpected review data.") : response.error;
        status((save ? tr("Save failed. %1") : tr("Load failed. %1")).arg(reason), "error");
        return;
    }
    const bool same = bundle_id() == bundle;
    const auto keep = same ? member_->currentData().toString() : QString{};
    original_ = std::move(received);
    review_ = original_;
    if (!same) {
        const QSignalBlocker block(filter_);
        filter_->setCurrentIndex(0);
    }
    rebuild_groups(keep);
    set_busy(false);

    const auto info = response.json.object();
    const auto images = info.value("images").toString();
    bundles_->setToolTip(tr("Images in %1\nConfigure ROGUE_PLAY_CAPTION_ROOTS and "
                            "ROGUE_PLAY_CAPTION_IMAGES on the server.")
                            .arg(images.isEmpty() ? tr("the configured training folder") : images));
    const auto draft = info.value("audit").toObject().value("draft").toObject();
    QStringList report;
    report << (save ? tr("Review and drafts saved.") : tr("Review loaded."));
    if (draft.contains("with_trigger")) {
        report << tr("Audit found the trigger in %1 of %2 images.")
                      .arg(draft.value("with_trigger").toInt()).arg(draft.value("images").toInt());
    }
    const auto notices = info.value("notices").toArray();
    for (const auto& notice : notices) report << notice.toString();
    const bool warning = !notices.isEmpty() || progress(review_).flagged > 0;
    status(report.join(" "), warning ? "warn" : "ok");
}

ScreenDescriptor CaptionReviewScreen::descriptor() const {
    return {"caption_review", "Caption Review", "Dataset & Models",
            "Review the adapter brief, inspect training images and edit their captions"};
}

CaptionReviewWidget* CaptionReviewScreen::widget() {
    if (!widget_) widget_ = new CaptionReviewWidget(parent_);
    return widget_;
}

void CaptionReviewScreen::attach(const ScreenContext& ctx) {
    widget()->set_api_client(ctx.api);
}

void CaptionReviewScreen::on_activated(const NavigationRequest& request) {
    const auto it = request.params.find("bundle");
    widget()->activate(it == request.params.end() ? QString{} : QString::fromStdString(it->second));
}

bool CaptionReviewScreen::can_close() {
    return !widget_ || widget_->confirm_discard();
}

std::vector<ShortcutHint> CaptionReviewScreen::shortcuts() const {
    return {{"Ctrl+S", "Save review", "Caption Review"},
            {"Ctrl+Enter", "Approve group", "Caption Review"},
            {"Ctrl+Shift+Enter", "Request revision", "Caption Review"},
            {"Alt+Backspace", "Reset group", "Caption Review"},
            {"Alt+Down", "Next group", "Caption Review"},
            {"Alt+Up", "Previous group", "Caption Review"}};
}

}  // namespace rp::dashboard::caption_review
