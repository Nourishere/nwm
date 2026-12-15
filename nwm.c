 // SPDX-License-Identifier: GPL-2.0-only
 //
 // nwm: A naive X tiling window manager
 // Authored by Nour Nawar <nournawar5@gmail.com>

/*
 * Keybindings:
 * MODKEY + l: change focus down
 * MODKEY + j: change focus down
 * MODKEY + k: change focus up
 * MODKEY + h: change focus up
 */

#include "nwm.h"
#include <stdio.h>
#include <stdbool.h>
#include <X11/Xlib.h>
#define XK_LATIN1
#define XK_MISCELLANY
#include <X11/keysymdef.h>
#include <stdlib.h>
#include <string.h>

#define WM_WINDOW_HEIGHT 10
#define ERROR_BUFFER_LEN 512
#define MotionMask (KeyPressMask|KeyReleaseMask|ButtonPressMask|ButtonReleaseMask)

static unsigned int border_width = 1;
static unsigned int window_count = 0;
static Window wm_window;
static Window root_window;
XWindowAttributes *rootw_attr;
XWindowChanges *w_changes;
Display *main_display;
char *error_buffer;
static KeyCode k, j, l, h;
// Focus window & focus state
Window focused;
int focus_state;

typedef struct client {
	struct client *next;
	struct client *prev;
	Window window;
	int x, y;
	int width, height;
} client;

client *clients, *head;

// Prototypes
void handle_events(XEvent * next_event);
void map(XMapRequestEvent * map_event);
void destroy(XUnmapEvent * unmap_event);
void configure(XConfigureRequestEvent * configure_event);
void keypress(XKeyEvent * keypress);
int main_error_handler(Display * disp, XErrorEvent * err);
void add_client_window(Window window);
void remove_client_window(Window window);
void tile(void);
static void set_the_one_and_only(Window window);
static void map_primary(void);
static void reconfigure(client * client);
static void reclaim_primary(void);
static void grab_focus_keys(void);
static void shift_focus(unsigned int);

int main(int argc, char *argv[])
{
#ifdef DEBUG
	_Xdebug = 1;
#endif
	if (argc > 1) {
		printf("%s: command-line arguemnts currently not supported\n",
		       argv[0]);
		return 1;
	}
	// Allocate the error buffer & set the main error handler
	error_buffer = (char *)malloc(ERROR_BUFFER_LEN * sizeof(char));
	XSetErrorHandler(main_error_handler);

	main_display = XOpenDisplay(NULL);

	if (main_display == NULL) {
		puts("nwm: cannot open display");
		return 1;
	}

	check_other_wm();

	setup();

	map_wm_window();

	run();

	if (!XCloseDisplay(main_display))
		return 1;

	return 0;
}

void map_wm_window(void)
{
	int whiteColor = WhitePixel(main_display, DefaultScreen(main_display));
	XGetWindowAttributes(main_display, XDefaultRootWindow(main_display),
			     rootw_attr);

	wm_window =
	    XCreateSimpleWindow(main_display, XDefaultRootWindow(main_display),
				0, 0, rootw_attr->width, WM_WINDOW_HEIGHT, 0,
				whiteColor, whiteColor);
	XSelectInput(main_display, wm_window, StructureNotifyMask);

	XMapRaised(main_display, wm_window);
}

// Loop forever handling events
// Loop around the event queue
void run(void)
{
	XEvent next_event;

	for (;;) {
		XNextEvent(main_display, &next_event);
		if (next_event.type != 0)
			handle_events(&next_event);
	}
}

void handle_events(XEvent *next_event)
{
	int event = next_event->type;

	if (event == CirculateRequest) {
		return;
	} else if (event == ConfigureRequest) {
		configure(&next_event->xconfigurerequest);
	} else if (event == MapRequest) {	/* Handle mapping requests */
		map(&next_event->xmaprequest);
	} else if (event == DestroyNotify) {
		destroy(&next_event->xunmap);
	} else if (event == KeyPress) {
		keypress(&next_event->xkey);
	} else {
		return;
	}
}

// Map windows in a tiling fashon
void map(XMapRequestEvent *map_event)
{
	add_client_window(map_event->window);
	XEvent ev;
	window_count++;

	// Wait till pending events are done before tiling
	if (window_count > 1) {
		while (XPending(main_display)) {
			XNextEvent(main_display, &ev);
			handle_events(&ev);
		}
		tile();
	} else {			// Map the first window full screen
		set_the_one_and_only(map_event->window);
		XConfigureWindow(main_display, map_event->window,
				 CWX | CWY | CWWidth | CWHeight, w_changes);

		XSelectInput(main_display, map_event->window,
			     StructureNotifyMask | MotionMask);

		XMapWindow(main_display, map_event->window);

		XSetInputFocus(main_display, map_event->window,
			       RevertToPointerRoot, CurrentTime);
	}

	XSync(map_event->display, false);

	return;
}

// Set the only one window on screen
static void set_the_one_and_only(Window window)
{
	clients->window = window;
	clients->x = w_changes->x = 0;
	clients->y = w_changes->y = WM_WINDOW_HEIGHT;
	clients->width = w_changes->width = rootw_attr->width;
	clients->height = w_changes->height =
	    rootw_attr->height - WM_WINDOW_HEIGHT;
}

void destroy(XUnmapEvent *unmap_event)
{
	client *temp;
	int primary = 0;

	if (unmap_event->window == clients->window)
		primary = 1;

	// Remove the client from the list
	remove_client_window(unmap_event->window);

	window_count--;
	if (window_count == 0) {
		// Restore focus of the root window
		XSetInputFocus(main_display, root_window,
			       RevertToNone, CurrentTime);
		return;
	}

	if (window_count == 1) {
		set_the_one_and_only(clients->window);
		XMoveResizeWindow(main_display, clients->window, clients->x,
				  clients->y, clients->width, clients->height);
	} else if (window_count > 1) {
		// Restore primary if destroyed
		if (primary) {
			reclaim_primary();
		}
		temp = clients->prev;
		while (temp) {
			reconfigure(temp);
			temp = temp->prev;
		}
	}

	// Restore focus to the primary window
	if (focused != clients->window)
		XSetInputFocus(main_display, clients->window,
			       RevertToPointerRoot, CurrentTime);
}

void add_client_window(Window window)
{
	client *new_client = (client *) malloc(sizeof(client));
	if (!new_client)
		return;
	new_client->window = window;
	new_client->next = 0;
	if (clients) {
		new_client->prev = clients;
		clients->next = new_client;
	} else { // This is the only window
		new_client->prev = 0;
		head = new_client;
	}

	clients = new_client;
}

void remove_client_window(Window window)
{
	client *removed = clients;
	while (removed && removed->window != window)
		removed = removed->prev;
	if (!removed)
		return;
	if (removed->next)
		removed->next->prev = removed->prev;
	if (removed->prev)
		removed->prev->next = removed->next;

	if (removed == clients)
		clients = removed->prev;
	if (removed == head)
		head = head->next;
	free(removed);
}

void tile(void)
{
	map_primary();

	client *temp = clients->prev;
	// Reconfigure other windows
	while (temp) {
		reconfigure(temp);
		temp = temp->prev;
	}
}

// Map the newest window on the left side as primary
static void map_primary(void)
{
	int total_width = rootw_attr->width;

	clients->x = w_changes->x = 0;
	clients->y = w_changes->y = WM_WINDOW_HEIGHT;
	clients->width = w_changes->width = total_width >> 1;
	clients->height = w_changes->height =
	    rootw_attr->height - WM_WINDOW_HEIGHT;

	XConfigureWindow(main_display, clients->window,
			 CWX | CWY | CWWidth | CWHeight, w_changes);

	XSelectInput(main_display, clients->window,
		     StructureNotifyMask | MotionMask);

	XMapRaised(main_display, clients->window);

	XSetInputFocus(main_display, clients->window, RevertToParent,
		       CurrentTime);
}

static void reconfigure(client *client)
{
	int x, y;
	int height, width;

	height = (rootw_attr->height - WM_WINDOW_HEIGHT) / (window_count - 1);
	x = width = rootw_attr->width >> 1;

	// The one right before the primary
	if (client->next->next == 0)
		y = WM_WINDOW_HEIGHT;
	else
		y = client->next->y + height;

	// Update coordinates
	client->y = y;
	client->width = width;
	client->x = x;
	client->height= height;

	XMoveResizeWindow(main_display, client->window, x, y, width, height);
}

void check_other_wm(void)
{
	/* Attempt to acquire the control mask which would fail if there is
	 * another WM running
	 */
	// There is a possiblity we might need ResizeRequestMask, ButtonPressMask
	long mask = SubstructureRedirectMask | MotionMask;

	XSelectInput(main_display, XDefaultRootWindow(main_display), mask);
}

void configure(XConfigureRequestEvent *configure)
{
	Display *disp = configure->display;
	XWindowChanges *changes =
	    (XWindowChanges *) malloc(sizeof(XWindowChanges));

	changes->x = configure->x;
	changes->y = configure->y;
	changes->width = configure->width;
	changes->height = configure->height;
	changes->border_width = border_width;
	changes->sibling = configure->above;
	changes->stack_mode = configure->detail;

	XConfigureWindow(disp, configure->window, configure->value_mask,
			 changes);
	free(changes);
}

static void reclaim_primary(void)
{
	int x, y;
	int width, height;

	x = clients->x = 0;
	y = clients->y = WM_WINDOW_HEIGHT;
	width = clients->width = rootw_attr->width >> 1;
	height = clients->height = rootw_attr->width - WM_WINDOW_HEIGHT;

	XMoveResizeWindow(main_display, clients->window, x, y, width, height);
}

// Grab the keys for focus shifting
// The combination is MODKEY + k,h or MODKEY + j,l
static void grab_focus_keys(void)
{
	XGrabKey(main_display, k, MODKEY, root_window, True, GrabModeAsync,
		 GrabModeAsync);
	XGrabKey(main_display, j, MODKEY, root_window, True, GrabModeAsync,
		 GrabModeAsync);
	XGrabKey(main_display, l, MODKEY, root_window, True, GrabModeAsync,
		 GrabModeAsync);
	XGrabKey(main_display, h, MODKEY, root_window, True, GrabModeAsync,
		 GrabModeAsync);
}

// Shifts the currently focused client
// direction 0 is down and 1 is up
static void shift_focus(unsigned int direction)
{
	if (direction > 1)
		return;

	// Skip if only one window
	if (window_count == 1)
		return;

	XGetInputFocus(main_display, &focused, &focus_state);

	// Look up the window
	client *temp = clients;
	while (temp) {
		if (temp->window == focused)
			break;
		temp = temp->prev;
	}
	if (!temp)
		return;
	// Roll over
	if (temp->next == 0 && direction) {
		XSetInputFocus(main_display, head->window,
			       RevertToParent, CurrentTime);
	} else if (temp->prev == 0 && !direction) {
		XSetInputFocus(main_display, clients->window,
			       RevertToParent, CurrentTime);
	} else {
		if (direction)
			XSetInputFocus(main_display, temp->next->window,
				       RevertToParent, CurrentTime);
		else
			XSetInputFocus(main_display, temp->prev->window,
				       RevertToParent, CurrentTime);
	}
}

void keypress(XKeyPressedEvent *keypress)
{
	unsigned int modifier = keypress->state;
	unsigned int keycode = keypress->keycode;

	if (modifier == MODKEY && (keycode == l || keycode == j)) {
		shift_focus(0);
	} else if (modifier == MODKEY && (keycode == k || keycode == h)) {
		shift_focus(1);
	} else
		return;

}

// Convert some keysyms to keycodes for convenience
void set_up_keycodes(void)
{
	k = XKeysymToKeycode(main_display, XK_k);
	j = XKeysymToKeycode(main_display, XK_j);
	l = XKeysymToKeycode(main_display, XK_l);
	h = XKeysymToKeycode(main_display, XK_h);
}

/* This handler should take care of all possible errors we can
 * get from the `run` and `handle` functions + any setup errors
 */
int main_error_handler(Display *disp, XErrorEvent *err)
{
	unsigned char error = err->error_code;
	// The only way we can get this is when
	// `check_other_wm` fails because of privillage violation
	if (error == BadAccess) {
		puts("nwm: another WM is running..");
		exit(err->error_code);
	// Ignore possible races with dying clients
	} else if (error == BadWindow) {
		return 0;
	}
	XGetErrorText(disp, error, error_buffer, ERROR_BUFFER_LEN);
	if (error_buffer)
		fprintf(stdout, "%s\n", error_buffer);

	exit(err->error_code);
}

void setup(void)
{
	root_window = XDefaultRootWindow(main_display);

	rootw_attr = (XWindowAttributes *) malloc(sizeof(XWindowAttributes));

	w_changes = (XWindowChanges *) malloc(sizeof(XWindowAttributes));

	// Set focus on the root window
	XSetInputFocus(main_display, root_window,
		       RevertToNone, CurrentTime);

	set_up_keycodes();

	grab_focus_keys();

	return;
}

void die(void)
{
	free(w_changes);
	free(rootw_attr);
	free(error_buffer);
	client *temp;
	while (head->next != 0) {
		temp = head;
		head = head->next;
		free(temp);
	}

	return;
}
