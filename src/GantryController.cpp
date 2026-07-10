#include "GantryController.h"

#include <chrono>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace
{
/** 读取文本文件为字符串 */
std::string readFile(const std::string& path)
{
    std::ifstream ifs(path, std::ios::in | std::ios::binary);
    if (!ifs)
        throw std::runtime_error("Cannot open file: " + path);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

/** getStringSignal 返回的字节缓冲转 string */
std::string signalBytesToString(const std::optional<std::vector<uint8_t>>& data)
{
    if (!data || data->empty())
        return {};
    return std::string(data->begin(), data->end());
}
} // namespace

GantryController::GantryController(const Config& config)
    : config_(config)
    , client_(config.host, config.rpcPort)
    , sim_(client_.getObject().sim())
{
}

GantryController::~GantryController()
{
    try {
        if (prepared_ && sim_.getSimulationState() != sim_.simulation_stopped)
            sim_.stopSimulation(true);
    } catch (...) {
        // 析构阶段忽略 Remote API 异常
    }
}

void GantryController::log(const std::string& msg) const
{
    if (logFn_)
        logFn_(msg);
}

int64_t GantryController::requireObject(const std::string& path)
{
    const int64_t h = sim_.getObject(path);
    if (h < 0)
        throw std::runtime_error("Object not found: " + path);
    return h;
}

void GantryController::prepare()
{
    log("Connecting to CoppeliaSim ZMQ Remote API at " + config_.host + ":"
        + std::to_string(config_.rpcPort) + " ...");

    // 关闭步进：Lua 的 sim.wait / moveToConfig 依赖自由推进的仿真时钟
    sim_.setStepping(false);

    if (sim_.getSimulationState() != sim_.simulation_stopped) {
        log("Stopping current simulation...");
        sim_.stopSimulation(true);
        for (int i = 0; i < 50 && sim_.getSimulationState() != sim_.simulation_stopped; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    loadScene();
    injectLuaScript();
    configureJoints();

    prepared_ = true;
    log("Scene prepared. Joints configured. Lua script injected.");
}

void GantryController::loadScene()
{
    if (config_.scenePath.empty())
        throw std::runtime_error("scenePath is empty");

    log("Loading scene: " + config_.scenePath);
    sim_.loadScene(config_.scenePath);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // 解析基座与三轴（Y 可用别名捷径；Z 用完整路径更稳妥）
    base_ = requireObject("/Gantry_Base");
    jointX_ = requireObject("/Gantry_Base/Prismatic_joint");
    jointY_ = requireObject("/Gantry_Base/Prismatic_joint1");
    jointZ_ = requireObject(
        "/Gantry_Base/Prismatic_joint/Gantry_X/Prismatic_joint1/Gantry_Z/Prismatic_joint2");

    log("Handles: base=" + std::to_string(base_) + " X=" + std::to_string(jointX_)
        + " Y=" + std::to_string(jointY_) + " Z=" + std::to_string(jointZ_));
}

void GantryController::injectLuaScript()
{
    const std::string lua = readFile(config_.luaPath);
    log("Injecting Lua (" + std::to_string(lua.size()) + " bytes) from " + config_.luaPath);

    // C++ 封装的 getScript 参数不全，走底层 call：getScript(type, objectHandle)
    json args(json_array_arg);
    args.push_back(sim_.scripttype_simulation);
    args.push_back(static_cast<int64_t>(base_));
    json ret = client_.call("sim.getScript", args);
    script_ = ret[0].as<int64_t>();
    if (script_ < 0)
        throw std::runtime_error("No simulation script on /Gantry_Base");

    // 覆盖脚本源码
    json setArgs(json_array_arg);
    setArgs.push_back(script_);
    setArgs.push_back(sim_.scriptstringparam_text);
    setArgs.push_back(lua);
    client_.call("sim.setScriptStringParam", setArgs);

    log("Lua script updated on Gantry_Base (handle=" + std::to_string(script_) + ")");
}

void GantryController::configureJoints()
{
    // 与 Lua 一致：动态 shape + kinematic 关节会失去约束并坠落
    // → 整树 shape 设 static，关节改 kinematic
    const auto shapes = sim_.getObjectsInTree(base_, sim_.sceneobject_shape, 0);
    for (int64_t h : shapes) {
        sim_.setObjectInt32Param(h, sim_.shapeintparam_static, 1);
        try {
            sim_.setObjectInt32Param(h, sim_.shapeintparam_respondable, 0);
        } catch (...) {
        }
        try {
            sim_.resetDynamicObject(h);
        } catch (...) {
        }
    }

    const int64_t joints[3] = {jointX_, jointY_, jointZ_};
    for (int64_t j : joints) {
        sim_.setJointMode(j, sim_.jointmode_kinematic);
        try {
            sim_.setObjectInt32Param(j, sim_.jointintparam_motor_enabled, 0);
            sim_.setObjectInt32Param(j, sim_.jointintparam_ctrl_enabled, 0);
        } catch (...) {
        }
    }

    sim_.setJointPosition(jointZ_, 0.0); // Z=0 为最高点
    log("Gantry locked: shapes static + joints kinematic; Z=0 (top)");

    try {
        sim_.setBoolParam(sim_.boolparam_realtime_simulation, true);
        log("Realtime simulation enabled");
    } catch (const std::exception& e) {
        log(std::string("Realtime flag skipped: ") + e.what());
    }
}

void GantryController::startSimulation()
{
    if (!prepared_)
        throw std::runtime_error("Call prepare() first");

    sim_.setStepping(false);
    sim_.setInt32Signal("gantry_progress", 0);
    sim_.setStringSignal("gantry_status", "starting");
    sim_.setInt32Signal("gantry_cmd", 0);

    log("Starting simulation...");
    sim_.startSimulation();
    log("Simulation started (async). Lua will auto-run grid scan.");
}

void GantryController::requestScan()
{
    sim_.setInt32Signal("gantry_cmd", 1);
    log("Requested scan start (gantry_cmd=1)");
}

void GantryController::requestStop()
{
    sim_.setInt32Signal("gantry_cmd", 2);
    log("Requested scan abort (gantry_cmd=2)");
}

void GantryController::stopSimulation()
{
    log("Stopping simulation...");
    requestStop();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (sim_.getSimulationState() != sim_.simulation_stopped)
        sim_.stopSimulation(true);
    log("Simulation stopped.");
}

GantryController::Status GantryController::pollStatus()
{
    Status s;
    s.simulationRunning = (sim_.getSimulationState() != sim_.simulation_stopped);
    if (auto p = sim_.getInt32Signal("gantry_progress"))
        s.progress = static_cast<int>(*p);
    s.message = signalBytesToString(sim_.getStringSignal("gantry_status"));
    if (s.message.empty())
        s.message = s.simulationRunning ? "running" : "stopped";
    return s;
}
