# Сравнение суставов ODE и Jolt (net263, P3.1)

`joint_compare.cpp` — стенд: одна конечность (0.1 x 0.4 x 0.1 м, 3 кг) на суставе
`jtJoint` с тремя осями (ODE: шар + AMotor Euler, как `CPHJoint::CreateFullControl`;
Jolt: `ph::JointType::full` из `xrPhysics/jolt/JoltWorld.cpp`), постоянный момент с
демпфированием 3 с, шаг 0.01. Сравнивает конечную ориентацию и выход за пределы в
смысле углов Euler ODE.

    ./joint_compare s        # по одной оси: знаки (должны совпасть до 0°)
    ./joint_compare 400      # 400 случайных пределов и моментов: сводка
    ./joint_compare 400 x    # и каждый случай

Сборка (Linux, g++; ODE - `Externals/ode`, собранный с `-DdSINGLE`; Jolt 5.6.0 без
`JPH_*`): `joint_compare.cpp` + `JoltWorld.cpp` + объекты ODE и Jolt; `-I` на
`src`, `src/xrPhysics`, `Externals/ode/include`, `Externals/ode/ode/src`,
`Externals/JoltPhysics`. Результат 27.09 — `doc/physics_plan.md` §2.10.
