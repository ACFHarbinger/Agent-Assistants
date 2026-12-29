// Every request of the Cast screen. Replies to a superseded request are dropped.

#include "ui/frame/layout_store.hpp"
#include "screens/cast/cast_screen.hpp"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QStackedWidget>
#include <QUrl>

#include "screens/cast/cast_card_editor_view.hpp"
#include "screens/cast/cast_characters_view.hpp"
#include "screens/cast/cast_designer_view.hpp"
#include "screens/cast/cast_health_view.hpp"
#include "screens/cast/cast_lookalikes_view.hpp"
#include "screens/cast/cast_model.hpp"
#include "screens/cast/cast_profile_panel.hpp"
#include "screens/cast/cast_squads_view.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard::cast {
namespace {

constexpr int kTimeoutMs = 60000;  // the server starts a Python process per request

QString one_line(const Reply& reply) {
  QString out = reply.title;
  if (!reply.message.isEmpty()) out += QStringLiteral(": ") + reply.message;
  return out;
}

struct CardApiReply {
  int status = 0;
  bool ok = false;
  QString error;
  QString message;
  QStringList errors;
  QJsonObject data;
};

CardApiReply read_card_reply(const ApiResponse& response) {
  CardApiReply out;
  out.status = response.status;
  if (response.status <= 0) {
    out.error = QStringLiteral("unreachable");
    out.message = response.transport_error.isEmpty()
                      ? QStringLiteral("The control server did not answer.")
                      : response.transport_error;
    return out;
  }
  const QJsonObject envelope = QJsonDocument::fromJson(response.raw_body).object();
  out.data = envelope.value(QStringLiteral("data")).toObject();
  out.error = envelope.value(QStringLiteral("error")).toString();
  out.message = envelope.value(QStringLiteral("message")).toString();
  out.ok = envelope.value(QStringLiteral("ok")).toBool() && response.status >= 200 &&
           response.status < 300;

  QSet<QString> seen;
  auto collect = [&out, &seen](const QJsonArray& arr) {
    for (const QJsonValue& v : arr) {
      const QString s = v.toString();
      if (!s.isEmpty() && !seen.contains(s)) {
        out.errors << s;
        seen.insert(s);
      }
    }
  };
  collect(envelope.value(QStringLiteral("problems")).toArray());
  collect(out.data.value(QStringLiteral("errors")).toArray());
  if (!out.ok && out.message.isEmpty()) {
    out.message = QStringLiteral("HTTP %1").arg(response.status);
  }
  return out;
}

}  // namespace

void CastWidget::send(const ApiRequest& request, ApiCallback callback) {
  if (transport_) {
    transport_(request, std::move(callback));
  } else if (api_) {
    api_->send(request, this, std::move(callback));
  }
}

void CastWidget::request(const QByteArray& verb, const QString& path, const QJsonObject* body,
                         std::function<void(const Reply&)> done) {
  ApiRequest out;
  out.verb = verb;
  out.path = path;
  out.timeout_ms = kTimeoutMs;
  if (body) {
    out.body = QJsonDocument(*body).toJson(QJsonDocument::Compact);
    out.content_type = "application/json";
  }
  send(out, [done = std::move(done)](const ApiResponse& response) {
    done(read_reply(response.status, response.raw_body, response.transport_error));
  });
}

void CastWidget::reload() {
  const quint64 generation = ++load_generation_;
  cards_loaded_ = false;
  art_cache_.clear();
  profile_requested_.clear();
  radar_requested_.clear();
  // Drop the shown art at once: Safe Share may have changed since it was fetched.
  if (!characters_->profile()->profile_id().isEmpty()) {  // otherwise keep its placeholder
    characters_->profile()->show_message(QStringLiteral("Loading the profile..."));
  }
  strip_->set_loading(QStringLiteral("Reading the character cards..."));
  request("GET", meta_path(), nullptr, [this, generation](const Reply& reply) {
    if (generation != load_generation_) return;
    if (!reply.ok()) {
      show_notice(reply);
      return;
    }
    failure_ = Failure::None;
    pages_->setCurrentIndex(0);
    apply_meta(parse_meta(reply.data));
    fetch_view();
    fetch_health();
    fetch_composition();
    resolve_pending_character();
    fetch_profile();
    if (current_tab() == Tab::CardEditor) {
      fetch_card_list();
    }
  });
}

void CastWidget::fetch_view() {
  const quint64 generation = ++view_generation_;
  strip_->set_loading(QStringLiteral("Computing statistics..."));
  request("GET", view_path(category_, forms_), nullptr, [this, generation](const Reply& reply) {
    if (generation != view_generation_ || !meta_) return;
    if (!reply.ok()) {
      show_notice(reply);
      return;
    }
    failure_ = Failure::None;
    pages_->setCurrentIndex(0);
    apply_view(parse_view(reply.data));
    if (failure_announced_ && status_callback_) {
      status_callback_("Cast: the cards loaded");  // replaces the old failure
    }
    failure_announced_ = false;
  });
}

void CastWidget::fetch_health() {
  const quint64 generation = load_generation_;
  request("GET", health_path(), nullptr, [this, generation](const Reply& reply) {
    if (generation != load_generation_) return;
    if (!reply.ok()) {
      const QString error = one_line(reply);
      if (health_data_) {
        health_->set_data(*health_data_, category_);
        strip_->set_error(error);
      } else {
        health_->show_message(error);
      }
      return;
    }
    health_data_ = parse_health(reply.data);
    health_->set_data(*health_data_, category_);
  });
}

void CastWidget::fetch_composition() {
  const quint64 generation = load_generation_;
  request("GET", composition_path(), nullptr, [this, generation](const Reply& reply) {
    if (generation != load_generation_) return;
    if (!reply.ok()) {
      squads_->show_message(one_line(reply));
      return;
    }
    squads_->set_data(parse_composition(reply.data));
  });
}

// Profiles are fetched only while they are on screen. The radar overlay uses the
// same reply, and may ask while Look-alikes is showing.
void CastWidget::fetch_profile() {
  if (!meta_ || selected_.isEmpty() || !known_character(selected_)) return;
  const bool want_profile = current_tab() == Tab::Characters && selected_ != profile_requested_;
  const bool want_radar = current_tab() == Tab::Lookalikes && selected_ != radar_requested_;
  if (!want_profile && !want_radar) return;
  const quint64 generation = ++profile_generation_;
  const QString id = selected_;
  if (want_profile) {
    profile_requested_ = id;
    characters_->profile()->show_message(QStringLiteral("Loading the profile..."));
  }
  if (want_radar) radar_requested_ = id;
  request("GET", profile_path(id), nullptr, [this, generation, id, want_profile](const Reply& reply) {
    if (generation != profile_generation_ || !meta_) return;
    if (!reply.ok()) {
      if (want_profile) {
        profile_requested_.clear();
        characters_->profile()->show_message(reply.title, reply.message);
      }
      radar_requested_.clear();
      return;
    }
    const Profile profile = parse_profile(reply.data);
    if (want_profile) {
      characters_->profile()->show_profile(profile, *meta_);
      characters_->profile()->set_selected(selected_);
    }
    lookalikes_->set_radar(profile.radar);
  });
}

void CastWidget::fetch_art(const QString& id, int index) {
  // The Atlas's Safe Share setting covers the art shown here as well.
  const bool safe = common::LayoutStore::load_filter_bool("atlas", "safe_share", false);
  const QString key = art_path(id, index, safe);
  const QString shown = characters_->profile()->profile_id();
  if (art_cache_.contains(key)) {
    characters_->profile()->set_art(index, art_cache_.value(key));
    return;
  }
  ApiRequest out;
  out.path = key;
  out.timeout_ms = kTimeoutMs;
  out.parse_json = false;
  const quint64 generation = load_generation_;
  send(out, [this, generation, key, shown, index](const ApiResponse& response) {
    if (generation != load_generation_) return;
    const QByteArray bytes = response.ok ? response.raw_body : QByteArray();
    if (response.ok) art_cache_.insert(key, bytes);
    if (characters_->profile()->profile_id() == shown) {
      characters_->profile()->set_art(index, bytes);
    }
  });
}

void CastWidget::request_whatif(const QJsonObject& traits) {
  const quint64 generation = ++whatif_generation_;
  if (traits.isEmpty()) {
    designer_->show_whatif_message(QStringLiteral("Pick a trait to see its effect."));
    return;
  }
  const QJsonObject body = whatif_body(traits, category_, forms_);
  request("POST", QStringLiteral("/cast/whatif"), &body, [this, generation](const Reply& reply) {
    if (generation != whatif_generation_) return;
    if (!reply.ok()) {
      designer_->show_whatif_message(one_line(reply));
      return;
    }
    designer_->show_whatif(parse_sketch(reply.data));
  });
}

void CastWidget::request_suggestions(const QJsonObject& fixed, int count, int seed) {
  const quint64 generation = ++suggest_generation_;
  const QJsonObject body = suggest_body(fixed, count, seed, category_, forms_);
  request("POST", QStringLiteral("/cast/suggest"), &body, [this, generation](const Reply& reply) {
    if (generation != suggest_generation_) return;
    if (!reply.ok()) {
      designer_->show_suggest_message(one_line(reply));
      return;
    }
    designer_->show_suggestions(parse_suggestions(reply.data));
  });
}

void CastWidget::request_stub(const QJsonObject& traits, const QString& category,
                              const QString& source) {
  const quint64 generation = ++stub_generation_;
  const QJsonObject body = stub_body(traits, category);
  request("POST", QStringLiteral("/cast/stub"), &body, [this, generation, traits,
                                                        source](const Reply& reply) {
    if (generation != stub_generation_) return;  // the clipboard gets the latest ask only
    const QString markdown = reply.data.value(QStringLiteral("markdown")).toString();
    if (!reply.ok() || markdown.isEmpty()) {
      designer_->show_status(reply.ok() ? QStringLiteral("The server returned an empty stub.")
                                        : one_line(reply));
      return;
    }
    QGuiApplication::clipboard()->setText(markdown);
    QStringList left_out;
    for (const QString& path : traits_not_in_stub(markdown, traits)) left_out << field_label(path);
    const qsizetype carried = traits.size() - left_out.size();
    QString what = source;
    if (what.isEmpty() && traits.isEmpty()) {
      what = QStringLiteral("a blank card (no trait is picked)");
    } else if (what.isEmpty() && carried == 0) {
      what = QStringLiteral("a blank card");
    } else if (what.isEmpty()) {
      what = left_out.isEmpty()
                 ? QStringLiteral("the %1 picked trait(s)").arg(carried)
                 : QStringLiteral("%1 of the %2 picked traits").arg(carried).arg(traits.size());
    }
    QString done = QStringLiteral("Copied the card stub of %1 to the clipboard.").arg(what);
    QString footer = QStringLiteral("Cast: card stub copied");
    if (!left_out.isEmpty()) {
      const QString names = left_out.join(QStringLiteral(", "));
      done += QStringLiteral(" The stub leaves out: %1.").arg(names);
      footer += QStringLiteral(" without %1").arg(names);
    }
    designer_->show_status(done);
    if (status_callback_) status_callback_(footer.toStdString());
  });
}

void CastWidget::fetch_card_list() {
  const quint64 generation = ++cards_generation_;
  ApiRequest req;
  req.verb = "GET";
  req.path = QStringLiteral("/cast/cards");
  req.timeout_ms = kTimeoutMs;
  send(req, [this, generation](const ApiResponse& response) {
    if (generation != cards_generation_) return;
    const CardApiReply reply = read_card_reply(response);
    if (!reply.ok) {
      card_editor_->show_list_error(reply.message);
      return;
    }
    cards_loaded_ = true;
    std::vector<CardSummary> cards;
    for (const QJsonValue& item_val : reply.data.value(QStringLiteral("cards")).toArray()) {
      const QJsonObject obj = item_val.toObject();
      CardSummary summary;
      summary.id = obj.value(QStringLiteral("id")).toString();
      summary.name = obj.value(QStringLiteral("name")).toString();
      summary.category = obj.value(QStringLiteral("category")).toString();
      summary.path = obj.value(QStringLiteral("path")).toString();
      summary.folder = obj.value(QStringLiteral("folder")).toString();
      cards.push_back(std::move(summary));
    }
    card_editor_->set_card_list(cards, reply.data.value(QStringLiteral("schema")).toObject());
    // A screen reload reads the open card again too.
    const QString open = card_editor_->requested_path();
    if (!open.isEmpty()) fetch_card_document(open);
  });
}

void CastWidget::fetch_card_document(const QString& path) {
  const quint64 generation = ++card_doc_generation_;
  ApiRequest req;
  req.verb = "GET";
  req.path = QStringLiteral("/cast/card?path=") +
             QString::fromLatin1(QUrl::toPercentEncoding(path));
  req.timeout_ms = kTimeoutMs;
  send(req, [this, generation](const ApiResponse& response) {
    if (generation != card_doc_generation_) return;
    const CardApiReply reply = read_card_reply(response);
    if (!reply.ok) {
      card_editor_->show_card_error(reply.message);
      return;
    }
    card_editor_->set_card_document(
        reply.data.value(QStringLiteral("path")).toString(),
        reply.data.value(QStringLiteral("id")).toString(),
        reply.data.value(QStringLiteral("sha256")).toString(),
        reply.data.value(QStringLiteral("front_matter")).toObject(),
        reply.data.value(QStringLiteral("schema")).toObject());
  });
}

void CastWidget::request_card_diff(const QString& path, const QJsonObject& front_matter) {
  const quint64 generation = ++card_diff_generation_;
  const QJsonObject body{{QStringLiteral("path"), path},
                         {QStringLiteral("front_matter"), front_matter}};
  ApiRequest req;
  req.verb = "POST";
  req.path = QStringLiteral("/cast/card/diff");
  req.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
  req.content_type = "application/json";
  req.timeout_ms = kTimeoutMs;
  send(req, [this, generation, path](const ApiResponse& response) {
    if (generation != card_diff_generation_ || path != card_editor_->current_path()) return;
    const CardApiReply reply = read_card_reply(response);
    if (!reply.ok) {
      card_editor_->show_action_error(reply.message);
      return;
    }
    const bool valid = reply.data.value(QStringLiteral("valid")).toBool(true);
    const bool unchanged = reply.data.value(QStringLiteral("unchanged")).toBool(false);
    const QString diff = reply.data.value(QStringLiteral("diff")).toString();
    card_editor_->show_diff_result(
        valid, reply.errors, unchanged, diff,
        reply.data.value(QStringLiteral("current_sha256")).toString());
  });
}

void CastWidget::request_card_save(const QString& path, const QJsonObject& front_matter,
                                   const QString& expected_sha256) {
  const QJsonObject body{{QStringLiteral("path"), path},
                         {QStringLiteral("front_matter"), front_matter},
                         {QStringLiteral("expected_sha256"), expected_sha256}};
  ApiRequest req;
  req.verb = "POST";
  req.path = QStringLiteral("/cast/card/save");
  req.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
  req.content_type = "application/json";
  req.timeout_ms = kTimeoutMs;
  send(req, [this, path](const ApiResponse& response) {
    const CardApiReply reply = read_card_reply(response);
    const QString new_sha = reply.data.value(QStringLiteral("sha256")).toString();
    if (!card_editor_->finish_save(path, reply.ok ? new_sha : QString())) {
      if (status_callback_) {
        status_callback_(reply.ok ? "Cast: card saved" : "Cast: card save failed");
      }
      return;
    }
    if (reply.ok) {
      const QString sha = reply.data.value(QStringLiteral("sha256")).toString();
      const bool unchanged = reply.data.value(QStringLiteral("unchanged")).toBool(false);
      const QString diff = reply.data.value(QStringLiteral("diff")).toString();
      card_editor_->show_save_success(sha, unchanged, diff);
      if (status_callback_) status_callback_("Cast: card saved");
      return;
    }
    if (reply.status == 422 || reply.error == QStringLiteral("invalid_cards")) {
      card_editor_->show_save_invalid(reply.message, reply.errors);
      if (status_callback_) status_callback_("Cast: card save blocked (invalid)");
      return;
    }
    if (reply.status == 409 || reply.error == QStringLiteral("conflict")) {
      card_editor_->show_save_conflict(reply.message);
      if (status_callback_) status_callback_("Cast: card save conflict");
      return;
    }
    card_editor_->show_action_error(reply.message);
  });
}

}  // namespace rp::dashboard::cast
