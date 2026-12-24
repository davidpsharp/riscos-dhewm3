/* RISC OS port, copyright David Sharp 2026. GPL-3.0 (see dhewm3/COPYING.txt). */
/*
 * dhewm3 for RISC OS: the launcher (!dhewm3.!RunImage).
 *
 * A small desktop task with the icon on the icon bar. Its menu has Info (About this program),
 * Help and Quit. A click on the icon starts the game (Game, the Obey file that runs dhewm3 in a
 * desktop window) when there is game data to play: the free demo's demo/demo00.pk4, or the full
 * game's base/pak000.pk4. Without it, the launcher offers to fetch the free Doom 3 demo:
 *
 *   1. download id Software's Linux demo installer (485 MB) from a mirror of id's FTP site,
 *      over HTTP, with a progress bar, hashing it as it arrives;
 *   2. check its SHA-256 against the one known;
 *   3. take id's licence (License.txt) out of it and open it in the text editor: nothing is
 *      installed unless the user accepts it;
 *   4. take demo/demo00.pk4 out of it (gzip, then tar), checking its SHA-256 too;
 *   5. delete the installer, and start the game.
 *
 * Dropping the installer file (doom3-linux-1.1.1286-demo.x86.run) on the icon does the same from
 * step 2. Nothing of id's is in this package: the data comes from id's archive at the user's
 * request (id's licence doesn't allow passing it on).
 *
 * The Wimp code (icon, menu, Info window, the message window and its buttons, the handler swap
 * around Wimp_Poll) is adapted from David Sharp's OpenTS RISC OS port (port/riscos/desktop.cpp).
 */
#include "sha256.h"

#include <kernel.h>
#include <swis.h>
#include <unixlib/local.h>

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <string>
#include <vector>

int __riscosify_control = __RISCOSIFY_NO_SUFFIX;

#ifndef LAUNCHER_VERSION
#define LAUNCHER_VERSION "0.2.4"
#endif

namespace {

/* --- what's fetched, and what it must be ---------------------------------------------- */

char const DemoLeaf[] = "doom3-linux-1.1.1286-demo.x86.run";
// HTTP mirrors of id's FTP site, tried in turn (checked 22 Nov 2026)
char const * const Mirrors[] = {
	"http://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/doom3/linux/doom3-linux-1.1.1286-demo.x86.run",
	"http://ftp.fu-berlin.de/pc/games/idgames/idstuff/doom3/linux/doom3-linux-1.1.1286-demo.x86.run",
};
int const MirrorCount = sizeof(Mirrors) / sizeof(Mirrors[0]);
double const RunSize = 485257318.0;
char const RunSha256[] = "b42260fd08feb13c2f035a3746f8c1e3472151f0f781b8a2d1da231dae818083";
long const RunArchiveOffset = 8766;	// the gzipped tar after the installer's 373-line shell script
char const Pk4Name[] = "demo/demo00.pk4";
double const Pk4Size = 483535485.0;
char const Pk4Sha256[] = "16d7dfe6b9f7f0765b23169dfab79e927514457b069b9ece9583666f423ec6c1";
char const LicenceName[] = "License.txt";
char const LicenceSha256[] = "2f276b86b241d5f4648634d2d9ace8519efc77fcfbfd611b7ffc0a6adf27208f";

/* --- the Wimp (adapted from OpenTS's port/riscos/desktop.cpp) ----------------------------- */

int TaskHandle = 0;
int IconHandle = -1;
int InfoWindow = -1;
int GameTask = 0;	// the game's task while it runs
bool GameStarting = false;
std::string GameArgs;	// passed on to the game (!Run's arguments)

char const AppSprite[] = "!dhewm3";
char const AppName[] = "dhewm3";
char const AppPurpose[] = "Doom 3 engine";
char const AppAuthor[] = "id Software; dhewm3 team";
char const HomePage[] = "https://davidsharp.com/riscos/doom3/";
int const InfoLinkIcon = 5;	// the Website field in the Info window: click to open HomePage

bool Swi(int swi, _kernel_swi_regs & regs)
{
	_kernel_oserror * error = _kernel_swi(swi, &regs, &regs);
	if (error != nullptr) {
		fprintf(stderr, "launcher: SWI &%X: %s\n", swi, error->errmess);
		return false;
	}
	return true;
}

struct Icon {
	int x0, y0, x1, y1;
	unsigned flags;
	union {
		char text[12];
		struct {
			char const * buffer;
			char const * validation;
			int length;
		} ind;
	} data;
};

void Plain_Text(Icon & icon, int x0, int y0, int x1, int y1, unsigned flags, char const * text)
{
	icon.x0 = x0; icon.y0 = y0; icon.x1 = x1; icon.y1 = y1;
	icon.flags = flags;
	memset(icon.data.text, 0, sizeof(icon.data.text));
	strncpy(icon.data.text, text, sizeof(icon.data.text));
}

void Indirected(Icon & icon, int x0, int y0, int x1, int y1, unsigned flags, char const * text, char const * valid)
{
	icon.x0 = x0; icon.y0 = y0; icon.x1 = x1; icon.y1 = y1;
	icon.flags = flags;
	icon.data.ind.buffer = text;
	icon.data.ind.validation = valid;
	icon.data.ind.length = (int)strlen(text) + 1;
}

struct WindowBlock {
	int visible[4];
	int scroll[2];
	int behind;
	unsigned flags;
	unsigned char colours[8];
	int extent[4];
	unsigned title_flags;
	unsigned button_type;
	int sprite_area;
	short min_w, min_h;
	struct {
		char const * buffer;
		char const * validation;
		int length;
	} title;
	int icon_count;
};

// "About this program", as Edit's progInfo: labels beside sunken fields.
void Create_Info_Window(void)
{
	static char version[64];
	snprintf(version, sizeof(version), "%s (%s)", LAUNCHER_VERSION, __DATE__);
	static struct {
		WindowBlock w;
		Icon icons[12];
	} block;
	static char const title[] = "About this program";
	static char const field_valid[] = "R2";
	memset(&block, 0, sizeof(block));
	block.w.visible[0] = 392; block.w.visible[1] = 628;
	block.w.visible[2] = 392 + 668; block.w.visible[3] = 628 + 368;
	block.w.behind = -1;
	block.w.flags = 0x84000012;
	unsigned char const colours[8] = {7, 2, 7, 1, 12, 14, 12, 0};
	memcpy(block.w.colours, colours, sizeof(colours));
	block.w.extent[1] = -368;
	block.w.extent[2] = 668;
	block.w.title_flags = 0x0000013D;
	block.w.sprite_area = 1;
	block.w.title.buffer = title;
	block.w.title.validation = (char const *)-1;
	block.w.title.length = sizeof(title);
	char const * labels[6] = {"Name", "Purpose", "Author", "Ported by", "Version", "Website"};
	char const * values[6] = {AppName, AppPurpose, AppAuthor, "David Sharp", version,
		HomePage + strlen("https://")};
	for (int row = 0; row < 6; row++) {
		int const top = -4 - 60 * row;
		// the Website field is a link: dark blue text, and a click (button type 3) reports it
		unsigned const flags = row == InfoLinkIcon ? 0x1800313D : 0x1700613D;
		Indirected(block.icons[row], 184, top - 52, 660, top, flags, values[row], field_valid);
		Plain_Text(block.icons[6 + row], 8, top - 48, 184, top - 8, 0x17000211, labels[row]);
	}
	block.w.icon_count = 12;
	_kernel_swi_regs regs;
	regs.r[1] = (int)&block;
	if (Swi(Wimp_CreateWindow, regs)) {
		InfoWindow = regs.r[0];
	}
}

template <int Items> struct MenuBlock {
	char title[12];
	unsigned char colours[4];
	int width, height, gap;
	struct {
		unsigned flags;
		int submenu;
		unsigned icon_flags;
		char text[12];
	} items[Items];
};

enum { MenuInfo, MenuHelp, MenuShadows, MenuFullScreen, MenuWindowSize, MenuQuit, MenuItems };
MenuBlock<MenuItems> Menu;

// The window sizes on the Window size submenu (the game's r_customWidth x r_customHeight). Sizes
// bigger than the desktop are shaded. Full screen keeps the desktop's own screen mode
// (r_fullscreenDesktop 1), so the size applies only to the window.
struct WindowSize { int width, height; };
WindowSize const WindowSizes[] = {
	{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1600, 900}, {1920, 1080}
};
int const WindowSizeCount = sizeof(WindowSizes) / sizeof(WindowSizes[0]);
MenuBlock<WindowSizeCount> SizeMenu;

// Shadows (r_shadows) follow the system variable dhewm3$Shadows, "on" or "off": the game reads
// it while it runs (sys/events.cpp), and its own icon bar menu has the same Shadows item (SDL's
// SDL_RISCOS_MENU_OPTIONS, set in Game). Off by default on a Pi 4 (V3DRender), where they cost
// about a third of each frame; on elsewhere. Full screen (dhewm3$FullScreen, "on" or "off") and
// the window size (dhewm3$WindowSize, "<width>x<height>") are passed to the game when it starts;
// Alt+Return or the game's own settings change them only until it quits. The choices are kept
// in Choices:dhewm3.Choices.
bool Shadows_On(void);
bool Full_Screen_On(void);
WindowSize Window_Size(void);

template <int Items> void Init_Menu(MenuBlock<Items> & menu, char const * title, char const * const * names, int width)
{
	memset(&menu, 0, sizeof(menu));
	strncpy(menu.title, title, sizeof(menu.title));
	menu.colours[0] = 7; menu.colours[1] = 2; menu.colours[2] = 7; menu.colours[3] = 0;
	menu.width = width;
	menu.height = 44;
	for (int i = 0; i < Items; i++) {
		menu.items[i].submenu = -1;
		menu.items[i].icon_flags = 0x07000021;
		strncpy(menu.items[i].text, names[i], sizeof(menu.items[i].text));
	}
	menu.items[Items - 1].flags = 0x80;	// the last item
}

void Build_Menu(void)
{
	char const * names[MenuItems] = {"Info", "Help", "Shadows", "Full screen", "Window size", "Quit"};
	Init_Menu(Menu, AppName, names, 256);
	Menu.items[MenuInfo].submenu = InfoWindow;
	Menu.items[MenuWindowSize].submenu = (int)&SizeMenu;
	Menu.items[MenuHelp].flags = 2;		// dotted lines around the settings
	Menu.items[MenuWindowSize].flags = 2;
	static char size_names[WindowSizeCount][12];
	char const * sizes[WindowSizeCount];
	for (int i = 0; i < WindowSizeCount; i++) {
		snprintf(size_names[i], sizeof(size_names[i]), "%d x %d", WindowSizes[i].width, WindowSizes[i].height);
		sizes[i] = size_names[i];
	}
	Init_Menu(SizeMenu, "Window size", sizes, 256);
}

// The desktop's size in pixels (0 x 0 if it can't be read)
WindowSize Desktop_Size(void)
{
	int size[3];
	static int const vars[] = {11, 12, -1};	// XWindLimit, YWindLimit
	_kernel_swi_regs regs;
	regs.r[0] = (int)vars;
	regs.r[1] = (int)size;
	if (_kernel_swi(OS_ReadVduVariables, &regs, &regs) != nullptr) {
		return {0, 0};
	}
	return {size[0] + 1, size[1] + 1};
}

void Set_Tick(unsigned & flags, bool on)
{
	flags = (flags & ~1u) | (on ? 1 : 0);
}

void Menu_Ticks(void)
{
	Set_Tick(Menu.items[MenuShadows].flags, Shadows_On());
	Set_Tick(Menu.items[MenuFullScreen].flags, Full_Screen_On());
	WindowSize const now = Window_Size();
	WindowSize const desktop = Desktop_Size();
	for (int i = 0; i < WindowSizeCount; i++) {
		WindowSize const & size = WindowSizes[i];
		Set_Tick(SizeMenu.items[i].flags, size.width == now.width && size.height == now.height);
		bool const too_big = desktop.width > 0 && (size.width > desktop.width || size.height > desktop.height);
		SizeMenu.items[i].icon_flags = (SizeMenu.items[i].icon_flags & ~(1u << 22)) | (too_big ? 1u << 22 : 0);
	}
}

void Open_Menu(int mouse_x)
{
	Menu_Ticks();
	_kernel_swi_regs regs;
	regs.r[1] = (int)&Menu;
	regs.r[2] = mouse_x - 128;
	regs.r[3] = 96 + MenuItems * 44 + 2 * 24;	// two dotted lines
	Swi(Wimp_CreateMenu, regs);
}

void Put_Icon_On_Bar(void)
{
	struct {
		int window;
		Icon icon;
	} block;
	block.window = -1;
	Plain_Text(block.icon, 0, 0, 68, 68, 0x1700301A, AppSprite);
	_kernel_swi_regs regs;
	regs.r[0] = 0;
	regs.r[1] = (int)&block;
	if (Swi(Wimp_CreateIcon, regs)) {
		IconHandle = regs.r[0];
	}
}

void Remove_Icon(void)
{
	if (IconHandle < 0) {
		return;
	}
	int block[2] = {-2, IconHandle};
	_kernel_swi_regs regs;
	regs.r[1] = (int)block;
	Swi(Wimp_DeleteIcon, regs);
	IconHandle = -1;
}

/* Around Wimp_Poll the OS's default handlers are in, not UnixLib's (as in OpenTS: another
   task's error or an event could otherwise run UnixLib's handler with this task paged out). */
struct HandlerType { int Address, Workspace, Buffer; };
int const Swapped_Handlers[] = {1, 2, 3, 4, 6, 7, 9, 10};
int const Swapped_Count = sizeof(Swapped_Handlers) / sizeof(Swapped_Handlers[0]);

HandlerType Set_Handler(int number, HandlerType const & handler)
{
	_kernel_swi_regs regs;
	regs.r[0] = number;
	regs.r[1] = handler.Address;
	regs.r[2] = handler.Workspace;
	regs.r[3] = handler.Buffer;
	_kernel_swi(OS_ChangeEnvironment, &regs, &regs);
	HandlerType previous = {regs.r[1], regs.r[2], regs.r[3]};
	return previous;
}

void Use_Default_Handlers(HandlerType saved[])
{
	for (int i = 0; i < Swapped_Count; i++) {
		_kernel_swi_regs regs;
		regs.r[0] = Swapped_Handlers[i];
		_kernel_swi(OS_ReadDefaultHandler, &regs, &regs);
		HandlerType handler = {regs.r[1], regs.r[2], regs.r[3]};
		saved[i] = Set_Handler(Swapped_Handlers[i], handler);
	}
}

void Use_Own_Handlers(HandlerType const saved[])
{
	for (int i = 0; i < Swapped_Count; i++) {
		Set_Handler(Swapped_Handlers[i], saved[i]);
	}
}

unsigned Now(void)
{
	_kernel_swi_regs regs;
	_kernel_swi(OS_ReadMonotonicTime, &regs, &regs);
	return (unsigned)regs.r[0];
}

std::string Os_Variable(char const * name)
{
	char buf[512];
	_kernel_swi_regs regs;
	regs.r[0] = (int)name;
	regs.r[1] = (int)buf;
	regs.r[2] = sizeof(buf) - 1;
	regs.r[3] = 0;
	regs.r[4] = 3;
	if (_kernel_swi(OS_ReadVarVal, &regs, &regs) != nullptr) {
		return "";
	}
	buf[regs.r[2]] = '\0';
	return buf;
}

void Oscli(std::string const & command)
{
	_kernel_swi_regs regs;
	regs.r[0] = (int)command.c_str();
	Swi(OS_CLI, regs);
}

void Open_Help(void)
{
	Oscli("Filer_Run " + Os_Variable("dhewm3$Dir") + ".!Help");
}

/* --- files: Unix names under the application directory (UnixLib translates them) -------- */

std::string App_Path(char const * relative)
{
	return std::string("/<dhewm3$Dir>/") + relative;
}

double File_Size(char const * relative)
{
	struct stat st;
	if (stat(App_Path(relative).c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
		return -1;
	}
	return (double)st.st_size;
}

bool Has_Game_Data(void)
{
	return File_Size(Pk4Name) == Pk4Size || File_Size("base/pak000.pk4") > 0;
}

// Free space on the disc holding !dhewm3, in bytes (-1: unknown). dhewm3$TestFree (MB) pretends.
double Free_Space(void)
{
	std::string test = Os_Variable("dhewm3$TestFree");
	if (!test.empty()) {
		return atof(test.c_str()) * 1024 * 1024;
	}
	std::string where = Os_Variable("dhewm3$Dir");
	_kernel_swi_regs regs;
	regs.r[0] = 55;
	regs.r[1] = (int)where.c_str();
	if (_kernel_swi(OS_FSControl, &regs, &regs) == nullptr) {
		return (double)(unsigned)regs.r[0] + (double)(unsigned)regs.r[1] * 4294967296.0;
	}
	regs.r[0] = 49;
	regs.r[1] = (int)where.c_str();
	if (_kernel_swi(OS_FSControl, &regs, &regs) == nullptr) {
		return (double)(unsigned)regs.r[0];
	}
	return -1;
}

std::string Megabytes(double bytes)
{
	char buf[32];
	snprintf(buf, sizeof(buf), "%.0f MB", bytes / 1e6);
	return buf;
}

/* --- the message window, with buttons and an optional progress bar (after OpenTS's) ------- */

enum Action { ACT_CLOSE, ACT_DOWNLOAD, ACT_CANCEL_JOB, ACT_ACCEPT, ACT_DECLINE, ACT_PLAY, ACT_HELP, ACT_LICENCE };

int const MessageWidth = 1120;
int const MaxLines = 12;
int const MaxButtons = 3;
int MessageWindow = -1;
char MessageLines[MaxLines][100];
char ButtonText[MaxButtons][24];
Action ButtonAction[MaxButtons];
int ButtonCount = 0;
char SpriteName[16];
int StatusIcon = -1;	// the status line, under the text
int BarIcon = -1;	// the progress bar inside its trough
int TroughIcon = -1;
int TroughBox[4];
char StatusText[100];

void Close_Message(void)
{
	if (MessageWindow < 0) {
		return;
	}
	int block[1] = {MessageWindow};
	_kernel_swi_regs regs;
	regs.r[1] = (int)block;
	Swi(Wimp_DeleteWindow, regs);
	MessageWindow = -1;
	StatusIcon = BarIcon = TroughIcon = -1;
}

int Wrap(std::string const & text, size_t width)
{
	int lines = 0;
	size_t pos = 0;
	while (pos < text.size() && lines < MaxLines) {
		size_t end = text.size();
		size_t nl = text.find('\n', pos);
		if (nl != std::string::npos && nl - pos <= width) {
			end = nl;
		} else if (end - pos > width) {
			end = text.rfind(' ', pos + width);
			if (end == std::string::npos || end <= pos) {
				end = pos + width;
			}
		}
		snprintf(MessageLines[lines++], sizeof(MessageLines[0]), "%s", text.substr(pos, end - pos).c_str());
		pos = end;
		while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\n')) {
			if (text[pos++] == '\n') {
				break;
			}
		}
	}
	return lines;
}

bool Wimp_Has_Sprite(char const * name)
{
	_kernel_swi_regs regs;
	regs.r[0] = 40;
	regs.r[2] = (int)name;
	return _kernel_swi(Wimp_SpriteOp, &regs, &regs) == nullptr;
}

struct Button {
	char const * text;
	Action action;
};

void Show_Message(std::string const & text, bool error, std::vector<Button> const & buttons, bool progress = false)
{
	Close_Message();
	fprintf(stderr, "launcher: message: %s\n", text.c_str());
	int lines = Wrap(text, 58);
	snprintf(SpriteName, sizeof(SpriteName), "%s", error ? "error" : "information");
	bool sprite = Wimp_Has_Sprite(SpriteName);
	int text_x = sprite ? 128 : 32;
	int text_bottom = -32 - 44 * (lines > 2 ? lines : 2);
	int bar_top = text_bottom - 16;
	int button_y = progress ? bar_top - 44 - 16 - 48 - 28 : text_bottom - 28;
	int height = -button_y + 68 + 28;

	static struct {
		WindowBlock w;
		Icon icons[3 + MaxButtons + MaxLines + 1];
	} block;
	memset(&block, 0, sizeof(block));
	block.w.behind = -1;
	block.w.flags = 0x84000012;
	unsigned char const colours[8] = {7, 2, 7, 1, 12, 14, 12, 0};
	memcpy(block.w.colours, colours, sizeof(colours));
	block.w.extent[1] = -height;
	block.w.extent[2] = MessageWidth;
	block.w.title_flags = 0x0000013D;
	block.w.sprite_area = 1;
	block.w.title.buffer = AppName;
	block.w.title.validation = (char const *)-1;
	block.w.title.length = sizeof(AppName);

	static char const default_valid[] = "R6,3";
	static char const plain_valid[] = "R5,3";
	ButtonCount = buttons.size() < (size_t)MaxButtons ? (int)buttons.size() : MaxButtons;
	int right = MessageWidth - 32;
	int widths[MaxButtons];
	for (int b = 0; b < ButtonCount; b++) {
		snprintf(ButtonText[b], sizeof(ButtonText[b]), "%s", buttons[b].text);
		ButtonAction[b] = buttons[b].action;
		widths[b] = (int)strlen(ButtonText[b]) * 16 + 64;
		if (widths[b] < 200) {
			widths[b] = 200;
		}
	}
	for (int b = ButtonCount - 1; b >= 0; b--) {
		Indirected(block.icons[b], right - widths[b], button_y - 68, right, button_y, 0x1700313D, ButtonText[b],
			b == ButtonCount - 1 ? default_valid : plain_valid);
		right -= widths[b] + 24;
	}
	int n = ButtonCount;
	for (int i = 0; i < lines; i++) {
		int top = -32 - 44 * i;
		Indirected(block.icons[n++], text_x, top - 44, MessageWidth - 32, top, 0x07000111, MessageLines[i],
			(char const *)-1);
		block.icons[n - 1].data.ind.length = sizeof(MessageLines[i]);
	}
	if (sprite) {
		Indirected(block.icons[n++], 32, -32 - 76, 32 + 76, -32, 0x1700011A, SpriteName, (char const *)1);
		block.icons[n - 1].data.ind.length = (int)strlen(SpriteName) + 1;
	}
	if (progress) {
		// the trough: a sunken white box; the bar: a filled green box inside it, resized as it goes
		TroughBox[0] = text_x; TroughBox[1] = bar_top - 44; TroughBox[2] = MessageWidth - 32; TroughBox[3] = bar_top;
		TroughIcon = n;
		static char const trough_valid[] = "R2";
		static char const empty[] = "";
		Indirected(block.icons[n++], TroughBox[0], TroughBox[1], TroughBox[2], TroughBox[3], 0x0700013D, empty,
			trough_valid);
		BarIcon = n;
		Plain_Text(block.icons[n++], TroughBox[0] + 4, TroughBox[1] + 4, TroughBox[0] + 4, TroughBox[3] - 4,
			0xA0000020, "");
		StatusIcon = n;
		StatusText[0] = '\0';
		Indirected(block.icons[n++], text_x, TroughBox[1] - 16 - 48, MessageWidth - 32, TroughBox[1] - 16, 0x07000111,
			StatusText, (char const *)-1);
		block.icons[n - 1].data.ind.length = sizeof(StatusText);
	}
	block.w.icon_count = n;

	_kernel_swi_regs regs;
	regs.r[1] = (int)&block;
	if (!Swi(Wimp_CreateWindow, regs)) {
		return;
	}
	MessageWindow = regs.r[0];

	int size[4];
	static int const vars[] = {4, 5, 11, 12, -1};
	regs.r[0] = (int)vars;
	regs.r[1] = (int)size;
	int screen_w = 1600, screen_h = 1200;
	if (_kernel_swi(OS_ReadVduVariables, &regs, &regs) == nullptr) {
		screen_w = (size[2] + 1) << size[0];
		screen_h = (size[3] + 1) << size[1];
	}
	int open[8] = {MessageWindow, (screen_w - MessageWidth) / 2, (screen_h - height) / 2, 0, 0, 0, 0, -1};
	open[3] = open[1] + MessageWidth;
	open[4] = open[2] + height;
	regs.r[1] = (int)open;
	Swi(Wimp_OpenWindow, regs);
	regs.r[0] = MessageWindow;
	regs.r[1] = -1;
	regs.r[2] = 0;
	regs.r[3] = 0;
	regs.r[4] = 1 << 25;
	regs.r[5] = -1;
	Swi(Wimp_SetCaretPosition, regs);
}

void Tell(std::string const & text, bool error)
{
	Show_Message(text, error, {{"OK", ACT_CLOSE}});
}

// Opens HomePage in a web browser (riscos-kb lesson 2026-11-02): the URI
// module if it's loaded; else the URL broadcast to a running browser; if that comes back
// unclaimed, the URLOpen_https alias a browser sets when the Filer sees it (URL_Not_Taken).
int const Message_URL = 0x4AF80;
void Open_Home_Page(void)
{
	_kernel_swi_regs regs;
	regs.r[0] = 0;
	regs.r[1] = (int)HomePage;
	regs.r[2] = TaskHandle;
	if (_kernel_swi(0x4E381, &regs, &regs) == nullptr) {	// URI_Dispatch
		return;
	}
	int message[64];
	memset(message, 0, sizeof(message));
	strcpy((char *)&message[5], HomePage);
	message[0] = (20 + (int)strlen(HomePage) + 1 + 3) & ~3;
	message[4] = Message_URL;
	regs.r[0] = 18;	// User_Message_Recorded
	regs.r[1] = (int)message;
	regs.r[2] = 0;	// to every task
	Swi(Wimp_SendMessage, regs);
}

void URL_Not_Taken(void)
{
	fprintf(stderr, "launcher: no browser took the URL message\n");
	if (!Os_Variable("Alias$URLOpen_https").empty()) {
		_kernel_swi_regs regs;
		std::string const command = std::string("URLOpen_https ") + HomePage;
		regs.r[0] = (int)command.c_str();
		if (Swi(Wimp_StartTask, regs)) {
			return;
		}
	}
	Tell(std::string("No web browser is running or known to the Filer. The home page is ") + HomePage + ".", false);
}

// The status line and bar: fraction 0..1 (or < 0 to leave the bar).
void Show_Progress(std::string const & text, double fraction)
{
	if (MessageWindow < 0 || StatusIcon < 0) {
		return;
	}
	_kernel_swi_regs regs;
	if (strcmp(StatusText, text.c_str()) != 0) {
		snprintf(StatusText, sizeof(StatusText), "%s", text.c_str());
		int set[4] = {MessageWindow, StatusIcon, 0, 0};
		regs.r[1] = (int)set;
		Swi(Wimp_SetIconState, regs);
	}
	if (fraction >= 0) {
		if (fraction > 1) {
			fraction = 1;
		}
		static int last_x1 = -1;
		int inner = TroughBox[2] - TroughBox[0] - 8;
		int x1 = TroughBox[0] + 4 + (int)(inner * fraction);
		if (x1 != last_x1) {
			last_x1 = x1;
			regs.r[0] = MessageWindow;
			regs.r[1] = BarIcon;
			regs.r[2] = TroughBox[0] + 4;
			regs.r[3] = TroughBox[1] + 4;
			regs.r[4] = x1;
			regs.r[5] = TroughBox[3] - 4;
			Swi(Wimp_ResizeIcon, regs);
			regs.r[0] = MessageWindow;
			regs.r[1] = TroughBox[0];
			regs.r[2] = TroughBox[1];
			regs.r[3] = TroughBox[2];
			regs.r[4] = TroughBox[3];
			Swi(Wimp_ForceRedraw, regs);
		}
	}
}

/* --- the job: download, check, licence, install ------------------------------------------- */

enum Stage { IDLE, CONNECTING, HEADERS, BODY, HASHING, LICENCE_EXTRACT, LICENCE_WAIT, INSTALLING };
Stage JobStage = IDLE;

struct JobState {
	int mirror = 0;
	int fd = -1;
	unsigned started = 0;	// centiseconds: connect timeout, speed
	std::string host, path;
	std::string header;
	double length = 0, received = 0;
	int redirects = 0;
	FILE * out = nullptr;
	Sha256 sha {};
	// hashing a dropped file, and the archive
	FILE * in = nullptr;
	double done = 0;
	z_stream z {};
	bool z_open = false;
	// tar
	unsigned char hdr[512] {};
	size_t hdr_have = 0;
	double entry_left = 0, pad_left = 0;
	FILE * entry_out = nullptr;
	int entry_kind = 0;	// 0 skip, 1 licence, 2 pk4
	Sha256 entry_sha {};
	bool got_licence = false, got_pk4 = false;
} Job;

/* Files with 1 MB buffers: SDFS on a Pi is slow with UnixLib's default 4 KB writes (the
   install ran at under 1 MB/s). Each role has its own buffer, kept for the next job. */
enum { BUF_OUT, BUF_IN, BUF_ENTRY, BUF_ROLES };
FILE * Open_Big(std::string const & path, char const * mode, int role)
{
	static char * buffers[BUF_ROLES];
	size_t const size = 1024 * 1024;
	FILE * f = fopen(path.c_str(), mode);
	if (f != nullptr) {
		if (buffers[role] == nullptr) {
			buffers[role] = (char *)malloc(size);
		}
		if (buffers[role] != nullptr) {
			setvbuf(f, buffers[role], _IOFBF, size);
		}
	}
	return f;
}

std::string Run_File(void) { return App_Path("download/") + DemoLeaf; }
std::string Pk4_Part(void) { return App_Path("demo/demo00.pk4.part"); }

void Close_Job_Files(void)
{
	if (Job.fd >= 0) { close(Job.fd); Job.fd = -1; }
	if (Job.out) { fclose(Job.out); Job.out = nullptr; }
	if (Job.in) { fclose(Job.in); Job.in = nullptr; }
	if (Job.entry_out) { fclose(Job.entry_out); Job.entry_out = nullptr; }
	if (Job.z_open) { inflateEnd(&Job.z); Job.z_open = false; }
}

// Stops the job, leaving nothing half-made behind (and the installer too if remove_run).
void Abandon(bool remove_run)
{
	Close_Job_Files();
	remove(Pk4_Part().c_str());
	if (remove_run) {
		remove(Run_File().c_str());
		rmdir(App_Path("download").c_str());
		remove(App_Path("demo/License.txt").c_str());
	}
	JobStage = IDLE;
}

void Fail(std::string const & why, bool remove_run)
{
	Abandon(remove_run);
	Tell(why, true);
}

bool Parse_Url(std::string const & url, std::string & host, std::string & path)
{
	if (url.compare(0, 7, "http://") != 0) {
		return false;
	}
	size_t slash = url.find('/', 7);
	host = url.substr(7, slash == std::string::npos ? std::string::npos : slash - 7);
	path = slash == std::string::npos ? "/" : url.substr(slash);
	return !host.empty();
}

void Next_Mirror(std::string const & why);

void Connect(std::string const & url)
{
	if (!Parse_Url(url, Job.host, Job.path)) {
		Next_Mirror("not an http:// address: " + url);
		return;
	}
	Show_Progress("Looking up " + Job.host + "...", 0);
	struct hostent * he = gethostbyname(Job.host.c_str());	// (blocks briefly)
	if (he == nullptr || he->h_addrtype != AF_INET) {
		Next_Mirror("can't find " + Job.host);
		return;
	}
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(80);
	memcpy(&sa.sin_addr, he->h_addr_list[0], 4);
	Job.fd = socket(AF_INET, SOCK_STREAM, 0);
	if (Job.fd < 0) {
		Next_Mirror("no socket");
		return;
	}
	// RISC OS's stack gives a small receive buffer (so a small TCP window): over ~30 ms to a
	// mirror that held a Pi 4 to about 0.7 MB/s. Ask for the biggest it allows.
	for (int size = 1024 * 1024; size >= 32 * 1024; size /= 2) {
		if (setsockopt(Job.fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size)) == 0) {
			fprintf(stderr, "launcher: receive buffer %d KB\n", size / 1024);
			break;
		}
	}
	int on = 1;
	ioctl(Job.fd, FIONBIO, &on);
	if (connect(Job.fd, (struct sockaddr *)&sa, sizeof(sa)) != 0 && errno != EINPROGRESS && errno != EALREADY) {
		Next_Mirror("can't connect to " + Job.host + ": " + strerror(errno));
		return;
	}
	Job.started = Now();
	Job.header.clear();
	JobStage = CONNECTING;
	Show_Progress("Connecting to " + Job.host + "...", 0);
}

void Next_Mirror(std::string const & why)
{
	fprintf(stderr, "launcher: mirror %d: %s\n", Job.mirror, why.c_str());
	if (Job.fd >= 0) { close(Job.fd); Job.fd = -1; }
	if (Job.out) { fclose(Job.out); Job.out = nullptr; }
	Job.mirror++;
	if (Job.mirror >= MirrorCount) {
		Fail("The demo couldn't be downloaded (" + why + "). Check the network, then click the icon to try again. "
			"!Help says how to install it by hand.", true);
		return;
	}
	Job.redirects = 0;
	Connect(Mirrors[Job.mirror]);
}

void Start_Download(void)
{
	double free_space = Free_Space();
	double needed = RunSize + Pk4Size + 20e6;
	if (free_space >= 0 && free_space < needed) {
		Tell("There isn't room for the demo on the disc that holds !dhewm3: it needs " + Megabytes(needed)
			+ " while it's downloaded and installed (" + Megabytes(Pk4Size) + " after), and " + Megabytes(free_space)
			+ " is free.", true);
		return;
	}
	mkdir(App_Path("download").c_str(), 0755);
	Job = JobState();
	Show_Message("Downloading the Doom 3 demo (id Software's Linux installer, " + Megabytes(RunSize)
		+ ") from a mirror of id's FTP site.", false, {{"Cancel", ACT_CANCEL_JOB}}, true);
	Connect(Mirrors[0]);
}

std::string Speed_Text(void)
{
	double secs = (Now() - Job.started) / 100.0;
	char buf[100];
	if (secs < 1) {
		snprintf(buf, sizeof(buf), "%s of %s", Megabytes(Job.received).c_str(), Megabytes(RunSize).c_str());
	} else {
		snprintf(buf, sizeof(buf), "%s of %s from %s, %.1f MB/s", Megabytes(Job.received).c_str(),
			Megabytes(RunSize).c_str(), Job.host.c_str(), Job.received / 1e6 / secs);
	}
	return buf;
}

void Begin_Archive(void);

void Download_Finished(void)
{
	fclose(Job.out);
	Job.out = nullptr;
	close(Job.fd);
	Job.fd = -1;
	char hex[65];
	Sha256_Hex(Job.sha, hex);
	fprintf(stderr, "launcher: downloaded %.0f bytes, sha256 %s\n", Job.received, hex);
	if (Job.received != RunSize || strcmp(hex, RunSha256) != 0) {
		Next_Mirror("the download wasn't the file expected (its SHA-256 didn't match)");
		if (JobStage != IDLE) {
			Show_Progress("That copy was damaged: trying another mirror", 0);
		}
		return;
	}
	Begin_Archive();
}

// One null event's worth of downloading: up to 5 cs of reading.
void Download_Tick(void)
{
	if (JobStage == CONNECTING) {
		fd_set w;
		FD_ZERO(&w);
		FD_SET(Job.fd, &w);
		struct timeval tv = {0, 0};
		if (select(Job.fd + 1, nullptr, &w, nullptr, &tv) > 0) {
			int err = 0;
			socklen_t len = sizeof(err);
			getsockopt(Job.fd, SOL_SOCKET, SO_ERROR, &err, &len);
			if (err != 0) {
				Next_Mirror("can't connect to " + Job.host + ": " + strerror(err));
				return;
			}
			std::string request = "GET " + Job.path + " HTTP/1.1\r\nHost: " + Job.host
				+ "\r\nUser-Agent: dhewm3-riscos-launcher\r\nAccept: */*\r\nConnection: close\r\n\r\n";
			if (send(Job.fd, request.data(), request.size(), 0) != (ssize_t)request.size()) {
				Next_Mirror("couldn't send the request to " + Job.host);
				return;
			}
			JobStage = HEADERS;
			Job.started = Now();
			Show_Progress("Asking " + Job.host + " for the file...", 0);
		} else if (Now() - Job.started > 2000) {
			Next_Mirror(Job.host + " didn't answer");
		}
		return;
	}
	static char buf[64 * 1024];
	unsigned until = Now() + 5;
	while ((int)(until - Now()) > 0) {
		ssize_t n = recv(Job.fd, buf, sizeof(buf), 0);
		if (n < 0) {
			if (errno == EWOULDBLOCK || errno == EAGAIN) {
				if (Now() - Job.started > 3000 && Job.received == 0) {
					Next_Mirror(Job.host + " stopped answering");
				}
				break;
			}
			Next_Mirror(std::string("the connection failed: ") + strerror(errno));
			return;
		}
		if (n == 0) {	// closed
			if (JobStage == BODY && Job.received == Job.length) {
				Download_Finished();
			} else {
				Next_Mirror(Job.host + " closed the connection early");
			}
			return;
		}
		char const * p = buf;
		size_t left = (size_t)n;
		if (JobStage == HEADERS) {
			Job.header.append(buf, (size_t)n);
			size_t end = Job.header.find("\r\n\r\n");
			if (end == std::string::npos) {
				if (Job.header.size() > 16384) {
					Next_Mirror("a bad answer from " + Job.host);
					return;
				}
				continue;
			}
			std::string head = Job.header.substr(0, end);
			int status = 0;
			sscanf(head.c_str(), "HTTP/%*d.%*d %d", &status);
			fprintf(stderr, "launcher: %s: HTTP %d\n", Job.host.c_str(), status);
			auto field = [&](char const * name) -> std::string {
				std::string lower = head;
				for (auto & c : lower) c = (char)tolower((unsigned char)c);
				std::string key = std::string("\r\n") + name + ":";
				size_t at = lower.find(key);
				if (at == std::string::npos) return "";
				size_t v = at + key.size();
				size_t e = head.find("\r\n", v);
				std::string value = head.substr(v, e == std::string::npos ? std::string::npos : e - v);
				while (!value.empty() && value[0] == ' ') value.erase(0, 1);
				return value;
			};
			if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && Job.redirects < 5) {
				std::string location = field("location");
				close(Job.fd);
				Job.fd = -1;
				Job.redirects++;
				if (location.compare(0, 7, "http://") != 0) {
					Next_Mirror("it moved to " + location + ", which this can't fetch");
					return;
				}
				Connect(location);
				return;
			}
			if (status != 200) {
				char why[64];
				snprintf(why, sizeof(why), "%s answered %d", Job.host.c_str(), status);
				Next_Mirror(why);
				return;
			}
			Job.length = atof(field("content-length").c_str());
			if (Job.length != RunSize) {
				Next_Mirror(Job.host + " offered a file of another size");
				return;
			}
			Job.out = Open_Big(Run_File(), "wb", BUF_OUT);
			if (Job.out == nullptr) {
				Fail("Couldn't write the download in !dhewm3.download (" + std::string(strerror(errno)) + ").", false);
				return;
			}
			Sha256_Init(Job.sha);
			Job.received = 0;
			JobStage = BODY;
			Job.started = Now();
			size_t body = end + 4;
			p = Job.header.data() + body;
			left = Job.header.size() - body;
			if (left > 0) {
				// (a copy: Job.header is cleared below)
				std::string first(p, left);
				Job.header.clear();
				fwrite(first.data(), 1, first.size(), Job.out);
				Sha256_Update(Job.sha, first.data(), first.size());
				Job.received += first.size();
			}
			continue;
		}
		if (fwrite(p, 1, left, Job.out) != left) {
			Fail("Couldn't write the download: the disc may be full.", true);
			return;
		}
		Sha256_Update(Job.sha, p, left);
		Job.received += left;
		if (Job.received >= Job.length) {
			Show_Progress(Speed_Text(), 1);
			Download_Finished();
			return;
		}
	}
	if (JobStage == BODY) {
		Show_Progress(Speed_Text(), Job.received / RunSize);
	}
}

/* A file dropped on the icon: hash it, then install from it as from a download. */
void Start_From_File(std::string const & riscos_path)
{
	Job = JobState();
	// a RISC OS name (its '/'s are the Unix name's dots): UnixLib wants it in Unix form
	char unix_name[1024];
	if (__unixify_std(riscos_path.c_str(), unix_name, sizeof(unix_name), 0) == nullptr) {
		Tell("Couldn't open " + riscos_path + ".", true);
		return;
	}
	Job.in = Open_Big(unix_name, "rb", BUF_IN);
	if (Job.in == nullptr) {
		Tell("Couldn't open " + riscos_path + ".", true);
		return;
	}
	fseek(Job.in, 0, SEEK_END);
	double size = (double)ftell(Job.in);
	fseek(Job.in, 0, SEEK_SET);
	if (size != RunSize) {
		fclose(Job.in);
		Job.in = nullptr;
		Tell("That isn't the Doom 3 demo installer (" + std::string(DemoLeaf) + ", " + Megabytes(RunSize)
			+ "). Click the icon to download it instead.", true);
		return;
	}
	Show_Message("Checking the Doom 3 demo installer...", false, {{"Cancel", ACT_CANCEL_JOB}}, true);
	Sha256_Init(Job.sha);
	Job.done = 0;
	JobStage = HASHING;
}

void Hash_Tick(void)
{
	static unsigned char buf[256 * 1024];
	unsigned until = Now() + 5;
	while ((int)(until - Now()) > 0) {
		size_t n = fread(buf, 1, sizeof(buf), Job.in);
		if (n == 0) {
			char hex[65];
			Sha256_Hex(Job.sha, hex);
			if (strcmp(hex, RunSha256) != 0) {
				Fail("That file isn't an intact copy of the Doom 3 demo installer (its SHA-256 doesn't match).", false);
				return;
			}
			Begin_Archive();	// reads Job.in from the archive's start
			return;
		}
		Sha256_Update(Job.sha, buf, n);
		Job.done += n;
	}
	Show_Progress("Checked " + Megabytes(Job.done) + " of " + Megabytes(RunSize), Job.done / RunSize);
}

/* The archive: gzip, then tar. Only License.txt and demo/demo00.pk4 are taken. */
void Begin_Archive(void)
{
	if (Job.in == nullptr) {
		Job.in = Open_Big(Run_File(), "rb", BUF_IN);
		if (Job.in == nullptr) {
			Fail("Couldn't read the downloaded installer back.", true);
			return;
		}
	}
	fseek(Job.in, RunArchiveOffset, SEEK_SET);
	memset(&Job.z, 0, sizeof(Job.z));
	if (inflateInit2(&Job.z, 16 + MAX_WBITS) != Z_OK) {
		Fail("Couldn't start unpacking the installer.", true);
		return;
	}
	Job.z_open = true;
	Job.hdr_have = 0;
	Job.entry_left = Job.pad_left = 0;
	Job.entry_kind = 0;
	Job.got_licence = Job.got_pk4 = false;
	Job.done = 0;
	mkdir(App_Path("demo").c_str(), 0755);
	JobStage = LICENCE_EXTRACT;
	Show_Message("The download is intact. Unpacking id's licence for the demo...", false, {{"Cancel", ACT_CANCEL_JOB}},
		true);
}

void Set_Type(std::string const & unix_path, int type)
{
	char riscos[512];
	if (__riscosify_std(unix_path.c_str(), 0, riscos, sizeof(riscos), nullptr) == nullptr) {
		return;
	}
	_kernel_swi_regs regs;
	regs.r[0] = 18;
	regs.r[1] = (int)riscos;
	regs.r[2] = type;
	_kernel_swi(OS_File, &regs, &regs);
}

std::string Riscos_Name(std::string const & unix_path)
{
	char riscos[512];
	if (__riscosify_std(unix_path.c_str(), 0, riscos, sizeof(riscos), nullptr) == nullptr) {
		return unix_path;
	}
	return riscos;
}

unsigned Raise_Question_At = 0;	// when to bring the question back in front (0: no need)

void Raise_Question(void)
{
	Raise_Question_At = 0;
	if (MessageWindow < 0) {
		return;
	}
	int state[9];
	state[0] = MessageWindow;
	_kernel_swi_regs regs;
	regs.r[1] = (int)state;
	if (Swi(Wimp_GetWindowState, regs)) {
		state[7] = -1;	// in front
		Swi(Wimp_OpenWindow, regs);
	}
}

void Licence_Ready(void)
{
	Set_Type(App_Path("demo/License.txt"), 0xFFF);
	JobStage = LICENCE_WAIT;
	Show_Message("id Software's licence for the Doom 3 demo is open in your text editor (it is "
		"!dhewm3.demo.License/txt). The demo is installed only if you accept it.\n"
		"Do you accept id's licence?", false,
		{{"Decline", ACT_DECLINE}, {"Show licence", ACT_LICENCE}, {"Accept", ACT_ACCEPT}});
	Oscli("Filer_Run " + Riscos_Name(App_Path("demo/License.txt")));
	Raise_Question_At = Now() + 150;	// the editor opens later, often over the question
}

void Install_Finished(void);

// Feeds unpacked bytes through the tar reader. Returns false to stop (paused or finished).
bool Tar_Feed(unsigned char const * p, size_t n)
{
	while (n > 0) {
		if (Job.entry_left > 0) {
			size_t take = (double)n < Job.entry_left ? n : (size_t)Job.entry_left;
			if (Job.entry_out != nullptr) {
				if (fwrite(p, 1, take, Job.entry_out) != take) {
					Fail("Couldn't write the demo's files: the disc may be full.", true);
					return false;
				}
				Sha256_Update(Job.entry_sha, p, take);
			}
			p += take; n -= take;
			Job.entry_left -= take;
			if (Job.entry_kind == 2) {
				Job.done += take;
			}
			if (Job.entry_left == 0 && Job.entry_kind != 0) {
				char hex[65];
				Sha256_Hex(Job.entry_sha, hex);
				fclose(Job.entry_out);
				Job.entry_out = nullptr;
				if (Job.entry_kind == 1) {
					if (strcmp(hex, LicenceSha256) != 0) {
						Fail("The installer's licence file isn't the one expected.", true);
						return false;
					}
					Job.got_licence = true;
					Job.entry_kind = 0;
					Licence_Ready();
					// the rest of this block is kept for later: 'p, n' are lost, so stop here only
					// at a block boundary (see below)
				} else {
					if (strcmp(hex, Pk4Sha256) != 0) {
						Fail("The demo's data file didn't unpack intact (its SHA-256 doesn't match).", true);
						return false;
					}
					Job.got_pk4 = true;
					Job.entry_kind = 0;
					Install_Finished();
					return false;
				}
			}
			continue;
		}
		if (Job.pad_left > 0) {
			size_t take = (double)n < Job.pad_left ? n : (size_t)Job.pad_left;
			p += take; n -= take;
			Job.pad_left -= take;
			continue;
		}
		size_t take = 512 - Job.hdr_have < n ? 512 - Job.hdr_have : n;
		memcpy(Job.hdr + Job.hdr_have, p, take);
		Job.hdr_have += take; p += take; n -= take;
		if (Job.hdr_have < 512) {
			continue;
		}
		Job.hdr_have = 0;
		if (Job.hdr[0] == 0) {	// the end
			Fail("The installer didn't hold the demo's data file.", true);
			return false;
		}
		char name[257];
		memcpy(name, Job.hdr, 100);
		name[100] = '\0';
		if (memcmp(Job.hdr + 257, "ustar", 5) == 0 && Job.hdr[345]) {
			char prefix[156];
			memcpy(prefix, Job.hdr + 345, 155);
			prefix[155] = '\0';
			std::string full = std::string(prefix) + "/" + name;
			snprintf(name, sizeof(name), "%s", full.c_str());
		}
		char const * leaf = strncmp(name, "./", 2) == 0 ? name + 2 : name;
		char size_text[13];
		memcpy(size_text, Job.hdr + 124, 12);
		size_text[12] = '\0';
		double size = (double)strtoull(size_text, nullptr, 8);
		char kind = (char)Job.hdr[156];
		Job.entry_left = (kind == '0' || kind == 0) ? size : 0;
		Job.pad_left = Job.entry_left > 0 ? (512 - ((unsigned long long)size % 512)) % 512 : 0;
		Job.entry_kind = 0;
		if (Job.entry_left > 0 && strcmp(leaf, LicenceName) == 0 && !Job.got_licence) {
			Job.entry_kind = 1;
			Job.entry_out = Open_Big(App_Path("demo/License.txt"), "wb", BUF_ENTRY);
		} else if (Job.entry_left > 0 && strcmp(leaf, Pk4Name) == 0 && Job.got_licence && JobStage == INSTALLING) {
			if (size != Pk4Size) {
				Fail("The demo's data file in the installer is the wrong size.", true);
				return false;
			}
			Job.entry_kind = 2;
			Job.entry_out = Open_Big(Pk4_Part(), "wb", BUF_ENTRY);
		}
		if (Job.entry_kind != 0) {
			if (Job.entry_out == nullptr) {
				Fail("Couldn't write the demo's files in !dhewm3.demo (" + std::string(strerror(errno)) + ").", true);
				return false;
			}
			Sha256_Init(Job.entry_sha);
		}
	}
	return true;
}

// Bytes unpacked but not yet fed to the tar reader (kept across the licence question).
static unsigned char Unpacked[256 * 1024];
static size_t UnpackedAt = 0, UnpackedEnd = 0;

void Archive_Tick(void)
{
	static unsigned char packed[256 * 1024];
	unsigned until = Now() + 5;
	while ((int)(until - Now()) > 0) {
		if (UnpackedAt < UnpackedEnd) {
			// feed in 512-byte steps, so that stopping for the licence loses nothing
			size_t const most = Job.got_licence ? UnpackedEnd - UnpackedAt : 512;
			size_t step = UnpackedEnd - UnpackedAt < most ? UnpackedEnd - UnpackedAt : most;
			Stage before = JobStage;
			bool go_on = Tar_Feed(Unpacked + UnpackedAt, step);
			UnpackedAt += step;
			if (!go_on || JobStage != before) {
				return;
			}
			continue;
		}
		if (Job.z.avail_in == 0) {
			size_t got = fread(packed, 1, sizeof(packed), Job.in);
			if (got == 0) {
				Fail("The installer ended early.", true);
				return;
			}
			Job.z.next_in = packed;
			Job.z.avail_in = (uInt)got;
		}
		Job.z.next_out = Unpacked;
		Job.z.avail_out = sizeof(Unpacked);
		int r = inflate(&Job.z, Z_NO_FLUSH);
		if (r != Z_OK && r != Z_STREAM_END) {
			Fail("The installer couldn't be unpacked (zlib error).", true);
			return;
		}
		UnpackedAt = 0;
		UnpackedEnd = sizeof(Unpacked) - Job.z.avail_out;
		if (r == Z_STREAM_END && UnpackedEnd == 0) {
			Fail("The installer didn't hold the demo's data file.", true);
			return;
		}
	}
	if (JobStage == INSTALLING) {
		Show_Progress("Installed " + Megabytes(Job.done) + " of " + Megabytes(Pk4Size), Job.done / Pk4Size);
	}
}

void Accept_Licence(void)
{
	JobStage = INSTALLING;
	Job.done = 0;
	Show_Message("Installing the Doom 3 demo's data (demo.demo00/pk4)...", false, {{"Cancel", ACT_CANCEL_JOB}}, true);
}

void Start_Game(void);
void Play(void);

void Install_Finished(void)
{
	Close_Job_Files();
	rename(Pk4_Part().c_str(), App_Path(Pk4Name).c_str());
	remove(Run_File().c_str());
	rmdir(App_Path("download").c_str());
	JobStage = IDLE;
	fprintf(stderr, "launcher: the demo is installed\n");
	if (!Has_Game_Data()) {
		Tell("The demo's data was unpacked but isn't where it should be (!dhewm3.demo.demo00/pk4).", true);
		return;
	}
	Show_Message("The Doom 3 demo is installed. Starting the game...", false, {{"OK", ACT_CLOSE}});
	Play();
}

/* --- the game ---------------------------------------------------------------------------- */

void Start_Game(void)
{
	if (GameTask != 0 || GameStarting) {
		Tell("dhewm3 is already running.", false);
		return;
	}
	WindowSize const size = Window_Size();
	// after Game's own +set r_... (the last one wins), before the caller's arguments
	std::string command = "Run " + Os_Variable("dhewm3$Dir") + ".Game"
		+ " +set r_fullscreen " + (Full_Screen_On() ? "1" : "0")
		+ " +set r_customWidth " + std::to_string(size.width)
		+ " +set r_customHeight " + std::to_string(size.height) + " " + GameArgs;
	fprintf(stderr, "launcher: starting the game: %s\n", command.c_str());
	GameStarting = true;
	_kernel_swi_regs regs;
	regs.r[0] = (int)command.c_str();
	if (!Swi(Wimp_StartTask, regs)) {
		GameStarting = false;
		Tell("The game couldn't be started.", true);
		return;
	}
	GameStarting = false;
	if (regs.r[0] != 0) {
		GameTask = regs.r[0];
	}
	Close_Message();
}

/* --- the Pi 4's GPU memory (V3DRender) for the game ------------------------------------- */
// Doom 3's full game holds about 830 MB of GPU buffers, and even the free demo about 700 MB with
// its full-size textures (about 410 MB with smaller ones). V3DRender before 0.39 has a fixed 256 MB
// buffer area unless V3DRender$Size says otherwise, sized when V3DRender loads; a buffer it
// refuses reaches Mesa as a bad pointer and the game crashes (0.2.3 did this with the demo).
// So before either starts on a Pi, the launcher makes sure the area can reach 1 GB, reloading
// V3DRender if it must, when there's the memory for it and no other program has the GPU open.
// RoMac and RISC OS on Linux don't use V3DRender. See docs/full-game-gpu-buffers.md.
// Even 1 GB isn't enough for full-size textures to be safe: V3DRender 0.37's buffer placement
// leaves gaps, and at ~850 MB some buffers were refused (and then the game can crash). So on a
// Pi the game's normal, specular and diffuse maps are halved (at most 256x256, specular
// 128x128), as Doom 3's own lower quality settings do: ~490 MB at most, tested over five levels
// and in full screen. Set dhewm3$Textures to "full" to keep them full size.
int const FullGameAreaMB = 1024;
int const FullGameFreeMB = 700;	// the game's GPU buffers (~490 MB), its 64 MB slot, and a margin
int const FullTexturesFreeMB = 960;	// with full-size textures (~860 MB)
int const DemoFreeMB = 550;	// the demo with smaller textures (~410 MB of GPU buffers), its slot, a margin
int const DemoFullTexturesFreeMB = 800;	// the demo with full-size textures (~700 MB)

// The texture settings go in a marked block of the game's own autoexec.cfg, which it runs at
// every start (a +exec on its command line would stop it showing its main menu). The block is
// there only while the full game is started on a Pi; the rest of the file is left as it was.
char const AutoexecBegin[] = "// !dhewm3 launcher: begin (rewritten at each start; see !Help)\n";
char const AutoexecEnd[] = "// !dhewm3 launcher: end\n";
char const PiSettings[] = "set image_downSize 1\nset image_downSizeLimit 256\n"
	"set image_downSizeBump 1\nset image_downSizeBumpLimit 256\n"
	"set image_downSizeSpecular 1\nset image_downSizeSpecularLimit 128\n"
	// Ultra, chosen in the game's settings, turns compression off, and dhewm.cfg keeps that
	"set image_useCompression 1\nset image_usePrecompressedTextures 1\n";

void Update_Autoexec(bool pi_settings)
{
	std::string const path = App_Path("home/dhewm3/base/autoexec.cfg");
	std::string old;
	FILE * f = fopen(path.c_str(), "r");
	if (f != nullptr) {
		char buffer[1024];
		size_t n;
		while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0) {
			old.append(buffer, n);
		}
		fclose(f);
	}
	std::string kept = old;
	size_t const begin = kept.find(AutoexecBegin);
	if (begin != std::string::npos) {
		size_t end = kept.find(AutoexecEnd, begin);
		end = end == std::string::npos ? kept.size() : end + strlen(AutoexecEnd);
		kept.erase(begin, end - begin);
	}
	std::string const wanted = pi_settings
		? kept + AutoexecBegin + PiSettings + AutoexecEnd : kept;
	if (wanted == old) {
		return;
	}
	mkdir(App_Path("home").c_str(), 0777);
	mkdir(App_Path("home/dhewm3").c_str(), 0777);
	mkdir(App_Path("home/dhewm3/base").c_str(), 0777);
	f = fopen(path.c_str(), "w");
	if (f == nullptr || fwrite(wanted.data(), 1, wanted.size(), f) != wanted.size()) {
		fprintf(stderr, "launcher: couldn't update %s\n", path.c_str());
	}
	if (f != nullptr) {
		fclose(f);
	}
	fprintf(stderr, "launcher: %s the Pi texture settings in autoexec.cfg\n", pi_settings ? "put" : "took out");
}

// 0.2.6 shows the frame rate by default (com_showFPS 1), but the game writes every saved setting
// into dhewm.cfg, so a copy that had been played before keeps com_showFPS 0. Once only, the
// launcher takes that line out (the full game's and the demo's), so the frame rate shows; after that, the player's choice stays.
// home.dhewm3.ShowFPSDone marks it done.
void Show_FPS_Once(void)
{
	std::string const done = App_Path("home/dhewm3/ShowFPSDone");
	FILE * f = fopen(done.c_str(), "r");
	if (f != nullptr) {
		fclose(f);
		return;
	}
	for (char const * game : { "base", "demo" }) {	// the full game's, and the free demo's
	std::string const path = App_Path((std::string("home/dhewm3/") + game + "/dhewm.cfg").c_str());
	std::string old, kept;
	f = fopen(path.c_str(), "r");
	if (f != nullptr) {
		char line[1024];
		while (fgets(line, sizeof(line), f) != nullptr) {
			old += line;
			if (strncmp(line, "seta com_showFPS ", 17) != 0) {
				kept += line;
			}
		}
		fclose(f);
		if (kept != old) {
			f = fopen(path.c_str(), "w");
			if (f == nullptr || fwrite(kept.data(), 1, kept.size(), f) != kept.size()) {
				fprintf(stderr, "launcher: couldn't update %s\n", path.c_str());
			} else {
				fprintf(stderr, "launcher: took com_showFPS out of %s's dhewm.cfg (once), so the frame rate shows\n", game);
			}
			if (f != nullptr) {
				fclose(f);
			}
		}
	}
	}
	mkdir(App_Path("home").c_str(), 0777);
	mkdir(App_Path("home/dhewm3").c_str(), 0777);
	f = fopen(done.c_str(), "w");
	if (f != nullptr) {
		fputs("!dhewm3's launcher took com_showFPS out of dhewm.cfg once, so the frame rate shows (0.2.6).\n"
			"While this file is here it won't do it again.\n", f);
		fclose(f);
	}
}

bool V3DRender_Loaded(void)
{
	_kernel_swi_regs regs;
	regs.r[0] = 18;	// OS_Module 18: look up a module by name
	regs.r[1] = (int)"V3DRender";
	return _kernel_swi(OS_Module, &regs, &regs) == nullptr;
}

// V3DRender's version in hundredths (0.61: 61), from its module help string (-1: not loaded or
// unreadable)
int V3DRender_Version(void)
{
	_kernel_swi_regs regs;
	regs.r[0] = 18;	// OS_Module 18: r3 is the module's base
	regs.r[1] = (int)"V3DRender";
	if (_kernel_swi(OS_Module, &regs, &regs) != nullptr) {
		return -1;
	}
	char const * base = (char const *)regs.r[3];
	int const help = *(int const *)(base + 0x14);
	if (help == 0) {
		return -1;
	}
	char const * text = base + help;	// "V3DRender\t0.61 (13 Dec 2026) ..."
	while (*text >= ' ') {
		text++;
	}
	while (*text != 0 && (*text < '0' || *text > '9')) {
		text++;
	}
	int major = 0, minor = 0;
	if (sscanf(text, "%d.%d", &major, &minor) != 2) {
		return -1;
	}
	return major * 100 + minor;
}

bool Oscli_Ok(std::string const & command);

std::string SavedChoices;	// what Choices:dhewm3.Choices holds ("" before it's read or saved)

bool Shadows_On(void)
{
	return Os_Variable("dhewm3$Shadows") != "off";
}

void Set_Shadows(bool on)
{
	_kernel_setenv("dhewm3$Shadows", on ? "on" : "off");
}

bool Full_Screen_On(void)
{
	return Os_Variable("dhewm3$FullScreen") == "on";
}

void Set_Full_Screen(bool on)
{
	_kernel_setenv("dhewm3$FullScreen", on ? "on" : "off");
}

WindowSize const DefaultWindowSize = {800, 600};

WindowSize Window_Size(void)
{
	WindowSize size = {0, 0};
	if (sscanf(Os_Variable("dhewm3$WindowSize").c_str(), "%dx%d", &size.width, &size.height) != 2
		|| size.width < 320 || size.height < 200 || size.width > 8192 || size.height > 8192) {
		return DefaultWindowSize;
	}
	return size;
}

void Set_Window_Size(WindowSize size)
{
	_kernel_setenv("dhewm3$WindowSize", (std::to_string(size.width) + "x" + std::to_string(size.height)).c_str());
}

std::string Choices_Text(void)
{
	WindowSize const size = Window_Size();
	return std::string("Set dhewm3$Shadows ") + (Shadows_On() ? "on" : "off") + "\n"
		+ "Set dhewm3$FullScreen " + (Full_Screen_On() ? "on" : "off") + "\n"
		+ "Set dhewm3$WindowSize " + std::to_string(size.width) + "x" + std::to_string(size.height) + "\n";
}

// At start: the saved choices (0.2.3 kept only Shadows, in Choices:dhewm3.Shadows); shadows
// default to off on a Pi 4 (V3DRender) and on elsewhere; windowed, 800 x 600.
void Load_Choices(void)
{
	_kernel_setenv("dhewm3$Shadows", "");
	Oscli("IfThere Choices:dhewm3.Shadows Then Obey Choices:dhewm3.Shadows");
	Oscli("IfThere Choices:dhewm3.Choices Then Obey Choices:dhewm3.Choices");
	std::string const shadows = Os_Variable("dhewm3$Shadows");
	bool const saved = shadows == "on" || shadows == "off";
	if (!saved) {
		Set_Shadows(!V3DRender_Loaded());
	}
	Set_Full_Screen(Full_Screen_On());
	Set_Window_Size(Window_Size());
	SavedChoices = saved ? Choices_Text() : "";
	WindowSize const size = Window_Size();
	fprintf(stderr, "launcher: shadows %s%s, %s, window %d x %d\n", Shadows_On() ? "on" : "off",
		saved ? "" : " (the default)", Full_Screen_On() ? "full screen" : "windowed", size.width, size.height);
}

// After a change (from either menu): kept in <Choices$Write>.dhewm3.Choices, an Obey file.
void Save_Choices(void)
{
	std::string const now = Choices_Text();
	if (now == SavedChoices || Os_Variable("Choices$Write").empty()) {
		return;
	}
	Oscli_Ok("CDir <Choices$Write>.dhewm3");
	FILE * f = fopen("/<Choices$Write>/dhewm3/Choices", "w");
	if (f == nullptr) {
		return;
	}
	fputs(now.c_str(), f);
	fclose(f);
	Oscli_Ok("SetType <Choices$Write>.dhewm3.Choices Obey");
	Oscli("IfThere <Choices$Write>.dhewm3.Shadows Then Delete <Choices$Write>.dhewm3.Shadows");
	SavedChoices = now;
	fprintf(stderr, "launcher: saved the choices\n");
}

// Most the area can grow to, in MB: *V3DRender's "Buffer memory" line says "up to <n>" KB
// (V3DRender 0.39 defaults to 1 GB, earlier ones to 256 MB); if that can't be read,
// V3DRender$Size, else 256.
int GPU_Area_MB(void)
{
	Oscli("V3DRender { > <dhewm3$Dir>.gpustatus }");
	FILE * f = fopen(App_Path("gpustatus").c_str(), "r");
	int kb = -1;
	if (f != nullptr) {
		char line[256];
		while (fgets(line, sizeof(line), f) != nullptr) {
			char const * text = line;
			while (*text == '\r' || *text == '\n') {	// its lines end LF CR
				text++;
			}
			if (strncmp(text, "Buffer memory", 13) == 0) {
				char const * up = strstr(text, "up to ");
				if (up != nullptr) {
					kb = atoi(up + 6);
				}
			}
		}
		fclose(f);
	}
	remove(App_Path("gpustatus").c_str());
	if (kb > 0) {
		return kb / 1024;
	}
	std::string const size = Os_Variable("V3DRender$Size");
	return size.empty() ? 256 : atoi(size.c_str());
}

int Free_Memory_MB(void)
{
	_kernel_swi_regs regs;
	regs.r[0] = 6;	// OS_ReadDynamicArea 6: the free pool
	if (!Swi(OS_ReadDynamicArea, regs)) {
		return -1;
	}
	return (int)((unsigned)regs.r[1] >> 20);
}

// Programs with the GPU open, from *V3DRender's "Files open:" line (-1: couldn't tell)
int GPU_Files_Open(void)
{
	Oscli("V3DRender { > <dhewm3$Dir>.gpustatus }");
	FILE * f = fopen(App_Path("gpustatus").c_str(), "r");
	int open = -1;
	if (f != nullptr) {
		char line[256];
		while (fgets(line, sizeof(line), f) != nullptr) {
			char const * text = line;
			while (*text == '\r' || *text == '\n') {	// its lines end LF CR
				text++;
			}
			if (strncmp(text, "Files open:", 11) == 0) {
				open = atoi(text + 11);
			}
		}
		fclose(f);
	}
	remove(App_Path("gpustatus").c_str());
	return open;
}

bool Oscli_Ok(std::string const & command)
{
	_kernel_swi_regs regs;
	regs.r[0] = (int)command.c_str();
	return Swi(OS_CLI, regs);
}

// Is there room for the game's heap? UnixLib makes it a dynamic area of up to 1 GB
// (__dynamic_da_max_size in sys/linux/main.cpp), which needs 1 GB of logical address space in
// one piece. Other areas can break that up: on a Pi 4 after many runs, V3DRender's leftover
// 128 MB pieces and LanMan98's 2 MB area left a 1022 MB gap, and the game stopped at once with
// "Unable to allocate logical address space". Reloading V3DRender gives its pieces back. Tried by
// making an empty area of that size and removing it (after DAClamp, as Game runs it, so that
// RISC OS 5 doesn't cap it at 128 MB).
int const GameHeapMB = 1024;
bool Heap_Fits(void)
{
	Oscli("/<dhewm3$Dir>.DAClamp");
	_kernel_swi_regs regs;
	regs.r[0] = 0;				// create
	regs.r[1] = -1;				// any number
	regs.r[2] = 0;				// no memory now
	regs.r[3] = -1;				// anywhere
	regs.r[4] = 1 << 7;			// not draggable in the Task Manager
	regs.r[5] = GameHeapMB << 20;	// the most it could grow to: the address space reserved
	regs.r[6] = 0;
	regs.r[7] = 0;
	regs.r[8] = (int)"dhewm3 room check";
	if (!Swi(OS_DynamicArea, regs)) {
		fprintf(stderr, "launcher: no room for a %d MB area\n", GameHeapMB);
		return false;
	}
	int const area = regs.r[1];
	regs.r[0] = 1;				// remove
	regs.r[1] = area;
	Swi(OS_DynamicArea, regs);
	return true;
}

// True if the game can start; else it has told the user why not.
bool Prepare_GPU_For_Game(void)
{
	bool const on_v3d = V3DRender_Loaded();
	bool const full_game = File_Size("base/pak000.pk4") > 0;
	bool const full_textures = Os_Variable("dhewm3$Textures") == "full";
	Update_Autoexec(on_v3d && !full_textures);
	Show_FPS_Once();
	// the game keeps these limits when a quality preset is chosen in its settings (Common.cpp)
	_kernel_setenv("dhewm3$PiTextures", on_v3d && !full_textures ? "on" : "");
	if (!on_v3d) {
		return true;
	}
	int const need_mb = full_game ? (full_textures ? FullTexturesFreeMB : FullGameFreeMB)
		: (full_textures ? DemoFullTexturesFreeMB : DemoFreeMB);
	int const free_mb = Free_Memory_MB();
	int const area_mb = GPU_Area_MB();
	fprintf(stderr, "launcher: %s on V3DRender: area up to %d MB, %d MB free\n",
		full_game ? "full game" : "demo", area_mb, free_mb);
	if (free_mb >= 0 && free_mb < need_mb) {
		Show_Message(std::string(full_game ? "Doom 3's full game" : "The Doom 3 demo") + " needs about "
			+ std::to_string(need_mb) + " MB of free memory on a Raspberry Pi (most of it for the GPU), and "
			+ std::to_string(free_mb) + " MB is free. Quit some programs and try again."
			+ (full_game ? " A Raspberry Pi 4 with 1 GB of memory can't run the full game; the free demo "
				"needs much less." : ""),
			true, {{"Cancel", ACT_CLOSE}, {"Help", ACT_HELP}});
		return false;
	}
	bool const heap_fits = Heap_Fits();
	if (area_mb >= FullGameAreaMB && heap_fits) {
		return true;
	}
	int const open = GPU_Files_Open();
	if (open != 0) {
		Show_Message(heap_fits
			? "Doom 3 needs more of the GPU's memory than it has now, and dhewm3 can "
			"only set that up while no other program is using the GPU. Quit any other 3D programs "
			"and click the dhewm3 icon again."
			: "There isn't room in the computer's address space for the game's memory, and dhewm3 "
			"can only make room while no other program is using the GPU. Quit any other 3D programs "
			"and click the dhewm3 icon again, or restart the computer.",
			true, {{"OK", ACT_CLOSE}});
		return false;
	}
	if (heap_fits) {
		fprintf(stderr, "launcher: reloading V3DRender with a %d MB area\n", FullGameAreaMB);
	} else {
		fprintf(stderr, "launcher: no room for the game's 1 GB heap: reloading V3DRender to free its address space\n");
	}
	bool ok = Oscli_Ok("RMKill RISC3D") && Oscli_Ok("RMKill V3DRender");
	if (area_mb < FullGameAreaMB) {
		Oscli("Set V3DRender$Size " + std::to_string(FullGameAreaMB));
	}
	ok = Oscli_Ok("RMLoad <RISC3D$Dir>.RISC3D") && ok;
	if (!ok || !V3DRender_Loaded()) {
		Tell("dhewm3 couldn't give the GPU the memory Doom 3 needs. Restart the computer "
			"and try again.", true);
		return false;
	}
	if (!Heap_Fits()) {
		Tell("There isn't room in the computer's address space for the game's memory (1 GB in "
			"one piece). Restart the computer and try again.", true);
		return false;
	}
	return true;
}

/* --- V3DRender's pool of freed GPU memory, while the game runs ----------------------------- */
// Each new GPU buffer costs V3DRender about 5.5 ms of claiming pages from RISC OS, and it keeps
// only 16 MB of freed memory for programs' next buffers (*V3DRender pool, default 16). When a big
// view comes in (a door opens: 300 draws to 1100, 29 MB of textures to 47 MB), Mesa needs a burst
// of buffers, and frames took 200-350 ms every time (the memory had gone back to RISC OS since
// the last visit). With 256 MB kept, only the first visit pays. The pool only holds memory while
// a program has the GPU open; the launcher puts back what it was when the game closes.
int const GamePoolMB = 256;
int PoolToRestoreMB = -1;	// what *V3DRender pool was before the game (-1: not changed)

// *V3DRender's "kept for reuse (KB): <n> (up to <m>, ...)": the pool in MB (-1: couldn't tell,
// e.g. a V3DRender without the pool)
int GPU_Pool_MB(void)
{
	Oscli("V3DRender { > <dhewm3$Dir>.gpustatus }");
	FILE * f = fopen(App_Path("gpustatus").c_str(), "r");
	int kb = -1;
	if (f != nullptr) {
		char line[256];
		while (fgets(line, sizeof(line), f) != nullptr) {
			char const * kept = strstr(line, "kept for reuse");
			char const * up = kept != nullptr ? strstr(kept, "up to ") : nullptr;
			if (up != nullptr) {
				kb = atoi(up + 6);
			}
		}
		fclose(f);
	}
	remove(App_Path("gpustatus").c_str());
	return kb >= 0 ? kb / 1024 : -1;
}

// Only for V3DRender before 0.51: from 0.51 V3DRender keeps each program's peak by itself, and its
// notes ask programs not to set the pool. Without it the speed is about the same (Mars City's
// canteen on a Pi 4, a turn: 15 s against 13.7 s, within the noise). (It was first suspected of
// the momentary black frames seen in 0.2.6's tests; they come from !MesaLibs 20.3.5-29 and later,
// with or without the pool: riscos-mesa issue 10.)
void Raise_GPU_Pool(void)
{
	if (PoolToRestoreMB >= 0 || !V3DRender_Loaded()) {
		return;
	}
	int const version = V3DRender_Version();
	if (version < 0) {
		fprintf(stderr, "launcher: V3DRender's version unreadable: pool left as it is\n");
		return;
	}
	if (version >= 51) {
		fprintf(stderr, "launcher: V3DRender %d.%02d keeps the game's memory itself: pool left as it is\n",
			version / 100, version % 100);
		return;
	}
	int const pool = GPU_Pool_MB();
	if (pool < 0 || pool >= GamePoolMB) {
		return;
	}
	if (Oscli_Ok("V3DRender pool " + std::to_string(GamePoolMB))) {
		PoolToRestoreMB = pool;
		fprintf(stderr, "launcher: V3DRender's pool %d MB while the game runs (was %d)\n", GamePoolMB, pool);
	}
}

void Restore_GPU_Pool(void)
{
	if (PoolToRestoreMB < 0) {
		return;
	}
	if (V3DRender_Loaded()) {
		Oscli("V3DRender pool " + std::to_string(PoolToRestoreMB));
		fprintf(stderr, "launcher: V3DRender's pool back to %d MB\n", PoolToRestoreMB);
	}
	PoolToRestoreMB = -1;
}

// The full game's base folder lacks some of pak000 to pak008: "pak005, pak007" ("" if none).
// Copies from a CD or DVD have pak000 to pak004 only: pak005 to pak008 come with id's 1.3.1
// patch (Steam's and GOG's copies have them). Without them the game stops as it starts a level:
// "Missing 'WEAPON_NETFIRING' field in script object 'weapon_fists'" (dhewm3 issue 133).
std::string Missing_Paks(void)
{
	std::string missing;
	for (int i = 0; i <= 8; i++) {
		std::string const name = "pak00" + std::to_string(i);
		if (File_Size(("base/" + name + ".pk4").c_str()) <= 0) {
			missing += (missing.empty() ? "" : ", ") + name;
		}
	}
	return missing;
}

// Every start of the game comes here (the icon, the end of the demo's install, -play): the
// checks first, then the game. 0.2.4's first build started the game straight after installing
// the demo, without Prepare_GPU_For_Game, and so with V3DRender 0.37's 256 MB area and
// full-size textures: the GPU ran out of memory while the first level loaded.
void Play(void)
{
	std::string const missing = File_Size("base/pak000.pk4") > 0 ? Missing_Paks() : "";
	if (!missing.empty()) {
		fprintf(stderr, "launcher: the full game lacks %s\n", missing.c_str());
		Show_Message("Doom 3's base folder in !dhewm3 has no " + missing + ". The game needs pak000 to "
			"pak008. A copy from a CD or DVD has only pak000 to pak004: pak005 to pak008 come with "
			"id Software's 1.3.1 patch for Doom 3. Copies from Steam and GOG have them all. See Help.",
			true, {{"Cancel", ACT_CLOSE}, {"Help", ACT_HELP}});
		return;
	}
	if (Prepare_GPU_For_Game()) {
		Raise_GPU_Pool();
		Start_Game();
		if (GameTask == 0) {
			Restore_GPU_Pool();	// it didn't start
		}
	}
}

void Icon_Clicked(void)
{
	if (JobStage == LICENCE_WAIT) {
		Licence_Ready();
		return;
	}
	if (JobStage != IDLE) {
		return;	// its window is open
	}
	if (Has_Game_Data()) {
		Play();
		return;
	}
	Show_Message("dhewm3 needs Doom 3's game data. Download the free Doom 3 demo?\n"
		"It is id Software's own Linux installer (" + Megabytes(RunSize) + "), fetched from a mirror of id's "
		"FTP site and checked. You'll be asked to accept id's licence before it is installed; the demo takes "
		+ Megabytes(Pk4Size) + " in !dhewm3.\n"
		"To play the full game instead, put its base folder in !dhewm3 (see Help).",
		false, {{"Cancel", ACT_CLOSE}, {"Help", ACT_HELP}, {"Download", ACT_DOWNLOAD}});
}

void Message_Button(int button)
{
	Action action = button >= 0 && button < ButtonCount ? ButtonAction[button] : ACT_CLOSE;
	if (button < 0) {	// the close icon: as the first button (Cancel/Decline)
		action = ButtonAction[0];
	}
	switch (action) {
		case ACT_CLOSE:
			Close_Message();
			break;
		case ACT_HELP:
			Open_Help();
			break;
		case ACT_DOWNLOAD:
			Start_Download();
			break;
		case ACT_CANCEL_JOB:
			Abandon(true);
			Close_Message();
			break;
		case ACT_LICENCE:
			Oscli("Filer_Run " + Riscos_Name(App_Path("demo/License.txt")));
			break;
		case ACT_DECLINE:
			Abandon(true);
			Tell("Nothing was installed, and the download has been deleted.", false);
			break;
		case ACT_ACCEPT:
			Accept_Licence();
			break;
		case ACT_PLAY:
			Play();
			break;
	}
}

void Data_Load(int * block)
{
	char const * path = (char const *)&block[11];
	std::string file = path;
	// acknowledge it (Message_DataLoadAck)
	block[3] = block[2];
	block[4] = 4;
	_kernel_swi_regs regs;
	regs.r[0] = 17;
	regs.r[1] = (int)block;
	regs.r[2] = block[1];
	Swi(Wimp_SendMessage, regs);
	if (JobStage != IDLE) {
		Tell("Wait for the download or install to finish first.", false);
		return;
	}
	Start_From_File(file);
}

void Poll_Loop(void)
{
	int block[64];
	for (;;) {
		bool busy = (JobStage != IDLE && JobStage != LICENCE_WAIT) || Raise_Question_At != 0;
		_kernel_swi_regs regs;
		regs.r[0] = busy ? 0 : 1;	// null events only while there's work
		regs.r[1] = (int)block;
		HandlerType own[Swapped_Count];
		Use_Default_Handlers(own);
		_kernel_oserror * error = _kernel_swi(Wimp_Poll, &regs, &regs);
		Use_Own_Handlers(own);
		if (error != nullptr) {
			fprintf(stderr, "launcher: Wimp_Poll: %s\n", error->errmess);
			return;
		}
		switch (regs.r[0]) {
			case 0:	// Null_Reason
				if (Raise_Question_At != 0 && (int)(Now() - Raise_Question_At) >= 0) {
					Raise_Question();
				}
				switch (JobStage) {
					case CONNECTING: case HEADERS: case BODY: Download_Tick(); break;
					case HASHING: Hash_Tick(); break;
					case LICENCE_EXTRACT: case INSTALLING: Archive_Tick(); break;
					default: break;
				}
				break;
			case 2:	// Open_Window_Request
				regs.r[1] = (int)block;
				Swi(Wimp_OpenWindow, regs);
				break;
			case 3:	// Close_Window_Request
				if (block[0] == MessageWindow) {
					Message_Button(-1);
					break;
				}
				regs.r[1] = (int)block;
				Swi(Wimp_CloseWindow, regs);
				break;
			case 8:	// Key_Pressed
				if (block[0] == MessageWindow && (block[6] == 13 || block[6] == 27)) {
					Message_Button(block[6] == 13 ? ButtonCount - 1 : 0);
					break;
				}
				regs.r[0] = block[6];
				Swi(Wimp_ProcessKey, regs);
				break;
			case 6:	// Mouse_Click
				if (block[3] == MessageWindow && block[4] >= 0 && block[4] < ButtonCount && (block[2] & (4 | 1))) {
					Message_Button(block[4]);
					break;
				}
				if (block[3] == InfoWindow && block[4] == InfoLinkIcon && (block[2] & (4 | 1))) {
					Open_Home_Page();
					regs.r[1] = -1;	// and close the menu the Info window hangs from
					Swi(Wimp_CreateMenu, regs);
					break;
				}
				if (block[3] == -2 && block[4] == IconHandle) {
					if (block[2] & 2) {
						Open_Menu(block[0]);
					} else if (block[2] & (4 | 1)) {
						Icon_Clicked();
					}
				}
				break;
			case 9:	// Menu_Selection
				if (block[0] == MenuQuit) {
					Abandon(false);
					return;
				}
				if (block[0] == MenuHelp) {
					Open_Help();
				}
				if (block[0] == MenuShadows) {
					Set_Shadows(!Shadows_On());
					Save_Choices();
				}
				if (block[0] == MenuFullScreen) {
					Set_Full_Screen(!Full_Screen_On());
					Save_Choices();
				}
				if (block[0] == MenuWindowSize && block[1] >= 0 && block[1] < WindowSizeCount) {
					Set_Window_Size(WindowSizes[block[1]]);
					Save_Choices();
				}
				{
					int pointer[5];
					regs.r[1] = (int)pointer;
					if (Swi(Wimp_GetPointerInfo, regs) && (pointer[2] & 1)) {
						Open_Menu(pointer[0] + 64);
					}
				}
				break;
			case 19:	// User_Message_Acknowledge: a message came back unclaimed
				if (block[4] == Message_URL) {
					URL_Not_Taken();
				}
				break;
			case 17: case 18:	// User_Message(_Recorded)
				if (block[4] == 0) {	// Message_Quit
					Abandon(false);
					return;
				}
				if (block[4] == 3 && block[5] == -2 && block[6] == IconHandle) {	// Message_DataLoad
					Data_Load(block);
				}
				if (block[4] == 0x400C2 && block[1] != TaskHandle) {	// Message_TaskInitialise
					char const * name = (char const *)&block[7];
					if (strncmp(name, "dhewm3", 6) == 0 && strncmp(name, "dhewm3 launcher", 15) != 0) {
						// the game: it has an icon of its own (SDL's), so this one goes while it runs
						GameTask = block[1];
						Remove_Icon();
					}
				}
				if (block[4] == 0x400C3 && GameTask != 0 && block[1] == GameTask) {	// Message_TaskCloseDown
					GameTask = 0;
					Save_Choices();	// as the game's menu or console left it
					Restore_GPU_Pool();
					if (IconHandle < 0) {
						Put_Icon_On_Bar();
					}
				}
				break;
			default:
				break;
		}
	}
}

}	// namespace

// Another "dhewm3 launcher" task already running? (TaskManager_EnumerateTasks)
bool Already_Running(void)
{
	int block[64];
	int next = 0;
	do {
		_kernel_swi_regs regs;
		regs.r[0] = next;
		regs.r[1] = (int)block;
		regs.r[2] = sizeof(block);
		if (_kernel_swi(0x42681, &regs, &regs) != nullptr) {
			return false;
		}
		next = regs.r[0];
		for (int * entry = block; entry < (int *)regs.r[1]; entry += 4) {
			char const * name = (char const *)entry[1];
			if (strncmp(name, "dhewm3 launcher", 15) == 0 && (name[15] < 32)) {
				return true;
			}
		}
	} while (next >= 0);
	return false;
}

int main(int argc, char ** argv)
{
	if (Already_Running()) {
		return 0;	// a second double-click on !dhewm3: the first launcher is on the icon bar
	}
	// its log, opened here (after that check) rather than redirected by !Run, which would fail
	// while the first launcher has it open
	freopen("/<dhewm3$Dir>/launcherlog", "w", stderr);
	setvbuf(stderr, nullptr, _IOLBF, 0);
	// "-play" (from tests): start the game at once if there's data; the rest goes to the game
	bool play = false;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-play") == 0) {
			play = true;
			continue;
		}
		GameArgs += std::string(argv[i]) + " ";
	}
	int messages[] = {3, 0x400C2, 0x400C3, Message_URL, 0};
	_kernel_swi_regs regs;
	regs.r[0] = 380;
	regs.r[1] = 0x4B534154;
	regs.r[2] = (int)"dhewm3 launcher";
	regs.r[3] = (int)messages;
	if (!Swi(Wimp_Initialise, regs)) {
		return 1;
	}
	TaskHandle = regs.r[1];
	Load_Choices();
	Create_Info_Window();
	Build_Menu();
	Put_Icon_On_Bar();
	_kernel_setenv("dhewm3$Version", LAUNCHER_VERSION);	// the game logs it at each start
	fprintf(stderr, "launcher: %s on the icon bar; game data %s\n", LAUNCHER_VERSION,
		Has_Game_Data() ? "installed" : "not installed");
	if (play && Has_Game_Data()) {
		Play();
	}
	Poll_Loop();
	regs.r[0] = TaskHandle;
	regs.r[1] = 0x4B534154;
	_kernel_swi(Wimp_CloseDown, &regs, &regs);
	return 0;
}
