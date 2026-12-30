/* What pvg_reims.c takes from the engine's other files, for the rig. */
#include "/home/user/Henge/android/pvg_reims.c"
uint64_t hv_runner_mac_cores(void) { return 0; }
void hv_android_share_with_app(const char *p) { (void)p; }
void hv_gicv3_pend(HvGic *g, int i) { (void)g; (void)i; }
void hv_machine_wake(HvMachine *m) { }
void hv_pvg_lite_mode(uint32_t *w, uint32_t *h) { *w = 2048; *h = 2732; }
void hv_pvg_lite_set_mode(uint32_t w, uint32_t h) { }
