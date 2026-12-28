#include "core/programs.hpp"

#include "core/locate.hpp"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>

namespace forgestudio {
namespace {

// Headless EEVEE needs a graphics display, so renders use Cycles on the processor.
const char* const kRender = R"(
import bpy, sys
output, frame = sys.argv[sys.argv.index('--') + 1:]
scene = bpy.context.scene
if scene.camera is None:
    raise SystemExit('The scene has no camera. Add one (and a light) with a script first.')
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = 32
scene.cycles.use_denoising = False  # distribution builds have no denoiser
scene.render.image_settings.file_format = 'PNG'
scene.render.filepath = output
scene.frame_set(int(frame))
bpy.ops.render.render(write_still=True)
)";

const char* const kExport = R"(
import bpy, sys
output, kind = sys.argv[sys.argv.index('--') + 1:]
def run(new, old):
    module, name = new
    if name in dir(getattr(bpy.ops, module)):  # hasattr is true for any name
        getattr(getattr(bpy.ops, module), name)(filepath=output)
    else:
        getattr(getattr(bpy.ops, old[0]), old[1])(filepath=output)
if kind == 'glb':
    bpy.ops.export_scene.gltf(filepath=output, export_format='GLB')
elif kind == 'fbx':
    bpy.ops.export_scene.fbx(filepath=output)
elif kind == 'obj':
    run(('wm', 'obj_export'), ('export_scene', 'obj'))
else:
    run(('wm', 'stl_export'), ('export_mesh', 'stl'))
)";

QString find(const char* name) {
    const QStringList found = findAllPrograms(QString::fromLatin1(name));
    return found.isEmpty() ? QString() : found.first();
}

QJsonObject function(const char* name, const QString& description, const QJsonObject& properties,
                     const QJsonArray& required) {
    return {{"type", "function"},
            {"function",
             QJsonObject{{"name", name},
                         {"description", description},
                         {"parameters", QJsonObject{{"type", "object"},
                                                    {"properties", properties},
                                                    {"required", required}}}}}};
}

QJsonObject choice(const QStringList& values) {
    return {{"type", "string"}, {"enum", QJsonArray::fromStringList(values)}};
}

QJsonObject text(const char* description) {
    return {{"type", "string"}, {"description", description}};
}

QStringList systems(const Programs& p) {
    QStringList out;
    if (!p.cmake.isEmpty()) out << "cmake";
    if (!p.make.isEmpty()) out << "make";
    if (!p.dotnet.isEmpty()) out << "dotnet";
    if (!p.npm.isEmpty()) out << "npm";
    if (!p.python.isEmpty()) out << "python";
    return out;
}

// A file named by the model: inside the workspace, never mistaken for an option.
bool inside(const Workspace& workspace, const QString& path, const QString& suffix, bool mustExist,
            QString* absolute, QString* error) {
    if (path.isEmpty() || path.startsWith('-') || path.contains('\n')) {
        *error = QStringLiteral("A file name is missing or not allowed");
        return false;
    }
    if (!suffix.isEmpty() && !path.endsWith(suffix, Qt::CaseInsensitive)) {
        *error = QStringLiteral("%1 must end in %2").arg(path, suffix);
        return false;
    }
    return workspace.checkPath(path, mustExist, absolute, error);
}

bool script(const Workspace& workspace, const QString& path, QString* absolute, QString* content,
            QString* error) {
    return inside(workspace, path, ".py", true, absolute, error) &&
           workspace.read(path, content, error);
}

bool missing(const QString& program, const char* name, QString* error) {
    if (program.isEmpty()) {
        *error = QStringLiteral("%1 is not installed on this computer").arg(QLatin1String(name));
        return true;
    }
    return false;
}

QString indented(const QString& text) { return "  " + QString(text).replace('\n', "\n  "); }

bool planBuild(const Workspace& workspace, const ToolCall& call, const Programs& p,
               Command* command, QString* error) {
    const QString system = call.arguments["system"].toString();
    const QString action = call.arguments["action"].toString();
    const QString key = system + ' ' + action;
    const int jobs = std::clamp(QThread::idealThreadCount() / 2, 1, 8);
    QString script_;
    if (system == "cmake") {
        if (missing(p.cmake, "cmake", error)) return false;
        command->program = action == "test" ? p.ctest : p.cmake;
        if (action == "configure") command->arguments = {"-S", ".", "-B", "build"};
        if (action == "build") {
            command->arguments = {"--build", "build", "--parallel", QString::number(jobs)};
        }
        if (action == "test") {
            command->arguments = {"--test-dir", "build", "--output-on-failure"};
        }
#ifdef Q_OS_WIN
        // Visual Studio builds hold several configurations; name one.
        if (action == "build") command->arguments << "--config" << "Release";
        if (action == "test") command->arguments << "-C" << "Release";
#endif
    } else if (system == "make") {
        if (missing(p.make, "make", error)) return false;
        command->program = p.make;
        if (action == "build") command->arguments = {"-j", QString::number(jobs)};
        if (action == "test") command->arguments = {"test"};
    } else if (system == "dotnet") {
        if (missing(p.dotnet, "dotnet", error)) return false;
        command->program = p.dotnet;
        if (action == "build" || action == "test" || action == "run") command->arguments = {action};
    } else if (system == "npm") {
        if (missing(p.npm, "npm", error)) return false;
        command->program = p.npm;
        if (action == "install" || action == "test") command->arguments = {action};
        if (action == "build") command->arguments = {"run", "build"};
    } else if (system == "python") {
        if (missing(p.python, "python3", error)) return false;
        command->program = p.python;
        if (action == "build") command->arguments = {"-m", "compileall", "-q", "."};
        if (action == "test") {
            command->arguments = p.pytest ? QStringList{"-m", "pytest", "-q"}
                                          : QStringList{"-m", "unittest", "discover", "-v"};
        }
        if (action == "run") {
            QString absolute;
            if (!script(workspace, call.arguments["file"].toString(), &absolute, &script_, error)) {
                return false;
            }
            command->arguments = {absolute};
        }
    } else {
        *error = QStringLiteral("Unknown build system. Available: %1").arg(systems(p).join(", "));
        return false;
    }
    if (command->arguments.isEmpty()) {
        *error = QStringLiteral("\"%1\" is not an action for %2").arg(action, system);
        return false;
    }
    command->title = QStringLiteral("The model wants to run: %1").arg(key);
    if (!script_.isEmpty()) {
        command->details = QStringLiteral("Script:\n") + indented(script_);
    } else {
        command->details = QStringLiteral(
            "This runs code from your project, including anything the build files contain.");
    }
    return true;
}

bool planBlender(const Workspace& workspace, const ToolCall& call, const Programs& p,
                 Command* command, QString* error) {
    if (missing(p.blender, "blender", error)) return false;
    command->program = p.blender;
    const QString action = call.arguments["action"].toString();
    const QString file = call.arguments["file"].toString();
    QString blend;
    if (!file.isEmpty() && !inside(workspace, file, ".blend", true, &blend, error)) {
        return false;
    }
    // --disable-autoexec must come before the file: scripts saved inside it do not run.
    command->arguments = {"--background", "--factory-startup", "--disable-autoexec"};
    if (!blend.isEmpty()) {
        command->arguments << blend;
    }
    command->arguments << "--python-exit-code" << "1";
    if (action == "run_script") {
        const QString name = call.arguments["script"].toString();
        QString absolute;
        QString content;
        if (!script(workspace, name, &absolute, &content, error)) {
            return false;
        }
        command->arguments << "--python" << absolute;
        command->title = QStringLiteral("The model wants to run the Blender script %1").arg(name);
        command->details = QStringLiteral("Script:\n") + indented(content);
        return true;
    }
    if (action != "render" && action != "export") {
        *error = QStringLiteral("The action must be run_script, render or export");
        return false;
    }
    if (blend.isEmpty()) {
        *error = QStringLiteral("%1 needs a .blend \"file\"").arg(action);
        return false;
    }
    const QString output = call.arguments["output"].toString();
    const QString format = call.arguments["format"].toString("glb").toLower();
    if (action == "export" && !QStringList{"glb", "fbx", "obj", "stl"}.contains(format)) {
        *error = QStringLiteral("The format must be glb, fbx, obj or stl");
        return false;
    }
    QString absolute;
    if (!inside(workspace, output, action == "render" ? ".png" : "." + format, false, &absolute,
                error)) {
        return false;
    }
    const QString extra = action == "render"
                              ? QString::number(std::max(0, call.arguments["frame"].toInt(1)))
                              : format;
    command->arguments << "--python-expr" << QLatin1String(action == "render" ? kRender : kExport)
                       << "--" << absolute << extra;
    command->output = output;
    command->source = file;
    command->title = QStringLiteral("The model wants to %1 %2 to %3").arg(action, file, output);
    command->details = QStringLiteral("Blender runs in the background and records the result in "
                                      "assets.json.");
    return true;
}

bool planVsCode(const Workspace&, const ToolCall& call, const Programs& p,
                Command* command, QString* error) {
    if (missing(p.code, "VS Code", error)) return false;
    command->program = p.code;
    command->sandbox = false;  // it has to talk to the running editor
    command->session = true;
    const QString action = call.arguments["action"].toString();
    const QString extension = call.arguments["extension"].toString();
    if (action != "install_extension" || !allowedExtensions().contains(extension)) {
        *error = QStringLiteral("Only these extensions may be installed: %1")
                     .arg(allowedExtensions().join(", "));
        return false;
    }
    command->arguments = {"--install-extension", extension};
    command->title =
        QStringLiteral("The model wants to install the VS Code extension %1").arg(extension);
    return true;
}

}  // namespace

QString findProgram(const QString& command, const QString& chosen) {
    if (chosen.isEmpty()) {
        return find(command.toLatin1().constData());
    }
    const QString path =
        chosen.startsWith("~/") ? QDir::homePath() + chosen.mid(1) : chosen;
    const QFileInfo info(path);
    return info.isAbsolute() && info.isFile() && info.isExecutable() ? path : QString();
}

Command blenderCheck(const QString& blender, const QString& folder) {
    Command command;
    command.program = blender;
    command.folder = folder;
    command.sandbox = !isPackagedApp(blender);
    command.session = !command.sandbox;
    command.arguments = {
        "--background", "--factory-startup", "--disable-autoexec", "--python-exit-code", "1",
        "--python-expr",
        "import bpy, os\n"
        "bpy.ops.mesh.primitive_cube_add()\n"
        "bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath('check.blend'))\n"
        "print('Blender', bpy.app.version_string, 'created a cube')"};
    return command;
}

Programs detectPrograms(const QString& blender, const QString& code) {
    Programs p;
    p.cmake = find("cmake");
    p.ctest = find("ctest");
    p.make = find("make");
    p.dotnet = find("dotnet");
    p.npm = find("npm");
    p.python = find("python3");
    p.blender = findProgram(QStringLiteral("blender"), blender);
    p.code = findProgram(QStringLiteral("code"), code);
    const QString bwrap = find("bwrap");
    p.bwrap = CommandRunner::sandboxWorks(bwrap) ? bwrap : QString();
    if (!p.python.isEmpty()) {
        QProcess probe;
        probe.start(p.python, {"-c", "import pytest"});
        p.pytest = probe.waitForFinished(5000) && probe.exitCode() == 0;
    }
    return p;
}

QStringList allowedExtensions() {
    return {"ms-python.python",          "ms-vscode.cpptools",
            "ms-vscode.cmake-tools",     "ms-dotnettools.csharp",
            "dbaeumer.vscode-eslint",    "esbenp.prettier-vscode",
            "rust-lang.rust-analyzer"};
}

QJsonArray programSchemas(const Programs& p) {
    QJsonArray schemas;
    if (!systems(p).isEmpty()) {
        schemas.append(function(
            "run_build",
            "Configure, build, test or run the project. The user must approve. cmake: configure "
            "once before build. python run needs \"file\".",
            {{"system", choice(systems(p))},
             {"action", choice({"configure", "build", "test", "run", "install"})},
             {"file", text("Python file to run")}},
            {"system", "action"}));
    }
    if (!p.blender.isEmpty()) {
        schemas.append(function(
            "blender",
            "Run Blender in the background; the user must approve. run_script runs a Python "
            "script you have written (give \"file\" to open a .blend first; scripts save with "
            "bpy.ops.wm.save_as_mainfile). render writes a PNG and needs a camera and a light. "
            "export writes a 3D model.",
            {{"action", choice({"run_script", "render", "export"})},
             {"file", text(".blend file")},
             {"script", text(".py file, for run_script")},
             {"output", text("File to create")},
             {"format", choice({"glb", "fbx", "obj", "stl"})},
             {"frame", QJsonObject{{"type", "integer"}}}},
            {"action"}));
    }
    if (!p.code.isEmpty()) {
        schemas.append(function(
            "vscode", "Install an allowed VS Code extension. Edit files with the file tools.",
            {{"action", choice({"install_extension"})},
             {"extension", choice(allowedExtensions())}},
            {"action", "extension"}));
    }
    return schemas;
}

bool planCommand(const Workspace& workspace, const ToolCall& call, const Programs& programs,
                 Command* command, QString* error) {
    *command = {};
    command->folder = workspace.root();
    const bool ok = call.name == "run_build" ? planBuild(workspace, call, programs, command, error)
                    : call.name == "blender"
                        ? planBlender(workspace, call, programs, command, error)
                        : planVsCode(workspace, call, programs, command, error);
    if (!ok) {
        return false;
    }
    // Snap and Flatpak apps cannot start inside another sandbox, and need the desktop session.
    if (isPackagedApp(command->program)) {
        command->sandbox = false;
        command->session = true;
    }
    QStringList shown{command->program};
    for (const QString& argument : command->arguments) {
        shown << (argument.contains('\n') ? QStringLiteral("<built-in script>") : argument);
    }
    command->details =
        (command->sandbox && !programs.bwrap.isEmpty()
             ? QStringLiteral("Sandboxed: it can write only in your project folder and package "
                              "caches. It can still read your other files and use the network.")
             : QStringLiteral("NOT SANDBOXED: it can do anything your user account can.")) +
        QStringLiteral("\n\nCommand:\n  %1\n\n").arg(shown.join(' ')) + command->details;
    return true;
}

void recordAsset(Workspace& workspace, const Command& command) {
    QString content;
    QString error;
    bool exists = false;
    if (command.output.isEmpty() ||
        !workspace.current("assets.json", &content, &exists, &error)) {
        return;
    }
    const auto document = QJsonDocument::fromJson(content.toUtf8());
    if (exists && !document.isArray()) {
        return;  // the user's own file
    }
    QJsonArray assets = document.array();
    assets.append(QJsonObject{
        {"file", command.output},
        {"source", command.source},
        {"created", QDateTime::currentDateTime().toString(Qt::ISODate)}});
    workspace.write("assets.json", QString::fromUtf8(QJsonDocument(assets).toJson()), &error);
}

}  // namespace forgestudio
