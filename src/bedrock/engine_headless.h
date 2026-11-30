#pragma once
int engine_headless_run(void (*init)(void), void (*frame)(void), void (*cleanup)(void));
