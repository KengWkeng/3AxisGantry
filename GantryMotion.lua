--[[
  GantryMotion.lua — 三轴龙门仿真脚本（挂于 Gantry_Base）

  运动：XY 做 4×4 蛇形网格；每个网格点 Z 轴满行程（顶→底→顶）。
  通信：通过 gantry_cmd / gantry_status / gantry_progress 与 Qt Remote API 协作。
  单位：米、秒（平动关节，勿用角度）。

  约束策略（防坠落）：
    · 运动链 shape → static（不参与重力）
    · 三轴关节 → kinematic + setJointPosition（层级驱动位姿）
]]

sim = require('sim')

local function clamp(v, lo, hi)
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

--- 锁定龙门：shape 静态化 + 关节运动学化，避免动力学失稳坠落
local function lockGantryKinematically(root, joints)
    local shapes = sim.getObjectsInTree(root, sim.sceneobject_shape, 0)
    for _, h in ipairs(shapes) do
        sim.setObjectInt32Param(h, sim.shapeintparam_static, 1)
        pcall(function()
            sim.setObjectInt32Param(h, sim.shapeintparam_respondable, 0)
        end)
        pcall(function()
            sim.resetDynamicObject(h) -- 清残余速度
        end)
    end

    for _, j in ipairs(joints) do
        sim.setJointMode(j, sim.jointmode_kinematic)
        pcall(function()
            sim.setObjectInt32Param(j, sim.jointintparam_motor_enabled, 0)
            sim.setObjectInt32Param(j, sim.jointintparam_ctrl_enabled, 0)
        end)
    end
end

function sysCall_init()
    corout = coroutine.create(coroutineMain)

    -- 三轴句柄（别名在子树内唯一，./ 可解析）
    jointX = sim.getObject('./Prismatic_joint')   -- 世界 X
    jointY = sim.getObject('./Prismatic_joint1')  -- 世界 Y
    jointZ = sim.getObject('./Prismatic_joint2')  -- 世界 Z（0 最高，负向下降）
    jointHandles = {jointX, jointY, jointZ}

    lockGantryKinematically(sim.getObject('.'), jointHandles)
    sim.setJointPosition(jointZ, 0.0) -- 初始抬刀

    -- 工作行程（相对 joint interval 内缩）
    xMin, xMax = -0.30, 0.30
    yMin, yMax = -0.20, 0.40
    zTop, zBottom = 0.0, -0.35

    gridNx, gridNy = 4, 4

    -- 轨迹限速：m/s, m/s², m/s³
    maxVel   = {0.28, 0.28, 0.22}
    maxAccel = {0.70, 0.70, 0.55}
    maxJerk  = {1.8,  1.8,  1.5}

    progress = 0
    running = false
    stopRequested = false

    -- Remote API 信号：cmd 1=开扫 2=中止；status/progress 供 Qt 显示
    sim.setInt32Signal('gantry_progress', 0)
    sim.setStringSignal('gantry_status', 'idle')
    sim.setInt32Signal('gantry_cmd', 0)

    pcall(function()
        sim.setBoolParam(sim.boolparam_realtime_simulation, true)
    end)

    sim.addLog(sim.verbosity_scriptinfos,
        string.format(
            'GantryMotion ready | X[%.2f,%.2f] Y[%.2f,%.2f] Z[%.2f,%.2f] grid %dx%d',
            xMin, xMax, yMin, yMax, zBottom, zTop, gridNx, gridNy
        )
    )
end

-- 每仿真步推进协程（moveToConfig / wait 在此挂起与恢复）
function sysCall_actuation()
    if corout and coroutine.status(corout) ~= 'dead' then
        local ok, err = coroutine.resume(corout)
        if not ok then
            sim.setStringSignal('gantry_status', 'error: ' .. tostring(err))
            error(debug.traceback(corout, err), 2)
        end
    end
end

function sysCall_cleanup()
    pcall(function()
        sim.clearInt32Signal('gantry_progress')
        sim.clearStringSignal('gantry_status')
        sim.clearInt32Signal('gantry_cmd')
    end)
end

--- moveToConfig 插值回调：按轨迹点直接写关节
function movCallback(config, vel, accel, handles)
    for i = 1, #handles do
        sim.setJointPosition(handles[i], config[i])
    end
end

--- 从当前位置平滑运动到 targetConf
function moveToConfig(handles, maxVel, maxAccel, maxJerk, targetConf)
    local currentConf = {}
    for i = 1, #handles do
        currentConf[i] = sim.getJointPosition(handles[i])
    end
    sim.moveToConfig(
        -1, currentConf, nil, nil,
        maxVel, maxAccel, maxJerk,
        targetConf, nil,
        movCallback, handles
    )
end

--- 同步状态到信号 + 仿真日志
local function setStatus(msg, prog)
    sim.setStringSignal('gantry_status', msg)
    if prog then
        progress = prog
        sim.setInt32Signal('gantry_progress', math.floor(prog + 0.5))
    end
    sim.addLog(sim.verbosity_scriptinfos, '[Gantry] ' .. msg)
end

local function checkStop()
    if sim.getInt32Signal('gantry_cmd') == 2 then
        stopRequested = true
    end
    return stopRequested
end

local function moveXYZ(x, y, z)
    moveToConfig(jointHandles, maxVel, maxAccel, maxJerk, {
        clamp(x, xMin, xMax),
        clamp(y, yMin, yMax),
        clamp(z, zBottom, zTop),
    })
end

--- 固定 XY，Z 做满行程往复
local function zFullStroke(x, y)
    if checkStop() then return end
    moveXYZ(x, y, zTop)
    if checkStop() then return end
    moveXYZ(x, y, zBottom)
    if checkStop() then return end
    moveXYZ(x, y, zTop)
end

--- 生成 4×4 蛇形路径（奇偶行反向，减少空行程）
local function buildGrid()
    local pts = {}
    local dx = (gridNx > 1) and ((xMax - xMin) / (gridNx - 1)) or 0
    local dy = (gridNy > 1) and ((yMax - yMin) / (gridNy - 1)) or 0
    for iy = 0, gridNy - 1 do
        local y = yMin + iy * dy
        if iy % 2 == 0 then
            for ix = 0, gridNx - 1 do
                pts[#pts + 1] = {xMin + ix * dx, y}
            end
        else
            for ix = gridNx - 1, 0, -1 do
                pts[#pts + 1] = {xMin + ix * dx, y}
            end
        end
    end
    return pts
end

--- 执行一整轮网格扫描
local function runGridScan()
    running = true
    stopRequested = false
    sim.setInt32Signal('gantry_cmd', 0)

    local pts = buildGrid()
    local total = #pts
    setStatus(string.format('scan start: %d points', total), 0)

    -- 先抬到安全高度再进网格
    moveXYZ(sim.getJointPosition(jointX), sim.getJointPosition(jointY), zTop)

    for i, p in ipairs(pts) do
        if checkStop() then
            setStatus(string.format('aborted at %d/%d', i - 1, total), (i - 1) * 100 / total)
            running = false
            return
        end
        setStatus(
            string.format('point %d/%d  x=%.3f y=%.3f  Z-stroke', i, total, p[1], p[2]),
            (i - 1) * 100 / total
        )
        zFullStroke(p[1], p[2])
    end

    -- 回到网格中心上方
    moveXYZ(0.5 * (xMin + xMax), 0.5 * (yMin + yMax), zTop)
    setStatus('scan completed', 100)
    running = false
end

function coroutineMain()
    -- 等仿真真正运行
    while sim.getSimulationState() == sim.simulation_stopped do
        sim.wait(0.05)
    end
    -- 启动后动力学会重置，再锁一次约束
    lockGantryKinematically(sim.getObject('.'), jointHandles)
    sim.wait(0.2)
    setStatus('ready', 0)

    -- 首次自动扫描；之后监听 gantry_cmd=1 可再扫
    local autoStarted = false
    while true do
        local cmd = sim.getInt32Signal('gantry_cmd') or 0
        if not running then
            if (not autoStarted) or cmd == 1 then
                autoStarted = true
                sim.setInt32Signal('gantry_cmd', 0)
                runGridScan()
            end
        end
        if cmd == 2 then
            stopRequested = true
            sim.setInt32Signal('gantry_cmd', 0)
        end
        sim.wait(0.1)
    end
end
