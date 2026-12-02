# AI 使用记录

## 代表性提问

“在 STM32F407ZET6 上使用 STM32CubeMX 和 STM32CubeIDE，配置 TIM6
产生 1 ms 节拍和 TIM10_CH1 在 PF6 输出 10 kHz PWM；PE0 下降沿中断
只记录候选事件，主循环完成 20 ms 消抖和三种灯效。要求不阻塞，并给出
2 s/4 s 呼吸版本和固定占空比测试方法。”

## 采纳的建议

1. 采纳定时器分配：TIM6 作为应用节拍，TIM10_CH1 只输出 PWM，TIM10
   不启用中断。
2. 采纳低极性 PWM1 下有效低电平占空比 `CCR1/(ARR+1)` 的计算方式。
3. 采纳 EXTI 记录 32 位候选事件计数、主循环短临界区取走并清零的
   交接方法。
4. 采纳应用层非阻塞状态机，以及“Debug=2 s、Release=4 s”的宏配置。
5. 采纳固定占空比测试开关，正式综合程序默认关闭该测试分支。

## 未直接采纳或需要人工判断的内容

AI 最初生成过 Keil 工程文件，但本人明确要求改用 STM32CubeIDE，因此
最终提交只保留 CubeMX 与 STM32CubeIDE 工程，不采用 Keil 目录。

## 核验方法

1. 在 CubeMX 时钟树核对 APB1/APB2 定时器时钟分别为 84/168 MHz。
2. 在 `.ioc` 和 `tim.c` 中核对 PSC/ARR、PWM1、低极性以及 PF6=AF3。
3. 在 STM32CubeIDE 2.2.0 中实际 clean build Debug 和 Release，要求
   均为 0 errors、0 warnings。
4. 连接实板后核对默认常亮、四档亮度、两轮模式循环、长按单次切换、
   2 s/4 s 呼吸和运行中切换响应。
5. 若使用示波器，核对 10 kHz、100 μs，并记录仪器显示的是高电平还是
   低电平占空比。
