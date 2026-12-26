#include "screens/studio/studio_glb.hpp"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QTemporaryDir>

namespace rp::dashboard::studio {
namespace {
QString publish(const QString& path, const QByteArray& data) {
  const QFileInfo target(path);
  if (target.exists() || target.isSymLink()) return "Choose a new file · existing files are preserved";
  QTemporaryFile output(target.absoluteDir().filePath(".studio-XXXXXX"));
  if (!output.open() || output.write(data) != data.size() || !output.flush())
    return output.errorString();
  output.close();
  // Same directory, no overwrite even if another writer won the name.
  if (!output.rename(target.absoluteFilePath())) return output.errorString();
  output.setAutoRemove(false);
  return {};
}

QString brief(Handoff task) {
  switch (task) {
    case Handoff::Sculpt:
      return "Sculpt the requested forms on a duplicate. Preserve UV seams, materials and the rest pose. "
             "Keep an editable copy before remeshing.";
    case Handoff::SplitProps:
      return "Separate the fused prop along its contact boundary. Rebuild occluded surface, close both "
             "shells and inspect the seam from both sides. Keep the prop as a named object with its pivot.";
    case Handoff::Rig:
      return "Keep the rest pose and skeleton hierarchy. Verify bone names, normalize deform weights and "
             "inspect bends. Export the armature, skinned mesh and any intended actions together.";
  }
  return {};
}

StudioGlb refused(const QString& reason) { return {{}, {}, {}, reason, {}}; }
}  // namespace

QString saveNewGlb(const QString& path, const StudioGlb& model) {
  if (!path.endsWith(".glb", Qt::CaseInsensitive)) return "Choose a .glb file";
  if (!model.ok() || model.mesh->truncated || model.hash != sha256(model.bytes))
    return "Incomplete or changed model";
  return publish(path, model.bytes);
}

Transfer sendToBlender(const QString& folder, const StudioGlb& model, Handoff purpose) {
  Transfer out;
  out.task = brief(purpose);
  if (!model.ok()) {
    out.error = model.error.isEmpty() ? "No model to send" : model.error;
    return out;
  }
  QTemporaryDir directory(QDir(folder).filePath("studio-" + model.hash.left(10) + "-XXXXXX"));
  if (!directory.isValid()) {
    out.error = directory.errorString();
    return out;
  }
  out.path = directory.filePath("sent.glb");
  out.digest = model.hash;
  out.error = saveNewGlb(out.path, model);
  if (!out.error.isEmpty()) return out;
  const auto instructions = QStringLiteral(
      "# Blender handoff\n\n%1\n\n"
      "1. Import `sent.glb` in a clean Blender file. Retain the original scale, origin, facing "
      "and floor. Save the editable project separately.\n"
      "2. Export `return.glb` beside this note with glTF 2.0, GLB, +Y up, embedded assets and "
      "triangle geometry. Leave compression off. Include UVs, normals and materials.\n"
      "3. In Edit 3D select Import return. Inspect the returned model before exporting a new copy. "
      "The return stays separate from the cast and the character card.\n\n"
      "Sent SHA-256 `%2`\n").arg(out.task, out.digest);
  out.error = publish(directory.filePath("README.md"), instructions.toUtf8());
  if (out.error.isEmpty()) directory.setAutoRemove(false);
  return out;
}

StudioGlb readReturn(const Transfer& sent, const QString& path) {
  if (sent.path.isEmpty() || !sent.error.isEmpty() || sent.digest.isEmpty())
    return refused("Create a Blender handoff first");
  const auto original = QFileInfo(sent.path);
  const auto returned = QFileInfo(path);
  if (!returned.isFile() || returned.isSymLink() || returned.fileName() != "return.glb" ||
      returned.canonicalPath() != original.canonicalPath())
    return refused("Choose return.glb in this handoff folder");
  QFile source(sent.path);
  if (original.isSymLink() || !source.open(QIODevice::ReadOnly) ||
      source.size() > 512 * 1024 * 1024 || sha256(source.readAll()) != sent.digest)
    return refused("The sent GLB changed or went missing · create a fresh handoff");
  return openGlb(path);
}
}  // namespace rp::dashboard::studio
