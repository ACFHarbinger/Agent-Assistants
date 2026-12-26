#include "register.hpp"
#include "caption_review_screen.hpp"

namespace rp::dashboard::caption_review {

std::unique_ptr<rp::dashboard::Screen> create_caption_review_screen(QWidget* parent) {
    return std::make_unique<CaptionReviewScreen>(parent);
}

}  // namespace rp::dashboard::caption_review
