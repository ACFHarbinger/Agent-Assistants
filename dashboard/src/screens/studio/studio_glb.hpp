#pragma once

#include <QByteArray>
#include <QString>
#include <memory>

#include "screens/figure_lab/view3d/proportion_edit.hpp"

namespace rp::dashboard::studio {

struct StudioGlb {
  QByteArray bytes;
  QString hash;
  std::shared_ptr<const figure_lab::FigureMesh> mesh;
  QString error;
  QString readOnly;  // can still be handed off intact
  bool ok() const { return mesh && error.isEmpty(); }
};

enum class Handoff { Sculpt, SplitProps, Rig };
struct Transfer {
  QString path;
  QString digest;
  QString task;
  QString error;
};

QString sha256(const QByteArray& data);
StudioGlb readGlb(const QByteArray& data);
StudioGlb openGlb(const QString& path);
// Unchanged assets retain every byte. Static edits retain the scene graph,
// material bindings, UVs and indices, and are checked by reading the result.
StudioGlb bakeGlb(const StudioGlb& original, const figure_lab::ProportionEdit& edit);
QString saveNewGlb(const QString& path, const StudioGlb& model);
Transfer sendToBlender(const QString& folder, const StudioGlb& model, Handoff purpose);
StudioGlb readReturn(const Transfer& sent, const QString& path);

}  // namespace rp::dashboard::studio
