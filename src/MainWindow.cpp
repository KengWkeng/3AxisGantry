#include "MainWindow.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(GantryController::Config config, QWidget* parent)
    : QMainWindow(parent)
    , config_(std::move(config))
{
    setWindowTitle(QStringLiteral("3Axis Gantry — ZMQ Remote API (Qt6)"));
    resize(720, 520);

    auto* central = new QWidget(this);
    setCentralWidget(central);
    auto* root = new QVBoxLayout(central);

    // —— 标题 / 状态 / 进度 ——
    auto* title = new QLabel(
        QStringLiteral("CoppeliaSim 三轴龙门 | XY 4×4 网格扫描 + 每点 Z 满行程"), central);
    title->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600;"));
    root->addWidget(title);

    statusLabel_ = new QLabel(QStringLiteral("状态: 未连接"), central);
    root->addWidget(statusLabel_);

    progressBar_ = new QProgressBar(central);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);
    root->addWidget(progressBar_);

    // —— 操作按钮 ——
    auto* row = new QHBoxLayout();
    btnPrepare_ = new QPushButton(QStringLiteral("1. 加载场景/注入脚本"), central);
    btnStart_ = new QPushButton(QStringLiteral("2. 启动仿真并扫描"), central);
    btnScan_ = new QPushButton(QStringLiteral("再次扫描"), central);
    btnAbort_ = new QPushButton(QStringLiteral("中止扫描"), central);
    btnStop_ = new QPushButton(QStringLiteral("停止仿真"), central);
    for (auto* b : {btnPrepare_, btnStart_, btnScan_, btnAbort_, btnStop_})
        row->addWidget(b);
    root->addLayout(row);

    btnStart_->setEnabled(false);
    btnScan_->setEnabled(false);
    btnAbort_->setEnabled(false);
    btnStop_->setEnabled(false);

    // —— 日志区 ——
    logView_ = new QPlainTextEdit(central);
    logView_->setReadOnly(true);
    logView_->setMaximumBlockCount(2000);
    root->addWidget(logView_, 1);

    // 200ms 轮询一次 gantry_* 信号
    pollTimer_ = new QTimer(this);
    pollTimer_->setInterval(200);
    connect(pollTimer_, &QTimer::timeout, this, &MainWindow::onPoll);

    connect(btnPrepare_, &QPushButton::clicked, this, &MainWindow::onPrepare);
    connect(btnStart_, &QPushButton::clicked, this, &MainWindow::onStart);
    connect(btnScan_, &QPushButton::clicked, this, &MainWindow::onScan);
    connect(btnAbort_, &QPushButton::clicked, this, &MainWindow::onAbort);
    connect(btnStop_, &QPushButton::clicked, this, &MainWindow::onStopSim);

    appendLog(QStringLiteral("请先启动 CoppeliaSim（ZMQ remote API 插件默认开启）。"));
    appendLog(QStringLiteral("场景: %1").arg(QString::fromStdString(config_.scenePath)));
    appendLog(QStringLiteral("脚本: %1").arg(QString::fromStdString(config_.luaPath)));
}

MainWindow::~MainWindow()
{
    pollTimer_->stop();
    if (controller_) {
        try {
            controller_->stopSimulation();
        } catch (...) {
        }
    }
}

void MainWindow::appendLog(const QString& line)
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss"));
    logView_->appendPlainText(QStringLiteral("[%1] %2").arg(ts, line));
}

void MainWindow::setBusy(bool busy)
{
    btnPrepare_->setEnabled(!busy);
}

void MainWindow::updateStatusUi(const GantryController::Status& st)
{
    progressBar_->setValue(st.progress);
    statusLabel_->setText(
        QStringLiteral("状态: %1 | 进度: %2% | 仿真: %3")
            .arg(QString::fromStdString(st.message))
            .arg(st.progress)
            .arg(st.simulationRunning ? QStringLiteral("运行中") : QStringLiteral("已停止")));
}

void MainWindow::onPrepare()
{
    try {
        setBusy(true);
        controller_ = std::make_unique<GantryController>(config_);
        controller_->setLogCallback([this](const std::string& m) {
            appendLog(QString::fromStdString(m));
        });
        controller_->prepare();

        btnStart_->setEnabled(true);
        btnStop_->setEnabled(true);
        btnScan_->setEnabled(false);
        btnAbort_->setEnabled(false);
        statusLabel_->setText(QStringLiteral("状态: 场景已就绪，可启动仿真"));
        appendLog(QStringLiteral("准备完成。"));
    } catch (const std::exception& e) {
        controller_.reset();
        QMessageBox::critical(this, QStringLiteral("准备失败"), QString::fromUtf8(e.what()));
        appendLog(QStringLiteral("错误: %1").arg(QString::fromUtf8(e.what())));
    }
    setBusy(false);
}

void MainWindow::onStart()
{
    if (!controller_)
        return;
    try {
        controller_->startSimulation();
        btnStart_->setEnabled(false);
        btnScan_->setEnabled(true);
        btnAbort_->setEnabled(true);
        pollTimer_->start();
        appendLog(QStringLiteral("仿真已启动，Lua 自动执行 4×4 网格扫描。"));
    } catch (const std::exception& e) {
        QMessageBox::critical(this, QStringLiteral("启动失败"), QString::fromUtf8(e.what()));
        appendLog(QStringLiteral("错误: %1").arg(QString::fromUtf8(e.what())));
    }
}

void MainWindow::onScan()
{
    if (!controller_)
        return;
    try {
        controller_->requestScan();
        appendLog(QStringLiteral("已请求新一轮扫描。"));
    } catch (const std::exception& e) {
        appendLog(QStringLiteral("错误: %1").arg(QString::fromUtf8(e.what())));
    }
}

void MainWindow::onAbort()
{
    if (!controller_)
        return;
    try {
        controller_->requestStop();
        appendLog(QStringLiteral("已请求中止扫描。"));
    } catch (const std::exception& e) {
        appendLog(QStringLiteral("错误: %1").arg(QString::fromUtf8(e.what())));
    }
}

void MainWindow::onStopSim()
{
    if (!controller_)
        return;
    try {
        pollTimer_->stop();
        controller_->stopSimulation();
        btnStart_->setEnabled(true);
        btnScan_->setEnabled(false);
        btnAbort_->setEnabled(false);
        appendLog(QStringLiteral("仿真已停止。"));
        updateStatusUi(controller_->pollStatus());
    } catch (const std::exception& e) {
        appendLog(QStringLiteral("错误: %1").arg(QString::fromUtf8(e.what())));
    }
}

void MainWindow::onPoll()
{
    if (!controller_)
        return;
    try {
        const auto st = controller_->pollStatus();
        updateStatusUi(st);

        // 状态文案变化时写一条日志，避免刷屏
        static QString lastMsg;
        const QString msg = QString::fromStdString(st.message);
        if (msg != lastMsg) {
            lastMsg = msg;
            appendLog(QStringLiteral("status → %1 (%2%)").arg(msg).arg(st.progress));
        }

        if (!st.simulationRunning) {
            pollTimer_->stop();
            btnStart_->setEnabled(true);
            btnScan_->setEnabled(false);
            btnAbort_->setEnabled(false);
        }
    } catch (const std::exception& e) {
        appendLog(QStringLiteral("轮询错误: %1").arg(QString::fromUtf8(e.what())));
        pollTimer_->stop();
    }
}
