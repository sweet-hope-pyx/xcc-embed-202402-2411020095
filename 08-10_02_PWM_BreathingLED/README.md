# STM32F407ZET6 PWM 呼吸灯实验

本工程使用 STM32CubeMX 配置、STM32CubeIDE 2.2.0 构建，主控为
STM32F407ZET6。K1 接 PE0（低有效），L7 接 PF6，由
TIM10_CH1 的 AF3 复用功能输出 PWM。

## 快速打开

1. 用 STM32CubeMX 打开 `PWM_Breath_LED.ioc`。工程目标工具链已经是
   STM32CubeIDE；需要重新生成时点击 **GENERATE CODE**。
2. 在 STM32CubeIDE 中选择 **File > Import > Existing Projects into
   Workspace**，导入本目录 `PWM_Breath_LED`。
3. 选择构建配置：

   | 构建配置 | 呼吸参数 | 完整周期 |
   |---|---|---|
   | `Debug` | 每 5 ms 更新，每次改变 CCR1 4 | 约 2 s |
   | `Release` | 每 10 ms 更新，每次改变 CCR1 4 | 约 4 s |

   两种配置都使用 `PSC=20`、`ARR=799` 的 TIM10，因此 PWM 始终是
   10 kHz。改速只改变应用层更新间隔。

## 固定占空比测试

打开 `Core/Inc/pwm_app.h`，把：

```c
#define PWM_APP_FIXED_DUTY_TEST_ENABLE 0U
```

临时改成 `1U` 后重新构建并下载。程序会停止三种灯效，在约 2 s 的间隔
依次输出 CCR1 = 0、200、400、800，然后循环。完成测量后必须恢复为
`0U`，恢复综合功能。

## 重要配置

| 项目 | 配置 |
|---|---|
| 系统时钟 | HSE 8 MHz，SYSCLK/HCLK 168 MHz |
| APB1/APB2 | 42 MHz / 84 MHz |
| TIM6 输入 | 84 MHz，PSC=83，ARR=999，1 ms 更新中断 |
| TIM10 输入 | 168 MHz，PSC=20，ARR=799，10 kHz PWM |
| PWM 模式 | 向上计数、PWM1、低极性、CCR1 预装载 |
| K1 | PE0 上拉、下降沿 EXTI0 |
| LED | PF6，AF3_TIM10 |

## 构建验证

工程已在 STM32CubeIDE 2.2.0 中无界面构建验证。最终检查要求两个配置
均为 `0 errors, 0 warnings`。详细结果见
`BUILD_VERIFICATION.md`。实板现象和示波器数据必须在连接实验板后填写，
不能用编译通过代替硬件测试。

## 主要文件

- `PWM_Breath_LED.ioc`：CubeMX 配置。
- `Core/Src/tim.c`：TIM6 与 TIM10 初始化。
- `Core/Src/gpio.c`：PE0 外部中断。
- `Core/Src/main.c`：初始化、回调和主循环。
- `Core/Src/pwm_app.c`：消抖、模式切换和灯效时序。
- `REPORT.md`：可直接继续填写的实验报告。
- `DEMO_SCRIPT.md`：60～90 秒演示流程。
