#pragma once

// CPU-only ordered membership, verification, and canonical manifest I/O for Qt clients.
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QPoint>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace selection {

inline constexpr const char *kSchemaVersion = "rp.selection_manifest.v1";

struct Roles {
    bool review, registration, composite, barrier;
    bool operator==(const Roles &o) const {
        return review == o.review && registration == o.registration &&
               composite == o.composite && barrier == o.barrier;
    }
};

inline QByteArray digest(const QDir &root, const QString &path, const QString &id) {
    const auto base = root.canonicalPath();
    const auto target = QFileInfo(root.filePath(path)).canonicalFilePath();
    const auto relative = QDir(base).relativeFilePath(target);
    if (base.isEmpty() || target.isEmpty() || QDir::isAbsolutePath(path) ||
        relative == ".." || relative.startsWith("../") || QDir::isAbsolutePath(relative) ||
        !QFileInfo(target).isFile()) {
        throw std::invalid_argument((id + ": missing or out-of-root member").toStdString());
    }
    QFile file(target);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) || file.error() != QFile::NoError)
        throw std::runtime_error((id + ": cannot read member").toStdString());
    return hash.result().toHex();
}

struct Member {
    QString id, path;
    QByteArray sha256;
    QString source, run, frame;
    std::optional<QString> shot, hold;
    bool cutBarrier;
    Roles roles;
    std::optional<qint64> timestampMs;
    QList<QPoint> polygon;

    void verify(const QDir &root) const {
        if (digest(root, path, id) != sha256)
            throw std::invalid_argument((id + ": SHA-256 mismatch").toStdString());
    }
    bool operator==(const Member &o) const {
        return id == o.id && path == o.path && sha256 == o.sha256 &&
               source == o.source && run == o.run && frame == o.frame &&
               shot == o.shot && hold == o.hold && cutBarrier == o.cutBarrier &&
               roles == o.roles && timestampMs == o.timestampMs && polygon == o.polygon;
    }
};

struct Exclusion {
    QString id, reason;
    bool restored = false;
    bool operator==(const Exclusion &o) const {
        return id == o.id && reason == o.reason && restored == o.restored;
    }
};

namespace detail {

inline bool isLowerHex64(const QByteArray &hex) {
    return hex.size() == 64 && std::all_of(hex.cbegin(), hex.cend(), [](char raw) {
        const auto c = static_cast<unsigned char>(raw);
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

inline bool isCanonicalIntKey(const QString &key) {
    static const QRegularExpression re(QStringLiteral("^(0|-?[1-9][0-9]*)$"));
    return re.match(key).hasMatch();
}

// Escapes identically to Python json.dumps(value, ensure_ascii=False, separators=(",", ":")).
inline void appendJsonStr(QByteArray &out, const QString &value) {
    static constexpr char kHex[] = "0123456789abcdef";
    out.append('"');
    for (char raw : value.toUtf8()) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"': out.append("\\\"", 2); break;
        case '\\': out.append("\\\\", 2); break;
        case '\b': out.append("\\b", 2); break;
        case '\f': out.append("\\f", 2); break;
        case '\n': out.append("\\n", 2); break;
        case '\r': out.append("\\r", 2); break;
        case '\t': out.append("\\t", 2); break;
        default:
            if (c < 0x20) {
                out.append("\\u00", 4).append(kHex[(c >> 4) & 0x0f]).append(kHex[c & 0x0f]);
            } else {
                out.append(raw);
            }
        }
    }
    out.append('"');
}

inline void appendOptStr(QByteArray &out, const std::optional<QString> &value) {
    if (value.has_value())
        appendJsonStr(out, *value);
    else
        out.append("null", 4);
}

inline void appendBool(QByteArray &out, bool value) {
    out.append(value ? "true" : "false");
}

inline void requireExactKeys(const QJsonObject &obj, const QSet<QString> &want, const char *label) {
    const QStringList keys = obj.keys();
    if (QSet<QString>(keys.cbegin(), keys.cend()) != want)
        throw std::invalid_argument(std::string(label) + ": unexpected or missing keys");
}

inline QString reqStr(const QJsonValue &val, const char *label, bool allowEmpty = false) {
    if (!val.isString())
        throw std::invalid_argument(std::string(label) + ": expected string");
    const QString s = val.toString();
    if (!allowEmpty && s.trimmed().isEmpty())
        throw std::invalid_argument(std::string(label) + ": expected non-empty string");
    return s;
}

inline std::optional<QString> reqOptStr(const QJsonValue &val, const char *label) {
    return val.isNull() ? std::nullopt : std::optional<QString>(reqStr(val, label, true));
}

inline bool reqBool(const QJsonValue &val, const char *label) {
    if (!val.isBool())
        throw std::invalid_argument(std::string(label) + ": expected boolean");
    return val.toBool();
}

inline qint64 reqInt64(const QJsonValue &val, const char *label) {
    if (!val.isDouble())
        throw std::invalid_argument(std::string(label) + ": expected integer");
    const double d = val.toDouble();
    if (!std::isfinite(d) || std::trunc(d) != d ||
        d < -9007199254740992.0 || d > 9007199254740992.0) {
        throw std::invalid_argument(std::string(label) + ": invalid integer");
    }
    return static_cast<qint64>(d);
}

inline int reqInt32(const QJsonValue &val, const char *label) {
    const qint64 n = reqInt64(val, label);
    if (n < std::numeric_limits<int>::min() || n > std::numeric_limits<int>::max())
        throw std::invalid_argument(std::string(label) + ": integer out of 32-bit range");
    return static_cast<int>(n);
}

inline QJsonObject reqObj(const QJsonValue &val, const QSet<QString> &keys, const char *label) {
    if (!val.isObject())
        throw std::invalid_argument(std::string(label) + ": expected object");
    const QJsonObject obj = val.toObject();
    requireExactKeys(obj, keys, label);
    return obj;
}

inline Member parseMember(const QJsonValue &val) {
    static const QSet<QString> kMemberKeys{
        QStringLiteral("member_id"), QStringLiteral("path"), QStringLiteral("sha256"),
        QStringLiteral("source_id"), QStringLiteral("run_id"), QStringLiteral("frame_id"),
        QStringLiteral("shot_id"), QStringLiteral("hold_id"), QStringLiteral("cut_barrier"),
        QStringLiteral("roles"), QStringLiteral("timestamp_ms"), QStringLiteral("polygon")};
    static const QSet<QString> kRoleKeys{
        QStringLiteral("review"), QStringLiteral("registration"),
        QStringLiteral("composite"), QStringLiteral("barrier")};
    const QJsonObject obj = reqObj(val, kMemberKeys, "member");
    const QJsonObject r = reqObj(obj[u"roles"], kRoleKeys, "roles");
    std::optional<qint64> timestampMs;
    if (const auto rawTs = obj[u"timestamp_ms"]; !rawTs.isNull()) {
        const qint64 ts = reqInt64(rawTs, "member.timestamp_ms");
        if (ts < 0)
            throw std::invalid_argument("member.timestamp_ms: must be >= 0");
        timestampMs = ts;
    }
    const auto rawPoly = obj[u"polygon"];
    if (!rawPoly.isArray())
        throw std::invalid_argument("member.polygon: expected array");
    const QJsonArray polyArr = rawPoly.toArray();
    if (!polyArr.isEmpty() && polyArr.size() < 3)
        throw std::invalid_argument("member.polygon: must be empty or have >= 3 vertices");
    QList<QPoint> polygon;
    polygon.reserve(polyArr.size());
    for (const auto &entry : polyArr) {
        if (!entry.isArray() || entry.toArray().size() != 2)
            throw std::invalid_argument("member.polygon: expected [x, y] pair");
        const QJsonArray pt = entry.toArray();
        polygon.append(QPoint(reqInt32(pt[0], "polygon.x"), reqInt32(pt[1], "polygon.y")));
    }
    return Member{
        reqStr(obj[u"member_id"], "member.member_id"), reqStr(obj[u"path"], "member.path"),
        reqStr(obj[u"sha256"], "member.sha256").toUtf8(), reqStr(obj[u"source_id"], "member.source_id"),
        reqStr(obj[u"run_id"], "member.run_id"), reqStr(obj[u"frame_id"], "member.frame_id"),
        reqOptStr(obj[u"shot_id"], "member.shot_id"), reqOptStr(obj[u"hold_id"], "member.hold_id"),
        reqBool(obj[u"cut_barrier"], "member.cut_barrier"),
        Roles{reqBool(r[u"review"], "roles.review"), reqBool(r[u"registration"], "roles.registration"),
              reqBool(r[u"composite"], "roles.composite"), reqBool(r[u"barrier"], "roles.barrier")},
        timestampMs, std::move(polygon)};
}

inline Exclusion parseExclusion(const QJsonValue &val) {
    static const QSet<QString> kKeys{
        QStringLiteral("member_id"), QStringLiteral("reason"), QStringLiteral("restored")};
    const QJsonObject obj = reqObj(val, kKeys, "ledger entry");
    return Exclusion{reqStr(obj[u"member_id"], "ledger.member_id"),
                     reqStr(obj[u"reason"], "ledger.reason"),
                     reqBool(obj[u"restored"], "ledger.restored")};
}

inline bool hasRole(const Roles &roles, QStringView role) {
    if (role == u"review") return roles.review;
    if (role == u"registration") return roles.registration;
    if (role == u"composite") return roles.composite;
    if (role == u"barrier") return roles.barrier;
    throw std::invalid_argument("unknown role");
}

} // namespace detail

class Selection {
    QList<Member> rows;
    QList<Exclusion> history;
    QString id_;
    QMap<int, QStringList> gaps_;

public:
    explicit Selection(QList<Member> members,
                       QList<Exclusion> history = {},
                       QString manifestId = QStringLiteral("sel-default"),
                       QMap<int, QStringList> uncoveredStrips = {})
        : rows(std::move(members)), history(std::move(history)),
          id_(std::move(manifestId)), gaps_(std::move(uncoveredStrips)) {
        if (id_.trimmed().isEmpty())
            throw std::invalid_argument("missing manifest ID");
        QSet<QString> ids;
        for (const auto &row : rows) {
            if (row.id.trimmed().isEmpty() || row.path.trimmed().isEmpty() ||
                row.source.trimmed().isEmpty() || row.run.trimmed().isEmpty() ||
                row.frame.trimmed().isEmpty() || ids.contains(row.id)) {
                throw std::invalid_argument("missing or duplicate member identity");
            }
            if (!detail::isLowerHex64(row.sha256))
                throw std::invalid_argument((row.id + ": invalid SHA-256").toStdString());
            if (row.timestampMs.has_value() && *row.timestampMs < 0)
                throw std::invalid_argument((row.id + ": invalid timestamp").toStdString());
            if (!row.polygon.isEmpty() && row.polygon.size() < 3)
                throw std::invalid_argument((row.id + ": invalid polygon").toStdString());
            ids.insert(row.id);
        }
        QSet<QString> hidden;
        for (const auto &entry : this->history) {
            if (!ids.contains(entry.id) || entry.reason.trimmed().isEmpty() ||
                hidden.contains(entry.id)) {
                throw std::invalid_argument("invalid exclusion history");
            }
            if (!entry.restored)
                hidden.insert(entry.id);
        }
        for (auto it = gaps_.constBegin(); it != gaps_.constEnd(); ++it) {
            QSet<QString> seen;
            for (const auto &mid : it.value()) {
                if (!ids.contains(mid) || seen.contains(mid))
                    throw std::invalid_argument("invalid uncovered_strips contributor");
                seen.insert(mid);
            }
        }
    }

    bool operator==(const Selection &o) const {
        return rows == o.rows && history == o.history && id_ == o.id_ && gaps_ == o.gaps_;
    }
    const QList<Member> &members() const { return rows; }
    const QList<Exclusion> &ledger() const { return history; }
    const QString &manifest_id() const { return id_; }
    const QMap<int, QStringList> &uncovered_strips() const { return gaps_; }

    void verify(const QDir &root) const {
        for (const auto &row : rows)
            row.verify(root);
    }

    bool excluded(const QString &id) const {
        for (const auto &entry : history)
            if (entry.id == id && !entry.restored)
                return true;
        return false;
    }

    void exclude(const QString &id, const QString &reason) {
        if (reason.trimmed().isEmpty() || excluded(id))
            throw std::invalid_argument("missing exclusion reason or already excluded");
        for (const auto &row : rows) {
            if (row.id == id) {
                history.append(Exclusion{id, reason});
                return;
            }
        }
        throw std::invalid_argument("unknown member");
    }

    void restore(const QString &id) {
        for (auto &entry : history) {
            if (entry.id == id && !entry.restored) {
                entry.restored = true;
                return;
            }
        }
        throw std::invalid_argument("no active exclusion");
    }

    QList<Member> for_role(QStringView role) const {
        QSet<QString> hidden;
        for (const auto &entry : history)
            if (!entry.restored)
                hidden.insert(entry.id);
        QList<Member> out;
        for (const auto &row : rows) {
            if (detail::hasRole(row.roles, role) && (role == u"barrier" || !hidden.contains(row.id)))
                out.append(row);
        }
        return out;
    }

    QMap<int, QStringList> coverage_gaps(const QMap<QString, QSet<int>> &support) const {
        QSet<QString> memberIds, supportIds;
        for (const auto &row : rows)
            memberIds.insert(row.id);
        for (auto it = support.constBegin(); it != support.constEnd(); ++it)
            supportIds.insert(it.key());
        if (supportIds != memberIds)
            throw std::invalid_argument("coverage requires one support set per member");
        QSet<int> covered;
        for (const auto &row : for_role(u"composite"))
            covered.unite(support.value(row.id));
        QMap<int, QStringList> sources;
        for (const auto &row : rows) {
            QSet<int> lost = support.value(row.id);
            lost.subtract(covered);
            for (int strip : std::as_const(lost))
                sources[strip].append(row.id);
        }
        return sources;
    }

    QByteArray to_json_bytes() const {
        QByteArray out = "{\"schema_version\":";
        detail::appendJsonStr(out, QString::fromLatin1(kSchemaVersion));
        out.append(",\"manifest_id\":");
        detail::appendJsonStr(out, id_);
        out.append(",\"members\":[");
        for (qsizetype i = 0; i < rows.size(); ++i) {
            if (i > 0) out.append(',');
            const auto &m = rows[i];
            out.append("{\"member_id\":"); detail::appendJsonStr(out, m.id);
            out.append(",\"path\":"); detail::appendJsonStr(out, m.path);
            out.append(",\"sha256\":"); detail::appendJsonStr(out, QString::fromLatin1(m.sha256));
            out.append(",\"source_id\":"); detail::appendJsonStr(out, m.source);
            out.append(",\"run_id\":"); detail::appendJsonStr(out, m.run);
            out.append(",\"frame_id\":"); detail::appendJsonStr(out, m.frame);
            out.append(",\"shot_id\":"); detail::appendOptStr(out, m.shot);
            out.append(",\"hold_id\":"); detail::appendOptStr(out, m.hold);
            out.append(",\"cut_barrier\":"); detail::appendBool(out, m.cutBarrier);
            out.append(",\"roles\":{\"review\":"); detail::appendBool(out, m.roles.review);
            out.append(",\"registration\":"); detail::appendBool(out, m.roles.registration);
            out.append(",\"composite\":"); detail::appendBool(out, m.roles.composite);
            out.append(",\"barrier\":"); detail::appendBool(out, m.roles.barrier);
            out.append("},\"timestamp_ms\":");
            out.append(m.timestampMs.has_value() ? QByteArray::number(*m.timestampMs) : QByteArray("null"));
            out.append(",\"polygon\":[");
            for (qsizetype j = 0; j < m.polygon.size(); ++j) {
                if (j > 0) out.append(',');
                out.append('[').append(QByteArray::number(m.polygon[j].x()))
                   .append(',').append(QByteArray::number(m.polygon[j].y())).append(']');
            }
            out.append("]}");
        }
        out.append("],\"ledger\":[");
        for (qsizetype i = 0; i < history.size(); ++i) {
            if (i > 0) out.append(',');
            const auto &e = history[i];
            out.append("{\"member_id\":"); detail::appendJsonStr(out, e.id);
            out.append(",\"reason\":"); detail::appendJsonStr(out, e.reason);
            out.append(",\"restored\":"); detail::appendBool(out, e.restored);
            out.append('}');
        }
        out.append("],\"uncovered_strips\":{");
        bool first = true;
        for (auto it = gaps_.constBegin(); it != gaps_.constEnd(); ++it) {
            if (!first) out.append(',');
            first = false;
            detail::appendJsonStr(out, QString::number(it.key()));
            out.append(":[");
            for (qsizetype j = 0; j < it.value().size(); ++j) {
                if (j > 0) out.append(',');
                detail::appendJsonStr(out, it.value()[j]);
            }
            out.append(']');
        }
        out.append("}}");
        return out;
    }

    static Selection from_json_bytes(const QByteArray &bytes) {
        static const QSet<QString> kTopKeys{
            QStringLiteral("schema_version"), QStringLiteral("manifest_id"),
            QStringLiteral("members"), QStringLiteral("ledger"),
            QStringLiteral("uncovered_strips")};
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject())
            throw std::invalid_argument(("invalid selection JSON: " + err.errorString()).toStdString());
        const QJsonObject obj = doc.object();
        detail::requireExactKeys(obj, kTopKeys, "manifest");
        if (detail::reqStr(obj[u"schema_version"], "manifest.schema_version") !=
            QString::fromLatin1(kSchemaVersion)) {
            throw std::invalid_argument("unsupported schema_version");
        }
        if (!obj[u"members"].isArray() || !obj[u"ledger"].isArray() || !obj[u"uncovered_strips"].isObject())
            throw std::invalid_argument("manifest: expected arrays/object fields");
        QList<Member> members;
        for (const auto &item : obj[u"members"].toArray())
            members.append(detail::parseMember(item));
        QList<Exclusion> ledger;
        for (const auto &item : obj[u"ledger"].toArray())
            ledger.append(detail::parseExclusion(item));
        QMap<int, QStringList> strips;
        const QJsonObject stripObj = obj[u"uncovered_strips"].toObject();
        for (auto it = stripObj.constBegin(); it != stripObj.constEnd(); ++it) {
            if (!detail::isCanonicalIntKey(it.key()))
                throw std::invalid_argument("uncovered_strips: invalid integer key");
            bool ok = false;
            const int stripId = it.key().toInt(&ok);
            if (!ok || !it.value().isArray())
                throw std::invalid_argument("uncovered_strips: invalid strip entry");
            QStringList mids;
            for (const auto &midVal : it.value().toArray())
                mids.append(detail::reqStr(midVal, "uncovered_strips.member_id"));
            strips.insert(stripId, std::move(mids));
        }
        return Selection(std::move(members), std::move(ledger),
                         detail::reqStr(obj[u"manifest_id"], "manifest.manifest_id"),
                         std::move(strips));
    }

    void write_file(const QString &path) const {
        if (!QFileInfo(path).dir().mkpath(QStringLiteral(".")))
            throw std::runtime_error("cannot create manifest directory");
        QSaveFile file(path);
        const QByteArray payload = to_json_bytes();
        if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size() || !file.commit())
            throw std::runtime_error("cannot write selection manifest");
    }

    static Selection read_file(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            throw std::runtime_error("cannot open selection manifest");
        const QByteArray payload = file.readAll();
        if (file.error() != QFile::NoError)
            throw std::runtime_error("cannot read selection manifest");
        return from_json_bytes(payload);
    }
};

} // namespace selection
