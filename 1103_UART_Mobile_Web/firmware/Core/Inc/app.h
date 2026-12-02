#ifndef __APP_H
#define __APP_H

#include "main.h"

void App_Init(void);
void App_Process(void);
void App_OnSecondTick(void);
void App_OnUartRx(uint8_t byte);
void App_GetTimeDigits(uint8_t digits[6]);

#endif
