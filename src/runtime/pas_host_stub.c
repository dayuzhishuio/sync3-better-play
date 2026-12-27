#include <stdint.h>

unsigned char g_PasLogParams[12120] __attribute__((aligned(8)));
unsigned char g_PasVersion[48] __attribute__((aligned(8)));

void PasOnDebugDump(void *unused)
    __asm__("_Z14PasOnDebugDumpPv");
void PasOnStop(void *unused)
    __asm__("_Z9PasOnStopPv");
void PasOnStart(void *unused)
    __asm__("_Z10PasOnStartPv");
void PasOnDestroy(void *unused)
    __asm__("_Z12PasOnDestroyPv");
void *PasSSFrameworkInterface(void *unused)
    __asm__("_Z23PasSSFrameworkInterfacePv");
void *PasCreateStateMachine(void *unused)
    __asm__("_Z21PasCreateStateMachinePv");
void PasOnInitialization(void *unused)
    __asm__("_Z19PasOnInitializationPv");

void PasOnDebugDump(void *unused)
{
    (void)unused;
}

void PasOnStop(void *unused)
{
    (void)unused;
}

void PasOnStart(void *unused)
{
    (void)unused;
}

void PasOnDestroy(void *unused)
{
    (void)unused;
}

void *PasSSFrameworkInterface(void *unused)
{
    (void)unused;
    return (void *)0;
}

void *PasCreateStateMachine(void *unused)
{
    (void)unused;
    return (void *)0;
}

void PasOnInitialization(void *unused)
{
    (void)unused;
}
