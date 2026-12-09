/*
 * capture_x11.c — external test utility (NOT part of the demo program).
 *
 * Connects to an X11 display, finds the first window whose title contains
 * the given substring, and dumps its pixels to a PPM (P6) file. Used to
 * verify the windowed demo headlessly under xvfb-run.
 *
 * Build: gcc -Wall -Wextra tools/capture_x11.c -lX11 -o tools/capture_x11
 * Usage: tools/capture_x11 "SDL3 GPU demo" out.ppm
 */

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Depth-first search for a window whose WM_NAME contains `needle`. */
static Window find_window(Display *dpy, Window parent, const char *needle)
{
    Window root = 0, parent_ret = 0;
    Window *children = NULL;
    unsigned int i, nchildren = 0;
    Window found = 0;

    if (!XQueryTree(dpy, parent, &root, &parent_ret, &children, &nchildren)) {
        return 0;
    }

    for (i = 0; i < nchildren && !found; i++) {
        char *name = NULL;
        if (XFetchName(dpy, children[i], &name) && name) {
            if (strstr(name, needle) != NULL) {
                found = children[i];
            }
            XFree(name);
        }
        if (!found) {
            found = find_window(dpy, children[i], needle);
        }
    }

    if (children) {
        XFree(children);
    }
    return found;
}

int main(int argc, char *argv[])
{
    Display *dpy;
    Window win;
    XWindowAttributes attrs;
    XImage *img;
    FILE *out;
    unsigned int x, y;
    unsigned long rm, gm, bm;
    int rshift, gshift, bshift;

    if (argc != 3) {
        fprintf(stderr, "usage: %s <title-substring> <out.ppm>\n", argv[0]);
        return 1;
    }

    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "XOpenDisplay failed\n");
        return 1;
    }

    win = find_window(dpy, DefaultRootWindow(dpy), argv[1]);
    if (!win) {
        fprintf(stderr, "no window with title containing '%s'\n", argv[1]);
        XCloseDisplay(dpy);
        return 1;
    }

    if (!XGetWindowAttributes(dpy, win, &attrs) ||
        attrs.map_state != IsViewable) {
        fprintf(stderr, "window '%s' is not viewable\n", argv[1]);
        XCloseDisplay(dpy);
        return 1;
    }

    img = XGetImage(dpy, win, 0, 0, attrs.width, attrs.height,
                    AllPlanes, ZPixmap);
    if (!img) {
        fprintf(stderr, "XGetImage failed\n");
        XCloseDisplay(dpy);
        return 1;
    }

    rm = img->red_mask;
    gm = img->green_mask;
    bm = img->blue_mask;

    /* Compute right-shift for each channel from its mask. */
    {
        unsigned long t;
        rshift = gshift = bshift = 0;
        t = rm; while (t && !(t & 1)) { t >>= 1; rshift++; }
        t = gm; while (t && !(t & 1)) { t >>= 1; gshift++; }
        t = bm; while (t && !(t & 1)) { t >>= 1; bshift++; }
    }

    out = fopen(argv[2], "wb");
    if (!out) {
        fprintf(stderr, "cannot open %s for writing\n", argv[2]);
        XDestroyImage(img);
        XCloseDisplay(dpy);
        return 1;
    }

    fprintf(out, "P6\n%u %u\n255\n", attrs.width, attrs.height);
    for (y = 0; y < (unsigned int)attrs.height; y++) {
        for (x = 0; x < (unsigned int)attrs.width; x++) {
            unsigned long px = XGetPixel(img, x, y);
            unsigned char rgb[3];
            rgb[0] = (unsigned char)((px & rm) >> rshift);
            rgb[1] = (unsigned char)((px & gm) >> gshift);
            rgb[2] = (unsigned char)((px & bm) >> bshift);
            fwrite(rgb, 1, 3, out);
        }
    }

    fclose(out);
    XDestroyImage(img);
    XCloseDisplay(dpy);
    printf("captured %ux%u -> %s\n", attrs.width, attrs.height, argv[2]);
    return 0;
}