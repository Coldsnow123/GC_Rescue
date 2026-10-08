#Requires -Version 7.0
$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
Push-Location (Split-Path $PSScriptRoot -Parent)
try {
    if (-not (Test-Path build\tests)) { New-Item -ItemType Directory build\tests | Out-Null }
    $gcc=(Get-Command gcc -ErrorAction Stop).Source
    $flags=@('-std=c11','-Wall','-Wextra','-Werror','-Itests/stubs','-IAPP','-IBSP')
    & $gcc @flags -D_GNU_SOURCE tests/test_imu.c BSP/imu.c -lm -o build/tests/test_imu.exe
    & .\build\tests\test_imu.exe
    & $gcc @flags tests/test_yaw_scheduler.c APP/scheduler.c -lm -o build/tests/test_yaw_scheduler.exe
    foreach ($scenario in 0,1,2) { & .\build\tests\test_yaw_scheduler.exe $scenario }
    & $gcc @flags tests/test_inertial_nav.c BSP/inertial_nav.c -lm -o build/tests/test_inertial_nav.exe
    & .\build\tests\test_inertial_nav.exe
    & $gcc @flags tests/test_duoji.c BSP/duoji.c -lm -o build/tests/test_duoji.exe
    & .\build\tests\test_duoji.exe
    & $gcc @flags tests/test_position.c BSP/position_loop.c -lm -o build/tests/test_position.exe
    & .\build\tests\test_position.exe
    & $gcc @flags tests/test_encoder.c BSP/bsp_encoder.c -lm -o build/tests/test_encoder.exe
    & .\build\tests\test_encoder.exe
    & $gcc @flags tests/test_speed_pi.c BSP/speed_pi.c BSP/motor_control.c BSP/position_loop.c BSP/heading_loop.c -lm -o build/tests/test_speed_pi.exe
    & .\build\tests\test_speed_pi.exe
    & $gcc @flags tests/test_heading_control.c BSP/heading_loop.c BSP/motor_control.c BSP/speed_pi.c BSP/position_loop.c -lm -o build/tests/test_heading_control.exe
    & .\build\tests\test_heading_control.exe
    & $gcc @flags tests/test_motor.c BSP/bsp_motor.c -lm -o build/tests/test_motor.exe
    & .\build\tests\test_motor.exe
    & $gcc @flags tests/test_control_brake.c BSP/bsp_motor.c BSP/speed_pi.c BSP/motor_control.c BSP/position_loop.c BSP/heading_loop.c -lm -o build/tests/test_control_brake.exe
    & .\build\tests\test_control_brake.exe
    & $gcc @flags tests/test_firmware.c BSP/duoji.c APP/buzzer.c APP/protocol.c APP/compact_frame.c APP/justfloat.c BSP/speed_pi.c BSP/motor_control.c BSP/position_loop.c BSP/heading_loop.c -lm -o build/tests/compact-firmware.exe
    & .\build\tests\compact-firmware.exe
} finally { Pop-Location }
