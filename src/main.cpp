/**
 * @file main.cpp
 * @brief 入口：GUI 控制台，或 --headless 无界面跑完一轮扫描
 *
 * 用法示例：
 *   ./3AxisGantryController
 *   ./3AxisGantryController --headless --root /path/to/3AxisGantry
 *   ./3AxisGantryController --host 127.0.0.1 --port 23000
 */

#include "GantryController.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>

#include <chrono>
#include <iostream>
#include <thread>

namespace
{
/** 默认工程根：可执行文件在 build/ 时取其父目录 */
std::string defaultProjectRoot()
{
    const QFileInfo exe(QCoreApplication::applicationFilePath());
    QDir dir = exe.absoluteDir();
    if (dir.dirName() == QLatin1String("build"))
        dir.cdUp();
    return dir.absolutePath().toStdString();
}

/** 由工程根拼出场景与 Lua 路径 */
GantryController::Config makeConfig(const QString& root, bool autoStart)
{
    GantryController::Config cfg;
    cfg.scenePath = (root + QStringLiteral("/3AxisGantry.ttt")).toStdString();
    cfg.luaPath = (root + QStringLiteral("/GantryMotion.lua")).toStdString();
    cfg.autoStartScan = autoStart;
    return cfg;
}
} // namespace

/** 无 GUI：准备 → 启动 → 轮询至完成/超时 → 停止 */
int runHeadless(GantryController::Config cfg)
{
    try {
        GantryController controller(cfg);
        controller.setLogCallback([](const std::string& m) {
            std::cout << "[log] " << m << std::endl;
        });

        controller.prepare();
        controller.startSimulation();

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(8);
        std::string last;
        while (std::chrono::steady_clock::now() < deadline) {
            auto st = controller.pollStatus();
            if (st.message != last) {
                last = st.message;
                std::cout << "[status] " << st.progress << "%  " << st.message << std::endl;
            }
            if (st.message.find("scan completed") != std::string::npos)
                break;
            if (st.message.find("aborted") != std::string::npos)
                break;
            if (st.message.rfind("error:", 0) == 0)
                break;
            if (!st.simulationRunning && st.progress > 0)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }

        controller.stopSimulation();
        std::cout << "Headless run finished." << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Headless run failed: " << e.what() << std::endl;
        return 1;
    }
}

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("3AxisGantryController"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Qt6 + ZeroMQ Remote API 三轴龙门控制器"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption headlessOpt({QStringLiteral("headless"), QStringLiteral("c")},
                                   QStringLiteral("无界面运行（CLI 监控进度）"));
    QCommandLineOption rootOpt(QStringLiteral("root"),
                               QStringLiteral("工程根目录（含 .ttt / .lua）"),
                               QStringLiteral("path"));
    QCommandLineOption hostOpt(QStringLiteral("host"), QStringLiteral("ZMQ 主机"),
                               QStringLiteral("host"), QStringLiteral("127.0.0.1"));
    QCommandLineOption portOpt(QStringLiteral("port"), QStringLiteral("ZMQ RPC 端口"),
                               QStringLiteral("port"), QStringLiteral("23000"));
    parser.addOption(headlessOpt);
    parser.addOption(rootOpt);
    parser.addOption(hostOpt);
    parser.addOption(portOpt);
    parser.process(app);

    const QString root = parser.isSet(rootOpt) ? parser.value(rootOpt)
                                               : QString::fromStdString(defaultProjectRoot());

    auto cfg = makeConfig(root, true);
    cfg.host = parser.value(hostOpt).toStdString();
    cfg.rpcPort = parser.value(portOpt).toInt();

    if (!QFileInfo::exists(QString::fromStdString(cfg.scenePath))) {
        std::cerr << "Scene not found: " << cfg.scenePath << std::endl;
        return 2;
    }
    if (!QFileInfo::exists(QString::fromStdString(cfg.luaPath))) {
        std::cerr << "Lua not found: " << cfg.luaPath << std::endl;
        return 2;
    }

    if (parser.isSet(headlessOpt))
        return runHeadless(cfg);

    MainWindow w(cfg);
    w.show();
    return app.exec();
}
