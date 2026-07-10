#pragma once

#include "GantryController.h"

#include <QMainWindow>
#include <QString>
#include <memory>

class QLabel;
class QProgressBar;
class QPlainTextEdit;
class QPushButton;
class QTimer;

/**
 * @brief 主窗口：准备场景、启停仿真、监控扫描进度
 *
 * 操作流：加载场景 → 启动仿真并扫描 →（可选）再次扫描 / 中止 / 停止
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(GantryController::Config config, QWidget* parent = nullptr);
    ~MainWindow() override;

private slots:
    void onPrepare();  ///< 连接 ZMQ、加载场景、注入 Lua
    void onStart();    ///< 启动仿真（Lua 自动开扫）
    void onScan();     ///< 再请求一轮扫描
    void onAbort();    ///< 中止当前扫描
    void onStopSim();  ///< 停止仿真
    void onPoll();     ///< 定时刷新进度

private:
    void appendLog(const QString& line);
    void setBusy(bool busy);
    void updateStatusUi(const GantryController::Status& st);

    GantryController::Config config_;
    std::unique_ptr<GantryController> controller_;

    QLabel* statusLabel_{nullptr};
    QProgressBar* progressBar_{nullptr};
    QPlainTextEdit* logView_{nullptr};
    QPushButton* btnPrepare_{nullptr};
    QPushButton* btnStart_{nullptr};
    QPushButton* btnScan_{nullptr};
    QPushButton* btnAbort_{nullptr};
    QPushButton* btnStop_{nullptr};
    QTimer* pollTimer_{nullptr};
};
