int sceKernelSleep(unsigned int seconds);

int main(void) {
    for (;;)
        sceKernelSleep(60);
    return 0;
}
