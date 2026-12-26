#pragma once

#include "workspace_screen.hpp"

#include <QAbstractScrollArea>
#include <QCache>
#include <QImage>
#include <QPixmap>
#include <QSet>
#include <QSize>
#include <QString>
#include <QThreadPool>
#include <QWidget>

#include <atomic>
#include <vector>

class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;

namespace rp::dashboard::stitch {

QImage pan_labeler_decode_scaled(const QString& path, const QSize& bound);
QImage pan_labeler_blend_onion_skin(const QImage& curr, const QImage& next);
QImage pan_labeler_blend_motion_diff(const QImage& curr, const QImage& next);

class PanLabelerFilmstrip : public QAbstractScrollArea {
  public:
    explicit PanLabelerFilmstrip(PanLabelerWidget* owner);
    ~PanLabelerFilmstrip() override;

    void reload();
    void refresh_marks();
    void set_paged(bool paged, int page_size);
    bool paged() const { return paged_; }
    int page_size() const { return page_size_; }
    int page_start() const { return paged_ ? page_start_ : 0; }
    int page_end() const;
    void step_page(int direction);
    void ensure_visible(int idx);
    std::pair<int, int> visible_frame_range() const;
    std::vector<int> painted_indices() const { return painted_; }
    int decode_requests() const { return decode_requests_; }

  protected:
    void resizeEvent(QResizeEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

  private:
    void sync_page_to_current();
    void update_scroll_range();
    void request_visible();
    void request_thumb(int idx);

    PanLabelerWidget* owner_{nullptr};
    QCache<int, QPixmap> thumbs_;
    QSet<int> pending_;
    QSet<int> failed_;
    QThreadPool pool_;
    std::atomic<int> generation_{0};
    std::vector<int> painted_;
    int decode_requests_{0};
    bool paged_{false};
    int page_size_{64};
    int page_start_{0};
};

class PanLabelerOverviewBar : public QWidget {
  public:
    explicit PanLabelerOverviewBar(PanLabelerWidget* owner, PanLabelerFilmstrip* filmstrip);
    void refresh() { update(); }

  protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private:
    void scrub_to_x(double x);

    PanLabelerWidget* owner_{nullptr};
    PanLabelerFilmstrip* filmstrip_{nullptr};
    bool dragging_{false};
};

class PanLabelerPreviewBank : public QObject {
  public:
    explicit PanLabelerPreviewBank(PanLabelerWidget* owner);
    ~PanLabelerPreviewBank() override;

    void reset();
    const QImage* cached(const QString& key);
    void request(int idx, const QString& path, const QSize& bound);
    static QString key_for(const QString& path, const QSize& bound);

  private:
    PanLabelerWidget* owner_{nullptr};
    QCache<QString, QImage> cache_;
    QSet<QString> pending_;
    QThreadPool pool_;
    std::atomic<int> generation_{0};
};

inline PanLabelerFilmstrip* pan_film_of(QWidget* widget) {
    return static_cast<PanLabelerFilmstrip*>(widget);
}

inline PanLabelerOverviewBar* pan_overview_of(QWidget* widget) {
    return static_cast<PanLabelerOverviewBar*>(widget);
}

inline PanLabelerPreviewBank* pan_bank_of(QObject* object) {
    return static_cast<PanLabelerPreviewBank*>(object);
}

}  // namespace rp::dashboard::stitch
