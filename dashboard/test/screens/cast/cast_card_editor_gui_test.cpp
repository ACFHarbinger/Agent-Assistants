// Offscreen GUI test for the Cast screen's schema-driven Card Editor tab.
// Uses strictly anonymous synthetic fixtures (char_alpha, char_beta) and an
// in-process fake transport implementing the /cast/cards, /cast/card,
// /cast/card/diff, and /cast/card/save contract.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QUrl>

#include <clocale>
#include <iostream>
#include <vector>

#include "cast_fake_server.hpp"
#include "screens/cast/cast_card_editor_view.hpp"
#include "screens/cast/cast_screen.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::cast;
using cast_test::ApiCallback;
using cast_test::ApiRequest;
using cast_test::ApiResponse;
using cast_test::FakeServer;
using cast_test::g_failures;
using cast_test::reply;

namespace {

QJsonObject synthetic_schema() {
  const QByteArray raw = R"({
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "type": "object",
    "required": ["version", "id", "name", "category", "age", "role", "physical", "stats", "personality", "preferences"],
    "properties": {
      "version": { "const": "rp-character-card@1" },
      "id": { "$ref": "#/$defs/id" },
      "name": { "type": "string", "minLength": 1 },
      "category": { "enum": ["playable", "staff", "npc", "elite", "boss", "enemy"] },
      "squad": { "enum": [1, 2, null] },
      "faction": { "oneOf": [{ "$ref": "#/$defs/id" }, { "type": "null" }] },
      "age": { "type": ["integer", "null"], "minimum": 18, "maximum": 65 },
      "role": { "type": "string" },
      "physical": { "$ref": "#/$defs/physical" },
      "stats": {
        "allOf": [
          { "$ref": "#/$defs/stats" },
          { "required": ["height_cm", "hair_colour"] }
        ]
      },
      "personality": {
        "type": "object",
        "required": ["traits", "archetype"],
        "properties": {
          "traits": { "type": "array", "items": { "$ref": "#/$defs/tag" } },
          "archetype": { "enum": ["stoic", "genki", "mentor", null] }
        }
      },
      "preferences": {
        "type": "object",
        "required": ["likes", "dislikes", "romance_tags"],
        "properties": {
          "likes": { "type": "array", "items": { "type": "string" } },
          "dislikes": { "type": "array", "items": { "type": "string" } },
          "romance_tags": { "type": "array", "items": { "$ref": "#/$defs/tag" } }
        }
      },
      "abilities": { "$ref": "#/$defs/abilities" },
      "forms": {
        "type": "array",
        "items": {
          "type": "object",
          "required": ["id", "kind"],
          "properties": {
            "id": { "$ref": "#/$defs/id" },
            "kind": { "enum": ["persona", "state", "phase", "skin"] }
          }
        }
      }
    },
    "$defs": {
      "id": { "type": "string", "pattern": "^[a-z][a-z0-9_]*$" },
      "tag": { "type": "string", "pattern": "^[a-z][a-z0-9-]*$" },
      "hairColour": { "enum": ["black", "silver", "crimson", "gold", null] },
      "weapon": { "enum": ["sword", "staff", "bow", "none", null] },
      "physical": {
        "type": "object",
        "properties": {
          "build": { "type": ["string", "null"] },
          "hair": { "type": ["string", "null"] }
        }
      },
      "stats": {
        "type": "object",
        "properties": {
          "height_cm": { "type": ["integer", "null"], "minimum": 130, "maximum": 230 },
          "hair_colour": { "$ref": "#/$defs/hairColour" }
        }
      },
      "abilities": {
        "type": "object",
        "properties": {
          "combat_role": { "enum": ["striker", "tank", "support", null] },
          "weapon": { "$ref": "#/$defs/weapon" },
          "element": { "enum": ["fire", "ice", "wind", "none", null] }
        }
      }
    }
  })";
  return QJsonDocument::fromJson(raw).object();
}

QJsonObject alpha_front_matter() {
  return QJsonObject{
      {"version", "rp-character-card@1"},
      {"id", "char_alpha"},
      {"name", "Agent Alpha"},
      {"category", "playable"},
      {"squad", 1},
      {"faction", "vanguard_unit"},
      {"age", 24},
      {"role", "Scout"},
      {"physical", QJsonObject{{"build", "athletic"}, {"hair", "short silver"}}},
      {"stats", QJsonObject{{"height_cm", 170}, {"hair_colour", "silver"}}},
      {"personality",
       QJsonObject{{"traits", QJsonArray{"calm", "focused"}}, {"archetype", "stoic"}}},
      {"preferences", QJsonObject{{"likes", QJsonArray{"tea", "quiet mornings"}},
                                  {"dislikes", QJsonArray{"noise"}},
                                  {"romance_tags", QJsonArray{"slow-burn"}}}},
      {"abilities",
       QJsonObject{{"combat_role", "striker"}, {"weapon", "sword"}, {"element", "wind"}}},
      {"forms", QJsonArray{QJsonObject{{"id", "night_ops"}, {"kind", "skin"}}}},
      {"x-custom-note", "preserve-me-on-roundtrip"},
  };
}

struct CardEditorFakeServer {
  FakeServer base;
  QJsonObject schema = synthetic_schema();
  QJsonObject stored_alpha = alpha_front_matter();
  QString alpha_sha = QStringLiteral("aaa1111111111111111111111111111111111111111111111111111111111111");
  bool force_conflict = false;
  std::vector<ApiRequest> card_requests;

  static QByteArray json_bytes(const QJsonObject& obj) {
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
  }

  void answer(const ApiRequest& req, const ApiCallback& done) {
    if (req.path == "/cast/cards") {
      card_requests.push_back(req);
      const QJsonArray cards{
          QJsonObject{{"id", "char_alpha"},
                      {"name", "Agent Alpha"},
                      {"category", "playable"},
                      {"path", "docs/design/characters/playable/char_alpha.md"},
                      {"folder", "playable"}},
          QJsonObject{{"id", "char_beta"},
                      {"name", "Agent Beta"},
                      {"category", "elite"},
                      {"path", "docs/design/characters/elites/char_beta.md"},
                      {"folder", "elites"}},
      };
      done(reply(200, json_bytes({{"ok", true},
                                  {"data", QJsonObject{{"cards", cards}, {"schema", schema}}}})));
      return;
    }

    if (req.path.startsWith("/cast/card?")) {
      card_requests.push_back(req);
      const QString wanted =
          QUrl::fromPercentEncoding(req.path.mid(QStringLiteral("/cast/card?path=").size()).toUtf8());
      if (wanted == "docs/design/characters/playable/char_alpha.md") {
        done(reply(200, json_bytes({{"ok", true},
                                    {"data", QJsonObject{{"path", wanted},
                                                         {"id", "char_alpha"},
                                                         {"sha256", alpha_sha},
                                                         {"front_matter", stored_alpha},
                                                         {"schema", schema}}}})));
      } else {
        done(reply(404, json_bytes({{"ok", false}, {"error", "not_found"}, {"message", "Unknown card"}})));
      }
      return;
    }

    if (req.path == "/cast/card/diff") {
      card_requests.push_back(req);
      const QJsonObject body = QJsonDocument::fromJson(req.body).object();
      const QJsonObject fm = body.value("front_matter").toObject();
      const bool empty_name = fm.value("name").toString().trimmed().isEmpty();
      const bool unchanged = (fm == stored_alpha);
      QJsonArray errors;
      if (empty_name) errors.append("name: must be non-empty");
      const QString diff = unchanged
                               ? QString()
                               : QStringLiteral("--- a/char_alpha.md\n+++ b/char_alpha.md\n"
                                                "-name: %1\n+name: %2\n")
                                     .arg(stored_alpha.value("name").toString(),
                                          fm.value("name").toString());
      done(reply(200, json_bytes({{"ok", true},
                                  {"data", QJsonObject{{"path", body.value("path").toString()},
                                                       {"valid", !empty_name},
                                                       {"errors", errors},
                                                       {"unchanged", unchanged},
                                                       {"diff", diff},
                                                       {"current_sha256", alpha_sha},
                                                       {"proposed_sha256", "bbb2222222222222"}}}})));
      return;
    }

    if (req.path == "/cast/card/save") {
      card_requests.push_back(req);
      const QJsonObject body = QJsonDocument::fromJson(req.body).object();
      const QJsonObject fm = body.value("front_matter").toObject();
      const QString expected = body.value("expected_sha256").toString();

      if (force_conflict || expected != alpha_sha) {
        done(reply(409, json_bytes({{"ok", false},
                                    {"error", "conflict"},
                                    {"message", "Card modified on disk"}})));
        return;
      }

      QJsonArray problems;
      if (fm.value("name").toString().trimmed().isEmpty()) {
        problems.append("name: '' is too short");
      }
      if (!problems.isEmpty()) {
        done(reply(422, json_bytes({{"ok", false},
                                    {"error", "invalid_cards"},
                                    {"message", "Card failed validation"},
                                    {"problems", problems},
                                    {"data", QJsonObject{{"valid", false},
                                                         {"errors", problems},
                                                         {"written", false}}}})));
        return;
      }

      const bool unchanged = (fm == stored_alpha);
      const QString diff = unchanged
                               ? QString()
                               : QStringLiteral("--- a/char_alpha.md\n+++ b/char_alpha.md\n"
                                                "-name: %1\n+name: %2\n")
                                     .arg(stored_alpha.value("name").toString(),
                                          fm.value("name").toString());
      stored_alpha = fm;
      alpha_sha = QStringLiteral("ccc3333333333333333333333333333333333333333333333333333333333333");
      done(reply(200, json_bytes({{"ok", true},
                                  {"data", QJsonObject{{"path", body.value("path").toString()},
                                                       {"valid", true},
                                                       {"errors", QJsonArray{}},
                                                       {"written", true},
                                                       {"unchanged", unchanged},
                                                       {"sha256", alpha_sha},
                                                       {"diff", diff}}}})));
      return;
    }

    base.answer(req, done);
  }
};

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  CardEditorFakeServer server;
  CastWidget cast;
  cast.set_transport([&server](const ApiRequest& req, ApiCallback done) {
    server.answer(req, done);
  });
  cast.resize(1060, 620);
  cast.show();

  // 1. Switch to Card Editor tab -> loads card list and schema.
  cast.reload();
  cast.show_tab(Tab::CardEditor);
  QApplication::processEvents();
  CHECK(cast.current_tab() == Tab::CardEditor);
  CHECK(QString::fromLatin1(tab_key(Tab::CardEditor)) == "card-editor");

  CardEditorView* editor = cast.card_editor();
  CHECK(editor != nullptr);
  CHECK(editor->card_tree()->topLevelItemCount() == 2);
  CHECK(editor->card_tree()->topLevelItem(0)->text(0) == "playable/");
  CHECK(editor->card_tree()->topLevelItem(1)->text(0) == "elites/");

  // Filter hides non-matching folder/card.
  editor->filter_edit()->setText("Beta");
  CHECK(editor->card_tree()->topLevelItem(0)->isHidden());
  CHECK(!editor->card_tree()->topLevelItem(1)->isHidden());
  editor->filter_edit()->clear();
  CHECK(!editor->card_tree()->topLevelItem(0)->isHidden());

  // 2. Open char_alpha -> verify schema-driven fields populated.
  const QString alpha_path = QStringLiteral("docs/design/characters/playable/char_alpha.md");
  editor->select_card_by_path(alpha_path);
  QApplication::processEvents();
  CHECK(editor->current_path() == alpha_path);
  CHECK(editor->current_id() == "char_alpha");
  CHECK(!editor->is_dirty());

  auto* name_edit = qobject_cast<QLineEdit*>(editor->field_widget("name"));
  auto* hair_combo = qobject_cast<QComboBox*>(editor->field_widget("stats.hair_colour"));
  auto* weapon_combo = qobject_cast<QComboBox*>(editor->field_widget("abilities.weapon"));
  auto* likes_edit = qobject_cast<QPlainTextEdit*>(editor->field_widget("preferences.likes"));
  auto* forms_edit = qobject_cast<QPlainTextEdit*>(editor->field_widget("forms"));
  auto* faction_edit = qobject_cast<QLineEdit*>(editor->field_widget("faction"));

  CHECK(name_edit != nullptr && name_edit->text() == "Agent Alpha");
  CHECK(hair_combo != nullptr && hair_combo->currentText() == "silver");
  CHECK(weapon_combo != nullptr && weapon_combo->currentText() == "sword");
  CHECK(likes_edit != nullptr && likes_edit->toPlainText().contains("quiet mornings"));
  CHECK(forms_edit != nullptr && forms_edit->toPlainText().contains("night_ops"));
  CHECK(faction_edit != nullptr && faction_edit->text() == "vanguard_unit");

  // 3. Edit fields -> dirty state, round-trip preserves x-custom-note.
  name_edit->setText("Agent Alpha Prime");
  weapon_combo->setCurrentText("bow");
  CHECK(editor->is_dirty());
  const QJsonObject edited_fm = editor->front_matter();
  CHECK(edited_fm.value("name").toString() == "Agent Alpha Prime");
  CHECK(edited_fm.value("abilities").toObject().value("weapon").toString() == "bow");
  CHECK(edited_fm.value("x-custom-note").toString() == "preserve-me-on-roundtrip");

  // 4. Preview Diff -> unified diff displayed.
  editor->diff_button()->click();
  QApplication::processEvents();
  CHECK(editor->diff_viewer()->toPlainText().contains("+name: Agent Alpha Prime"));
  CHECK(!editor->error_list()->isVisible());

  // 5. Blocked invalid save on 422 -> shows validation errors and keeps edits unsaved.
  name_edit->setText("");
  const QString sha_before_invalid = editor->current_sha256();
  editor->save_button()->click();
  QApplication::processEvents();
  CHECK(editor->error_list()->isVisible());
  CHECK(editor->error_list()->count() == 1);
  CHECK(editor->error_list()->item(0)->text().contains("too short"));
  CHECK(editor->is_dirty());
  CHECK(editor->current_sha256() == sha_before_invalid);

  // 6. Conflict on 409 -> shows conflict banner and keeps edits unsaved.
  name_edit->setText("Agent Alpha Prime");
  server.force_conflict = true;
  editor->save_button()->click();
  QApplication::processEvents();
  CHECK(editor->error_list()->isVisible());
  CHECK(editor->error_list()->item(0)->text().contains("Conflict (409)"));
  CHECK(editor->is_dirty());
  server.force_conflict = false;

  // 7. Valid save on 200 -> updates sha256, clears dirty, hides errors, preserves x-custom-note.
  editor->save_button()->click();
  QApplication::processEvents();
  CHECK(!editor->is_dirty());
  CHECK(!editor->error_list()->isVisible());
  CHECK(editor->current_sha256() == server.alpha_sha);
  CHECK(server.stored_alpha.value("name").toString() == "Agent Alpha Prime");
  CHECK(server.stored_alpha.value("abilities").toObject().value("weapon").toString() == "bow");
  CHECK(server.stored_alpha.value("x-custom-note").toString() == "preserve-me-on-roundtrip");

  // 8. Revert restores last saved state.
  name_edit->setText("Temporary Unsaved Name");
  CHECK(editor->is_dirty());
  editor->revert_button()->click();
  QApplication::processEvents();
  CHECK(!editor->is_dirty());
  auto* reverted_name = qobject_cast<QLineEdit*>(editor->field_widget("name"));
  CHECK(reverted_name != nullptr && reverted_name->text() == "Agent Alpha Prime");

  // Minimum size hint stays within 1040x620.
  CHECK(cast.minimumSizeHint().width() <= 1040 && cast.minimumSizeHint().height() <= 620);
  CHECK(!cast.grab().isNull());

  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "cast_card_editor_gui_test: all checks passed\n";
  return 0;
}
