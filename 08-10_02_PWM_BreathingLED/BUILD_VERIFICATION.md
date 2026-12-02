# 软件构建验证记录

验证日期：2026-11-17

工具：

- STM32CubeIDE 2.2.0
- STM32CubeMX 6.18.1
- STM32Cube FW_F4 V1.28.3
- 器件：STM32F407ZETx

## Debug / 基础 2 s

工程宏：

```text
PWM_APP_BREATH_SPEED=0
PWM_APP_FIXED_DUTY_TEST_ENABLE=0
```

最终 clean build 结果：

```text
Build Finished. 0 errors, 0 warnings.
text = 12180, data = 12, bss = 1748
```

产物：

```text
Debug/PWM_Breath_LED.elf
```

## Release / 4 s 验证

工程宏：

```text
PWM_APP_BREATH_SPEED=1
PWM_APP_FIXED_DUTY_TEST_ENABLE=0
```

该配置已在 STM32CubeIDE 中 clean build，编译器命令包含
`-DPWM_APP_BREATH_SPEED=1`，链接成功，结果为：

```text
Build Finished. 0 errors, 0 warnings.
```

最终源代码修改后仍应重新执行一次 Release clean build，保存产物大小和
日志作为提交证据。

## 说明

编译验证覆盖 HAL、启动文件、链接脚本和两套呼吸宏。硬件行为、示波器
频率/占空比和视频周期属于实板验证，本文件不将其表述为实测。
