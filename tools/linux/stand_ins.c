/* For the PCSX2 fork of the first start (launcher/readout.cpp), built by tools/linux/make_setup_pak.sh and put beside
   its libraries as libusb-1.0.so.0 and libOpenGL.so.0, and preloaded as stand_ins.so:
   - the fork needs an X11 window to run, but nobody needs to see it: the window is made and never shown (on Windows a
     desktop of its own does that);
   - libusb is not on every system and this run has no use for it: no device is ever found;
   - libOpenGL is not on every system either; what it holds is in libGL as well, which this library is linked to. */
#include <stddef.h>

typedef struct { unsigned sequence; } Cookie;
Cookie xcb_map_window(void *c, unsigned window) { Cookie none = {0}; (void)c; (void)window; return none; }
Cookie xcb_map_window_checked(void *c, unsigned window) { return xcb_map_window(c, window); }
Cookie xcb_map_subwindows(void *c, unsigned window) { return xcb_map_window(c, window); }
int XMapWindow(void *display, unsigned long window) { (void)display; (void)window; return 1; }
int XMapRaised(void *display, unsigned long window) { return XMapWindow(display, window); }

enum { kNoDevice = -4 };
int libusb_init(void **context) { (void)context; return -99; }
void *libusb_open_device_with_vid_pid(void *context, unsigned short vendor, unsigned short product) { (void)context; (void)vendor; (void)product; return NULL; }
int libusb_claim_interface(void *device, int number) { (void)device; (void)number; return kNoDevice; }
int libusb_interrupt_transfer(void *d, unsigned char e, unsigned char *b, int n, int *done, unsigned t) { (void)d; (void)e; (void)b; (void)n; (void)done; (void)t; return kNoDevice; }
int libusb_bulk_transfer(void *d, unsigned char e, unsigned char *b, int n, int *done, unsigned t) { (void)d; (void)e; (void)b; (void)n; (void)done; (void)t; return kNoDevice; }
void libusb_close(void *device) { (void)device; }
