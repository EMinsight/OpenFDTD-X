// ExternalTool.cpp — 手元に入っている外部ツールを探して、起動する
#include "ExternalTool.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace ofd {
namespace exttool {

namespace {

QString descend(const QString &dir, const QStringList &steps, int at)
{
    if (at == steps.size()) return dir;
    const QString &step = steps.at(at);
    if (!step.contains(QLatin1Char('*')) && !step.contains(QLatin1Char('?'))) {
        const QString next = QDir(dir).filePath(step);
        return QFileInfo::exists(next) ? descend(next, steps, at + 1) : QString();
    }
    const QStringList names = QDir(dir).entryList({ step }, QDir::AllEntries | QDir::NoDotAndDotDot,
                                                  QDir::Name | QDir::Reversed);
    for (const QString &name : names) {
        const QString hit = descend(QDir(dir).filePath(name), steps, at + 1);
        if (!hit.isEmpty()) return hit;
    }
    return QString();
}

#ifdef Q_OS_WIN
void addEnv(QStringList *out, const char *name, const QString &sub = QString())
{
    const QString v = qEnvironmentVariable(name);
    if (!v.isEmpty()) *out << QDir::fromNativeSeparators(v) + sub;
}
#endif

} // namespace

QStringList appRoots()
{
    QStringList out;
#if defined(Q_OS_WIN)
    addEnv(&out, "ProgramFiles");
    addEnv(&out, "ProgramFiles(x86)");
    addEnv(&out, "LOCALAPPDATA", QStringLiteral("/Programs"));
#elif defined(Q_OS_MACOS)
    out << QStringLiteral("/Applications") << QDir::homePath() + QStringLiteral("/Applications");
#else
    out << QStringLiteral("/opt") << QDir::homePath();
#endif
    return out;
}

QStringList vstRoots()
{
    QStringList out;
#if defined(Q_OS_WIN)
    addEnv(&out, "CommonProgramFiles", QStringLiteral("/VST3"));
    addEnv(&out, "CommonProgramFiles", QStringLiteral("/VST2"));
    addEnv(&out, "ProgramFiles", QStringLiteral("/VstPlugins"));
    addEnv(&out, "ProgramFiles", QStringLiteral("/Steinberg/VstPlugins"));
#elif defined(Q_OS_MACOS)
    for (const QString &home : { QString(), QDir::homePath() })
        out << home + QStringLiteral("/Library/Audio/Plug-Ins/VST3") << home + QStringLiteral("/Library/Audio/Plug-Ins/VST");
#else
    out << QDir::homePath() + QStringLiteral("/.vst3") << QDir::homePath() + QStringLiteral("/.vst");
    for (const char *base : { "/usr/lib", "/usr/local/lib" })
        out << QLatin1String(base) + QStringLiteral("/vst3") << QLatin1String(base) + QStringLiteral("/vst");
#endif
    return out;
}

QString findUnder(const QStringList &roots, const QStringList &patterns)
{
    for (const QString &pattern : patterns)
        for (const QString &root : roots) {
            if (root.isEmpty() || !QFileInfo(root).isDir()) continue;
            const QString hit = descend(root, pattern.split(QLatin1Char('/')), 0);
            if (!hit.isEmpty()) return QDir::cleanPath(hit);
        }
    return QString();
}

QString find(const QStringList &names, const QStringList &patterns)
{
    for (const QString &name : names) {
        const QString hit = QStandardPaths::findExecutable(name);
        if (!hit.isEmpty()) return hit;
    }
    return findUnder(appRoots(), patterns);
}

bool launch(const QString &program, const QStringList &args)
{
    if (program.isEmpty() || !QFileInfo::exists(program)) return false;
    if (program.endsWith(QLatin1String(".app"), Qt::CaseInsensitive)) {
        QStringList a{ QStringLiteral("-a"), program };
        if (!args.isEmpty()) a << QStringLiteral("--args") << args;
        return QProcess::startDetached(QStringLiteral("open"), a);
    }
    return QProcess::startDetached(program, args);
}

QString python()
{
    for (const char *name : { "python3", "python" }) {
        const QString hit = QStandardPaths::findExecutable(QLatin1String(name));
        if (!hit.isEmpty()) return hit;
    }
    return QString();
}

QStringList blenderOpenObj(const QString &objPath)
{
    // パスは台本に埋めず引数で渡す。3.2 までは読み込みの命令が違う
    return { QStringLiteral("--python-expr"),
             QStringLiteral("import bpy,sys\n"
                            "path=sys.argv[-1]\n"
                            "bpy.ops.wm.read_homefile(use_empty=True)\n"
                            "if 'obj_import' in dir(bpy.ops.wm):\n"
                            "    bpy.ops.wm.obj_import(filepath=path,forward_axis='Y',up_axis='Z')\n"
                            "else:\n"
                            "    bpy.ops.import_scene.obj(filepath=path,axis_forward='Y',axis_up='Z')\n"),
             QStringLiteral("--"), objPath };
}

} // namespace exttool
} // namespace ofd
