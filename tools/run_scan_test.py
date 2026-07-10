#!/usr/bin/env python3
"""Inject GantryMotion.lua, run one full 4x4 scan, print status."""
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "ZMQtest/zmqRemoteApi/clients/python/src"))

from coppeliasim_zmqremoteapi_client import RemoteAPIClient


def main():
    client = RemoteAPIClient()
    sim = client.require("sim")

    if sim.getSimulationState() != sim.simulation_stopped:
        sim.stopSimulation()
        while sim.getSimulationState() != sim.simulation_stopped:
            time.sleep(0.05)

    scene = str(ROOT / "3AxisGantry.ttt")
    lua_path = ROOT / "GantryMotion.lua"
    sim.loadScene(scene)
    time.sleep(0.3)

    code = lua_path.read_text(encoding="utf-8")
    base = sim.getObject("/Gantry_Base")
    sh = sim.getScript(sim.scripttype_simulation, base)
    sim.setScriptStringParam(sh, sim.scriptstringparam_text, code)

    for path in [
        "/Gantry_Base/Prismatic_joint",
        "/Gantry_Base/Prismatic_joint1",
        "/Gantry_Base/Prismatic_joint/Gantry_X/Prismatic_joint1/Gantry_Z/Prismatic_joint2",
    ]:
        sim.setJointMode(sim.getObject(path), sim.jointmode_kinematic)

    sim.setBoolParam(sim.boolparam_realtime_simulation, True)
    sim.startSimulation()
    print("simulation started", flush=True)

    t0 = time.time()
    last = None
    while time.time() - t0 < 180:
        st = sim.getStringSignal("gantry_status")
        pr = sim.getInt32Signal("gantry_progress")
        if st != last:
            print(f"t={time.time() - t0:5.1f}s pr={pr} {st}", flush=True)
            last = st
        if st and ("scan completed" in st or str(st).startswith("error") or "aborted" in st):
            break
        time.sleep(0.4)

    print("FINAL", sim.getStringSignal("gantry_status"), sim.getInt32Signal("gantry_progress"), flush=True)
    sim.stopSimulation()
    print("OK", flush=True)
    return 0 if sim.getStringSignal("gantry_status") == "scan completed" else 1


if __name__ == "__main__":
    raise SystemExit(main())
