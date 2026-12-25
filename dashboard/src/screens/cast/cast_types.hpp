#pragma once

// Plain data of the /cast replies. Field names follow the JSON of
// control/src/dashboard/cast/service.py.

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace rp::dashboard::cast {

struct Field {
  QString path;
  QString kind;  // "enum", "multi" or "tags"
  QJsonArray values;
};

struct CharacterRef {
  QString id;
  QString label;
  QString category;
};

struct Meta {
  QString schema;
  QStringList categories;  // categories that have at least one card
  int cards = 0;
  int forms = 0;
  std::vector<Field> fields;
  QMap<QString, QString> swatches;  // colour word -> "#rrggbb"
  std::vector<CharacterRef> characters;

  const Field* field(const QString& path) const;
  // Every category the schema allows, so a colour never moves when one is filtered out.
  QStringList category_order() const;
};

struct Record {
  QString id;
  QString base_id;
  QString label;
  QString category;
  QString form;
  QJsonObject values;
};

struct SharedFeature {
  QString name;
  double match = 0.0;
  QStringList shared;
};

struct LookPair {
  QString a;
  QString b;
  QString a_label;
  QString b_label;
  double score = 0.0;
  QStringList contexts;
  std::vector<SharedFeature> features;
  bool flagged = false;
};

struct ValueCount {
  QString value;
  int count = 0;
  QMap<QString, int> by_category;
  QStringList ids;
};

struct FieldCounts {
  QString path;
  QString kind;
  int n = 0;
  int decided = 0;
  std::vector<ValueCount> values;
  ValueCount tbd;
  ValueCount unset;
};

struct Crowd {
  QString value;
  int count = 0;
  double share = 0.0;
};

struct Coverage {
  QString path;
  bool judged = false;
  QStringList gaps;
  std::vector<Crowd> crowded;
};

struct Diversity {
  QString path;
  std::optional<double> score;  // empty when too few have decided the field
  int decided = 0;
  int possible = 0;
  int used = 0;
};

struct AgeBand {
  QString label;
  int count = 0;
  int estimated = 0;
  QMap<QString, int> by_category;
  QStringList ids;
};

struct Take {
  QString path;
  QJsonArray values;
  double gain = 0.0;
  std::optional<double> diversity;
  bool unused = false;
};

struct Avoid {
  QString path;
  QString value;
  int count = 0;
  double share = 0.0;
};

struct MapPoint {
  QString id;
  double x = 0.0;
  double y = 0.0;
};

struct PaletteClash {
  QString a;
  QString b;
  QString a_label;
  QString b_label;
  QStringList where;
  QStringList shared_named;
  QString same_main;
};

struct RomanceNode {
  QString id;
  QString label;
  QString category;
  int degree = 0;
};

struct RomanceEdge {
  QString a;
  QString b;
  QString a_label;
  QString b_label;
  QString gate;
  QString status;
  bool mirrored = false;
  bool gate_match = true;
};

struct Listing {  // a pairing listed on one card only, or naming a card that does not exist
  QString from;
  QString to;
  QString gate;
};

struct TraitPossible {
  QString id;
  QString label;
  QStringList settle;
};

struct TraitCell {
  QString x;
  QString y;
  int count = 0;
  QStringList ids;
};

struct TraitRing {
  QString x;
  QString y;
  int possible_count = 0;
  QStringList settle;
  std::vector<TraitPossible> possible;
};

struct TraitMap {
  QString x_field;
  QString y_field;
  QStringList xs;
  QStringList ys;
  std::vector<TraitCell> cells;
  std::vector<TraitRing> rings;
  QStringList unknown_ids;
  QStringList na_ids;
  QString note;

  const TraitCell* cell(const QString& x, const QString& y) const;
  const TraitRing* ring(const QString& x, const QString& y) const;
};

struct RepresentationRow {
  QString value;
  int count = 0;
  double share = 0.0;
  double target = 0.0;
  double delta = 0.0;
  QStringList ids;
};

struct RepresentationField {
  QString path;
  int decided = 0;
  std::vector<RepresentationRow> values;
};

struct Representation {
  QString mix;    // "even_spread" until a custom mix is set
  QString label;  // says which mix the bars use
  std::vector<RepresentationField> fields;
};

struct RadarAxis {
  QString path;
  QString label;
  QString value;
  std::optional<double> score;
};

struct RadarSeries {
  QString id;
  QString label;
  std::optional<double> score;
  std::vector<RadarAxis> axes;
};

struct Radar {
  RadarSeries subject;
  std::vector<RadarSeries> neighbours;
  std::vector<RadarAxis> neighbour_mean;
  QString note;
};

struct DriftAsset {
  QString kind;
  QString path;
  QString made;
  QStringList fields_changed;
};

struct DriftRow {
  QString id;
  QString label;
  QString category;
  QString card;
  QString card_current_since;
  std::vector<DriftAsset> assets;
};

struct Drift {
  int count = 0;
  QString note;
  std::vector<DriftRow> characters;
};

struct LibraryCell {
  QString x;
  QString y;
  int game = 0;
  int references = 0;
  int archived = 0;
  int concepts = 0;
};

struct CoverageRow {
  QString id;     // card id only
  QString group;  // Staff, Enemies, Playable, or other
  bool refs = false;
  bool has_concept = false;
  bool model = false;
};

struct MatchCard {
  QString id;
  QString kind;
  QString status;
  QStringList matched;
  QStringList missed;
  QStringList unknown;
  bool no_cell = false;
};

enum class CellEmphasis { Card, Neutral, ExploitLit, ExploreDim, ExploreLit };

struct LibraryView {
  bool live_catalog_opened = false;
  QString note;
  int listings = 0;
  int sources = 0;
  int games = 0;
  int concepts = 0;
  int references = 0;
  int archived = 0;
  int dropped = 0;
  double coverage = 0.0;
  double exploration_ratio = 0.0;
  int concepts_waiting = 0;
  QStringList no_cell;
  QStringList unused_concepts;
  QStringList active_review;
  QStringList exploit_ids;
  QStringList explore_ids;
  std::vector<LibraryCell> cells;
  std::vector<CoverageRow> coverage_rows;
  std::vector<MatchCard> exploit;
  std::vector<MatchCard> explore;
  bool migration_applied = false;
  bool store_accepted = false;
  QString pairwise_left;
  QString pairwise_right;
  QString pairwise_note;
  QStringList m4_lines;

  const LibraryCell* cell(const QString& x, const QString& y) const;
};

struct View {
  int n = 0;
  QMap<QString, int> by_category;
  std::vector<Record> records;
  std::vector<FieldCounts> counts;
  std::vector<Coverage> coverage;
  std::vector<Diversity> diversity;  // lowest score first, as sent
  std::vector<AgeBand> ages;
  std::vector<AgeBand> true_ages;  // years lived; empty on older /cast replies
  QStringList matrix_ids;
  QStringList matrix_labels;
  std::vector<std::vector<std::optional<double>>> matrix;
  std::vector<LookPair> closest;
  std::vector<LookPair> flagged;
  int skipped_pairs = 0;
  std::vector<MapPoint> map;
  std::optional<double> explained;
  QStringList cluster_order;
  std::vector<PaletteClash> clashes;
  std::vector<RomanceNode> nodes;
  std::vector<RomanceEdge> edges;
  QStringList unpaired;
  std::vector<Listing> one_sided;
  std::vector<Listing> missing_targets;
  int tbd_total = 0;
  std::vector<Take> take;
  std::vector<Avoid> avoid;
  QStringList empty_age_bands;  // the ones worth designing for
  QMap<QString, double> rarity;

  const Record* record(const QString& id) const;
  QString label(const QString& id) const;  // the id itself when it is not in this view

  TraitMap trait_map;
  Representation representation;
  QMap<QString, TraitMap> trait_map_windows;
  LibraryView library;
  int accepted_measurements = 0;
};

struct ArtLock {
  QString path;
  QString form;
  QString expression;
  QString take;
  QString state;  // ok, changed, unhashed, missing, outside
};

struct ArtRow {
  QString id;
  QString label;
  QString category;
  QString status;
  QString tier;
  std::vector<ArtLock> locks;
  QStringList expressions;
  QStringList expressions_missing;
};

struct Issue {
  QString severity;  // "error" or "warning"
  QString code;
  QString id;
  QString label;
  QString message;
};

struct Neighbour {
  QString id;
  QString label;
  double score = 0.0;
  QStringList contexts;
  QStringList shared;  // "hair colour: black"
};

struct FormRef {
  QString id;
  QString label;
  QString kind;
};

struct Pairing {
  QString with;
  QString gate;
  QString status;
};

struct Profile {
  QString id;
  QString label;
  QString category;
  QString file;
  QJsonObject card;
  std::vector<FormRef> forms;
  std::vector<Neighbour> neighbours;
  std::optional<double> rarity_bits;
  QString rarest;
  // False when the service sends no list at all (it does for forms): that is not "none".
  bool undecided_known = false;
  QStringList undecided;
  QStringList open_with_value;
  std::optional<ArtRow> art;
  std::vector<Issue> issues;
  std::vector<Pairing> pairs;
  Radar radar;
};

struct Health {
  std::vector<Issue> issues;  // errors first, as sent
  int errors = 0;
  int warnings = 0;
  int locks = 0;
  int locks_ok = 0;
  std::vector<ArtRow> art;
  QStringList expressions;
  Drift drift;
  LibraryView library;
};

struct Held {
  QString value;
  QStringList ids;
};

struct KitField {
  QString path;
  std::vector<Held> held;
  QStringList undecided;
  QStringList missing;
};

struct Squad {
  QString squad;
  std::vector<CharacterRef> members;
  std::vector<KitField> fields;
};

struct Wing {
  QString id;
  QString name;
  std::vector<CharacterRef> cards;
  QStringList residents;
  QStringList residents_without_card;
};

struct Composition {
  std::vector<Squad> squads;
  std::vector<Wing> wings;
};

struct DiversityDelta {
  QString path;
  double before = 0.0;
  double after = 0.0;
  double delta = 0.0;
};

struct TraitValue {
  QString path;
  QString value;
};

struct Sketch {
  std::optional<double> score;  // suggestions only
  QJsonObject traits;
  std::vector<Neighbour> neighbours;
  std::vector<DiversityDelta> diversity;
  std::vector<TraitValue> fills_gaps;
  std::vector<TraitValue> adds_to_crowded;
  double total_gain = 0.0;
};

struct Suggestions {
  int seed = 0;
  std::vector<Sketch> sketches;
};

}  // namespace rp::dashboard::cast
