#pragma once

#include "RemoteAPIClient.h"

#include <functional>
#include <string>

/**
 * @brief 三轴龙门 ZMQ Remote API 控制器
 *
 * 职责：
 *   1. 连接 CoppeliaSim，加载 3AxisGantry.ttt
 *   2. 将 GantryMotion.lua 注入到 Gantry_Base 仿真脚本
 *   3. 配置运动链约束（static + kinematic），启停仿真
 *   4. 通过 gantry_* 信号与 Lua 协作（开扫 / 中止 / 进度）
 */
class GantryController
{
public:
    using LogFn = std::function<void(const std::string&)>;

    /** 路径与连接参数 */
    struct Config
    {
        std::string scenePath;          ///< .ttt 场景路径
        std::string luaPath;            ///< GantryMotion.lua 路径
        std::string host{"127.0.0.1"};  ///< ZMQ 主机
        int rpcPort{23000};             ///< ZMQ RPC 端口
        bool autoStartScan{true};       ///< 启动仿真后由 Lua 自动开扫
    };

    /** 轮询得到的运行状态 */
    struct Status
    {
        int progress{0};                ///< 0–100
        std::string message;            ///< gantry_status 文本
        bool simulationRunning{false};
    };

    explicit GantryController(const Config& config);
    ~GantryController();

    void setLogCallback(LogFn fn) { logFn_ = std::move(fn); }

    /** 连接 → 加载场景 → 注入 Lua → 配置关节 */
    void prepare();

    /** 异步启动仿真（非步进，供 Lua wait / moveToConfig 使用） */
    void startSimulation();

    /** 请求新一轮扫描（gantry_cmd = 1） */
    void requestScan();

    /** 请求中止扫描（gantry_cmd = 2） */
    void requestStop();

    /** 中止扫描并停止仿真 */
    void stopSimulation();

    /** 读取进度 / 状态信号 */
    Status pollStatus();

    bool isPrepared() const { return prepared_; }

private:
    void log(const std::string& msg) const;
    void loadScene();
    void injectLuaScript();
    void configureJoints();
    int64_t requireObject(const std::string& path);

    Config config_;
    LogFn logFn_;
    RemoteAPIClient client_;
    RemoteAPIObject::sim sim_;
    bool prepared_{false};

    int64_t base_{-1};
    int64_t jointX_{-1};
    int64_t jointY_{-1};
    int64_t jointZ_{-1};
    int64_t script_{-1};
};
