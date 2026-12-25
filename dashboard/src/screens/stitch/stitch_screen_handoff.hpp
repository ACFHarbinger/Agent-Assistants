#pragma once

// Header-only manifest & ordered-member preview helpers for StitchWidget (#597).
// Keeps stitch_screen_actions.cpp compact without touching src/screens/CMakeLists.txt.

#include "core/selection_manifest.hpp"
#include "stitch_model.hpp"

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard::stitch::handoff {

inline QString format_member_banner(const StitchFormState& state, bool append_mode) {
    if (state.inputs.empty()) return {};
    QStringList parts;
    for (size_t i = 0; i < state.inputs.size(); ++i) {
        const auto& m = state.inputs[i];
        const QString base = QFileInfo(QString::fromStdString(m.path)).fileName();
        QStringList tags;
        if (!m.shot_id.empty()) tags << "shot=" + QString::fromStdString(m.shot_id);
        if (m.role_registration) tags << "reg";
        if (m.role_composite) tags << "comp";
        parts << QString("%1.%2%3")
                     .arg(i + 1)
                     .arg(base, tags.isEmpty() ? QString() : QString(" [%1]").arg(tags.join(",")));
    }
    const QString action = append_mode ? QStringLiteral("Append") : QStringLiteral("Replace");
    return QStringLiteral("%1 · %2 member(s) (%3): %4")
        .arg(QString::fromStdString(to_string(state.mode)),
             QString::number(state.inputs.size()),
             action,
             parts.join(QStringLiteral(" → ")));
}

inline QString format_input_row(size_t index, const StitchInputItem& item) {
    QString label = QString("%1. %2").arg(index + 1).arg(QString::fromStdString(item.path));
    QStringList badges;
    if (!item.shot_id.empty()) badges << "shot=" + QString::fromStdString(item.shot_id);
    if (item.role_registration) badges << "reg";
    if (item.role_composite) badges << "comp";
    if (!badges.isEmpty() && (!item.shot_id.empty() || !item.member_id.empty())) {
        label += " [" + badges.join(", ") + "]";
    }
    return label;
}

inline bool parse_manifest_items(const QByteArray& bytes,
                                 const std::string& base_dir,
                                 std::vector<StitchInputItem>& out_items,
                                 std::string& out_manifest_id,
                                 std::string& out_error) {
    try {
        const selection::Selection sel = selection::Selection::from_json_bytes(bytes);
        const QDir root(QString::fromStdString(base_dir));
        out_items.clear();
        for (const auto& m : sel.members()) {
            if (sel.excluded(m.id)) continue;
            const QString resolved = (!base_dir.empty() && !QDir::isAbsolutePath(m.path))
                                         ? root.filePath(m.path)
                                         : m.path;
            StitchInputItem item;
            item.path = resolved.toStdString();
            if (m.timestampMs.has_value()) item.t_ms = *m.timestampMs;
            item.shot_id = m.shot.value_or(QString()).toStdString();
            item.hold_id = m.hold.value_or(QString()).toStdString();
            item.cut_barrier = m.cutBarrier;
            item.member_id = m.id.toStdString();
            item.role_registration = m.roles.registration;
            item.role_composite = m.roles.composite;
            out_items.push_back(std::move(item));
        }
        out_manifest_id = sel.manifest_id().toStdString();
        return true;
    } catch (const std::exception& ex) {
        out_error = ex.what();
        return false;
    }
}

inline bool parse_nav_append_mode(const rp::dashboard::NavigationRequest& req,
                                  std::optional<StitchMode>& stitch_mode) {
    bool append_mode = false;
    if (auto it = req.params.find("mode"); it != req.params.end() && !it->second.empty()) {
        const QString low = QString::fromStdString(it->second).trimmed().toLower();
        if (low == "append") append_mode = true;
        else if (low == "replace") append_mode = false;
        else stitch_mode = parse_stitch_mode(it->second);
    }
    if (auto it = req.params.find("input_mode"); it != req.params.end()) {
        const QString low = QString::fromStdString(it->second).trimmed().toLower();
        if (low == "append") append_mode = true;
        else if (low == "replace") append_mode = false;
    }
    if (auto it = req.params.find("append"); it != req.params.end()) {
        const QString low = QString::fromStdString(it->second).trimmed().toLower();
        append_mode = (low == "1" || low == "true" || low == "yes");
    }
    return append_mode;
}

}  // namespace rp::dashboard::stitch::handoff
