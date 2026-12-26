#ifdef __SWITCH__

#include "ui/switch_cheats.h"

#include "game/man.h"
#include "game/map.h"
#include "game/player_arcade.h"
#include "gfx/graph.h"
#include "gfx/graph_core.h"
#include "platform/portable_config.h"
#include "world/hash_map.h"

#include <math.h>
#include <string.h>

namespace {

enum CHEAT_ID {
	CHEAT_GOD_MODE = 0,
	CHEAT_INF_AMMO,
	CHEAT_ADD_MONEY,
	CHEAT_HEAL_1000,
	CHEAT_ALL_WEAPONS,
	CHEAT_ALL_AMMO,
	CHEAT_KILL_ALL,
	CHEAT_FULL_BRIGHT,
	CHEAT_WIN_LEVEL,
	CHEAT_UNSTUCK,
	CHEAT_GAMEPLAY_RES,
	CHEAT_COUNT
};

struct CHEAT_ENTRY {
	const char* m_label;
	bool m_isToggle;
};

static const CHEAT_ENTRY kCheatEntries[CHEAT_COUNT] = {
	{"God Mode (Bat tu)", true},
	{"Infinite Ammo (Vo han dan)", true},
	{"+50,000 Money (Them tien)", false},
	{"+1000 HP (Hoi mau ngay)", false},
	{"All Weapons (Mo tat ca sung)", false},
	{"+999 All Ammo (Full dan)", false},
	{"Kill All Zombies (Diet het)", false},
	{"Full Bright (Sang ban do)", false},
	{"Win Level (Qua man ngay)", false},
	{"Unstuck Player (Go ket goc)", false},
	{"Gameplay Res (Do phan giai)", true},
};

static bool s_open = false;
static int s_selected = 0;
static bool s_godMode = false;
static bool s_infAmmo = false;
static bool s_hdGameplay = true;
static bool s_hdConfigLoaded = false;

static void EnsureHdConfigLoaded()
{
	if (!s_hdConfigLoaded) {
		s_hdGameplay = PortableConfig_GetInt("display", "SwitchGameplayHD", 1) != 0;
		s_hdConfigLoaded = true;
	}
}
static bool s_pendingHeal = false;
static bool s_pendingUnstuck = false;
static unsigned int s_pendingMoney = 0;

static char s_keyQueue[64];
static int s_keyHead = 0;
static int s_keyTail = 0;

static char s_statusMsg[64] = "";
static Uint64 s_statusUntilMs = 0;
static Uint64 s_lastNavMs = 0;
static bool s_toggleLatch = false;

// Cached crisp pixel-exact overlay texture (zero missing strokes, zero subpixel dropout)
static constexpr int kPanelW = 720;
static constexpr int kPanelH = 516;
static SDL_Texture* s_panelTex = nullptr;
static SDL_Renderer* s_panelRenderer = nullptr;
static bool s_dirty = true;
static bool s_lastStatusVisible = false;

static inline uint64_t BtnBit(SDL_GamepadButton p_btn)
{
	return uint64_t(1) << (unsigned int) p_btn;
}

static inline bool IsDown(uint64_t p_buttons, SDL_GamepadButton p_btn)
{
	return (p_buttons & BtnBit(p_btn)) != 0;
}

static void EnqueueCheatString(const char* p_str)
{
	if (!p_str) {
		return;
	}
	for (const char* p = p_str; *p; ++p) {
		int next = (s_keyTail + 1) % (int) sizeof(s_keyQueue);
		if (next == s_keyHead) {
			break;
		}
		s_keyQueue[s_keyTail] = *p;
		s_keyTail = next;
	}
}

static void SetStatus(const char* p_msg)
{
	SDL_strlcpy(s_statusMsg, p_msg, sizeof(s_statusMsg));
	s_statusUntilMs = SDL_GetTicks() + 2600;
	s_dirty = true;
}

static void TriggerSelectedCheat()
{
	switch (s_selected) {
	case CHEAT_GOD_MODE:
		s_godMode = !s_godMode;
		SetStatus(s_godMode ? "> God Mode: ON" : "> God Mode: OFF");
		break;
	case CHEAT_INF_AMMO:
		s_infAmmo = !s_infAmmo;
		if (s_infAmmo) {
			EnqueueCheatString("cheata");
		}
		SetStatus(s_infAmmo ? "> Infinite Ammo: ON" : "> Infinite Ammo: OFF");
		break;
	case CHEAT_ADD_MONEY:
		if (Map && Map->m_logic.AddIntVariable("PlayerMoney", 50000)) {
			SetStatus("> Added +50,000 Money!");
		}
		else {
			EnqueueCheatString("cheatm");
			SetStatus("> Sent cheatm (+50,000 in Shop)!");
		}
		break;
	case CHEAT_HEAL_1000:
		s_pendingHeal = true;
		EnqueueCheatString("cheath");
		SetStatus("> Restored +1000 HP!");
		break;
	case CHEAT_ALL_WEAPONS:
		EnqueueCheatString("cheatw");
		SetStatus("> Unlocked All Weapons!");
		break;
	case CHEAT_ALL_AMMO:
		EnqueueCheatString("cheata");
		SetStatus("> Added +999 All Ammo!");
		break;
	case CHEAT_KILL_ALL:
		EnqueueCheatString("stk9");
		SetStatus("> Killed All Zombies!");
		break;
	case CHEAT_FULL_BRIGHT:
		EnqueueCheatString("remgamma");
		SetStatus("> Full Bright Enabled!");
		break;
	case CHEAT_WIN_LEVEL:
		EnqueueCheatString("cheate");
		SetStatus("> Completing Level...");
		s_open = false;
		break;
	case CHEAT_UNSTUCK:
		s_pendingUnstuck = true;
		SetStatus("> Unstuck Player Triggered!");
		s_open = false;
		break;
	case CHEAT_GAMEPLAY_RES:
		EnsureHdConfigLoaded();
		s_hdGameplay = !s_hdGameplay;
		PortableConfig_SetInt("display", "SwitchGameplayHD", s_hdGameplay ? 1 : 0);
		PortableConfig_Flush();
		if (Graph && Map) {
			((GRAPH_CORE*) Graph)->ConfigureFrameForMap(Map->m_w, Map->m_h, Map->m_gameplayMap);
			if (Map->m_player[0]) {
				Map->m_player[0]->RefreshUILayout();
			}
		}
		SetStatus(s_hdGameplay ? "> Gameplay: 1280x720 (Native HD)" : "> Gameplay: 960x540 (Smooth)");
		break;
	default:
		break;
	}
}

static inline Uint32 PackARGB(Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
	return ((Uint32) a << 24) | ((Uint32) r << 16) | ((Uint32) g << 8) | (Uint32) b;
}

static void FillRectBuf(Uint32* p_buf, int p_w, int p_h, int x, int y, int w, int h, Uint32 col)
{
	int x0 = x < 0 ? 0 : x;
	int y0 = y < 0 ? 0 : y;
	int x1 = x + w > p_w ? p_w : x + w;
	int y1 = y + h > p_h ? p_h : y + h;
	for (int yy = y0; yy < y1; ++yy) {
		Uint32* row = p_buf + yy * p_w;
		for (int xx = x0; xx < x1; ++xx) {
			row[xx] = col;
		}
	}
}

// Clean bold 8x8 IBM VGA ASCII bitmap font (ASCII 32..126, LSB-first)
static const unsigned char kSwitchVgaFont8[95][8] = {
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00},
	{0x36,0x36,0x00,0x00,0x00,0x00,0x00,0x00},
	{0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00},
	{0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00},
	{0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00},
	{0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00},
	{0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00},
	{0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00},
	{0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00},
	{0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00},
	{0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06},
	{0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00},
	{0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00},
	{0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00},
	{0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00},
	{0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00},
	{0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00},
	{0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00},
	{0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00},
	{0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00},
	{0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00},
	{0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00},
	{0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00},
	{0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00},
	{0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06},
	{0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00},
	{0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00},
	{0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00},
	{0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00},
	{0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00},
	{0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00},
	{0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00},
	{0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00},
	{0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00},
	{0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00},
	{0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00},
	{0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00},
	{0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00},
	{0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00},
	{0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00},
	{0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00},
	{0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00},
	{0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00},
	{0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00},
	{0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00},
	{0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00},
	{0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00},
	{0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00},
	{0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00},
	{0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00},
	{0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00},
	{0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00},
	{0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00},
	{0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00},
	{0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00},
	{0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00},
	{0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00},
	{0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00},
	{0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00},
	{0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF},
	{0x0C,0x0C,0x18,0x00,0x00,0x00,0x00,0x00},
	{0x00,0x00,0x1E,0x30,0x3E,0x33,0x6E,0x00},
	{0x07,0x06,0x06,0x3E,0x66,0x66,0x3B,0x00},
	{0x00,0x00,0x1E,0x33,0x03,0x33,0x1E,0x00},
	{0x38,0x30,0x30,0x3E,0x33,0x33,0x6E,0x00},
	{0x00,0x00,0x1E,0x33,0x3F,0x03,0x1E,0x00},
	{0x1C,0x36,0x06,0x0F,0x06,0x06,0x0F,0x00},
	{0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x1F},
	{0x07,0x06,0x36,0x6E,0x66,0x66,0x67,0x00},
	{0x0C,0x00,0x0E,0x0C,0x0C,0x0C,0x1E,0x00},
	{0x30,0x00,0x30,0x30,0x30,0x33,0x33,0x1E},
	{0x07,0x06,0x66,0x36,0x1E,0x36,0x67,0x00},
	{0x0E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00},
	{0x00,0x00,0x33,0x7F,0x7F,0x6B,0x63,0x00},
	{0x00,0x00,0x1F,0x33,0x33,0x33,0x33,0x00},
	{0x00,0x00,0x1E,0x33,0x33,0x33,0x1E,0x00},
	{0x00,0x00,0x3B,0x66,0x66,0x3E,0x06,0x0F},
	{0x00,0x00,0x6E,0x33,0x33,0x3E,0x30,0x78},
	{0x00,0x00,0x3B,0x6E,0x66,0x06,0x0F,0x00},
	{0x00,0x00,0x3E,0x03,0x1E,0x30,0x1F,0x00},
	{0x08,0x0C,0x3E,0x0C,0x0C,0x2C,0x18,0x00},
	{0x00,0x00,0x33,0x33,0x33,0x33,0x6E,0x00},
	{0x00,0x00,0x33,0x33,0x33,0x1E,0x0C,0x00},
	{0x00,0x00,0x63,0x6B,0x7F,0x7F,0x36,0x00},
	{0x00,0x00,0x63,0x36,0x1C,0x36,0x63,0x00},
	{0x00,0x00,0x33,0x33,0x33,0x3E,0x30,0x1F},
	{0x00,0x00,0x3F,0x19,0x0C,0x26,0x3F,0x00},
	{0x38,0x0C,0x0C,0x07,0x0C,0x0C,0x38,0x00},
	{0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00},
	{0x07,0x0C,0x0C,0x38,0x0C,0x0C,0x07,0x00},
	{0x6E,0x3B,0x00,0x00,0x00,0x00,0x00,0x00},
};

static void DrawGlyph2xBuf(Uint32* p_buf, int p_w, int p_h, int px, int py, unsigned char ch, Uint32 col)
{
	if (ch < 32 || ch >= 32 + 95) {
		return;
	}
	const unsigned char* glyph = kSwitchVgaFont8[ch - 32];
	for (int r = 0; r < 8; ++r) {
		unsigned char bits = glyph[r];
		if (!bits) {
			continue;
		}
		int yy = py + r * 2;
		if (yy < 0 || yy + 1 >= p_h) {
			continue;
		}
		Uint32* row0 = p_buf + yy * p_w;
		Uint32* row1 = p_buf + (yy + 1) * p_w;
		for (int c = 0; c < 8; ++c) {
			if (bits & (1u << c)) {
				int xx = px + c * 2;
				if (xx >= 0 && xx + 1 < p_w) {
					row0[xx] = col;
					row0[xx + 1] = col;
					row1[xx] = col;
					row1[xx + 1] = col;
				}
			}
		}
	}
}

static void DrawText2xBuf(Uint32* p_buf, int p_w, int p_h, int x, int y, const char* p_text, Uint32 col)
{
	if (!p_text) {
		return;
	}
	const Uint32 shadow = PackARGB(0, 0, 0, 230);
	int penX = x;
	for (const unsigned char* p = (const unsigned char*) p_text; *p; ++p) {
		DrawGlyph2xBuf(p_buf, p_w, p_h, penX + 2, y + 2, *p, shadow);
		DrawGlyph2xBuf(p_buf, p_w, p_h, penX, y, *p, col);
		penX += 16;
	}
}

static void RebuildPanelTexture(SDL_Renderer* p_renderer)
{
	if (s_panelRenderer != p_renderer) {
		if (s_panelTex) {
			SDL_DestroyTexture(s_panelTex);
			s_panelTex = nullptr;
		}
		s_panelRenderer = p_renderer;
	}
	if (!s_panelTex) {
		s_panelTex = SDL_CreateTexture(
			p_renderer,
			SDL_PIXELFORMAT_ARGB8888,
			SDL_TEXTUREACCESS_STREAMING,
			kPanelW,
			kPanelH
		);
		if (!s_panelTex) {
			return;
		}
		SDL_SetTextureBlendMode(s_panelTex, SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(s_panelTex, SDL_SCALEMODE_NEAREST);
	}

	void* pixels = nullptr;
	int pitch = 0;
	if (!SDL_LockTexture(s_panelTex, nullptr, &pixels, &pitch)) {
		return;
	}
	Uint32* buf = (Uint32*) pixels;
	// Pitch is guaranteed kPanelW * 4 for ARGB8888 streaming texture on SDL3, handle safely:
	const int stride = pitch / 4;

	// Outer amber border (3px)
	FillRectBuf(buf, stride, kPanelH, 0, 0, kPanelW, kPanelH, PackARGB(230, 175, 45, 250));
	// Inner dark navy background
	FillRectBuf(buf, stride, kPanelH, 3, 3, kPanelW - 6, kPanelH - 6, PackARGB(14, 20, 32, 242));
	EnsureHdConfigLoaded();

	// Header bar
	FillRectBuf(buf, stride, kPanelH, 3, 3, kPanelW - 6, 46, PackARGB(28, 44, 70, 255));
	// Divider lines
	FillRectBuf(buf, stride, kPanelH, 3, 49, kPanelW - 6, 2, PackARGB(80, 110, 155, 255));
	FillRectBuf(buf, stride, kPanelH, 3, kPanelH - 72, kPanelW - 6, 2, PackARGB(80, 110, 155, 255));
	// Footer background
	FillRectBuf(buf, stride, kPanelH, 3, kPanelH - 70, kPanelW - 6, 67, PackARGB(20, 30, 48, 255));

	DrawText2xBuf(buf, stride, kPanelH, 24, 18, "ZOMBIE SHOOTER - SWITCH MENU (BONANO)", PackARGB(255, 220, 75, 255));

	// Cheat & Display rows (11 rows * 34px = 374px -> 60..434)
	const int rowStartY = 60;
	const int rowH = 34;
	for (int i = 0; i < CHEAT_COUNT; ++i) {
		const int ry = rowStartY + i * rowH;
		const bool isSel = (i == s_selected);

		if (isSel) {
			FillRectBuf(buf, stride, kPanelH, 14, ry - 3, kPanelW - 28, rowH - 2, PackARGB(52, 92, 152, 245));
		}

		char line[64];
		SDL_snprintf(line, sizeof(line), "%s%s", isSel ? "> " : "  ", kCheatEntries[i].m_label);
		DrawText2xBuf(
			buf,
			stride,
			kPanelH,
			24,
			ry + 4,
			line,
			isSel ? PackARGB(255, 255, 255, 255) : PackARGB(215, 225, 238, 255)
		);

		const char* badge = "[RUN]";
		Uint32 bCol = PackARGB(120, 205, 255, 255);
		if (i == CHEAT_GAMEPLAY_RES) {
			badge = s_hdGameplay ? "[1280x720]" : "[960x540]";
			bCol = s_hdGameplay ? PackARGB(255, 215, 85, 255) : PackARGB(95, 250, 125, 255);
		}
		else if (kCheatEntries[i].m_isToggle) {
			bool on = (i == CHEAT_GOD_MODE) ? s_godMode : s_infAmmo;
			badge = on ? "[ON]" : "[OFF]";
			bCol = on ? PackARGB(95, 250, 125, 255) : PackARGB(235, 100, 100, 255);
		}
		const int badgeX = kPanelW - 24 - (int) SDL_strlen(badge) * 16;
		DrawText2xBuf(buf, stride, kPanelH, badgeX, ry + 4, badge, bCol);
	}

	// Footer lines (strict integer 2x scale — zero fractional scaling!)
	const bool statusVisible = s_statusMsg[0] && SDL_GetTicks() < s_statusUntilMs;
	s_lastStatusVisible = statusVisible;
	if (statusVisible) {
		DrawText2xBuf(buf, stride, kPanelH, 24, kPanelH - 62, s_statusMsg, PackARGB(110, 250, 145, 255));
	}
	else {
		DrawText2xBuf(
			buf,
			stride,
			kPanelH,
			24,
			kPanelH - 62,
			"Toggle Menu: L+R+(-) or L3+R3",
			PackARGB(170, 198, 230, 255)
		);
	}
	DrawText2xBuf(
		buf,
		stride,
		kPanelH,
		24,
		kPanelH - 32,
		"UP/DOWN: Select  A: Run  B: Close",
		PackARGB(245, 220, 115, 255)
	);

	SDL_UnlockTexture(s_panelTex);
	s_dirty = false;
}

} // namespace

bool SwitchCheats_IsOpen()
{
	return s_open;
}

bool SwitchCheats_HandleGamepad(uint64_t p_buttons, uint64_t p_pressed, float p_leftY)
{
	// Toggle combo: L + R + (-) OR L3 + R3
	const bool comboLRMinus = IsDown(p_buttons, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) &&
							  IsDown(p_buttons, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) &&
							  IsDown(p_buttons, SDL_GAMEPAD_BUTTON_BACK);
	const bool comboL3R3 =
		IsDown(p_buttons, SDL_GAMEPAD_BUTTON_LEFT_STICK) && IsDown(p_buttons, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
	const bool toggleHeld = comboLRMinus || comboL3R3;

	if (toggleHeld && !s_toggleLatch) {
		s_toggleLatch = true;
		s_open = !s_open;
		s_dirty = true;
		return true;
	}
	if (!toggleHeld) {
		s_toggleLatch = false;
	}

	if (!s_open) {
		return false;
	}

	const Uint64 now = SDL_GetTicks();

	// Close with B (EAST) or Plus (START)
	if (p_pressed & (BtnBit(SDL_GAMEPAD_BUTTON_EAST) | BtnBit(SDL_GAMEPAD_BUTTON_START))) {
		s_open = false;
		return true;
	}

	// Move up/down with D-Pad or Left Stick
	bool moveUp = (p_pressed & BtnBit(SDL_GAMEPAD_BUTTON_DPAD_UP)) != 0;
	bool moveDown = (p_pressed & BtnBit(SDL_GAMEPAD_BUTTON_DPAD_DOWN)) != 0;
	if (!moveUp && !moveDown && now - s_lastNavMs >= 165) {
		if (IsDown(p_buttons, SDL_GAMEPAD_BUTTON_DPAD_UP) || p_leftY < -0.55f) {
			moveUp = true;
		}
		else if (IsDown(p_buttons, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || p_leftY > 0.55f) {
			moveDown = true;
		}
	}

	if (moveUp) {
		s_selected = (s_selected + CHEAT_COUNT - 1) % CHEAT_COUNT;
		s_lastNavMs = now;
		s_dirty = true;
	}
	else if (moveDown) {
		s_selected = (s_selected + 1) % CHEAT_COUNT;
		s_lastNavMs = now;
		s_dirty = true;
	}

	// Activate / Toggle with A (SOUTH)
	if (p_pressed & BtnBit(SDL_GAMEPAD_BUTTON_SOUTH)) {
		TriggerSelectedCheat();
	}

	return true;
}

unsigned char SwitchCheats_PopInjectedKey()
{
	if (s_keyHead == s_keyTail) {
		return 0;
	}
	unsigned char ch = (unsigned char) s_keyQueue[s_keyHead];
	s_keyHead = (s_keyHead + 1) % (int) sizeof(s_keyQueue);
	return ch;
}

bool SwitchCheats_IsHdGameplay()
{
	EnsureHdConfigLoaded();
	return s_hdGameplay;
}

void SwitchCheats_Tick(PLAYER_ARCADE* p_player, MAN* p_flagman)
{
	if (!p_player || !p_flagman || !p_flagman->m_vid || p_flagman->m_ani >= 15 || p_flagman->m_destroying) {
		return;
	}

	// ACT_GET_HP = 87, ACT_SET_HP = 88 (Maps/EXPORT.LGC)
	const bool alive = p_flagman->Action(87, 0, 0, 0) > 0;

	if ((s_godMode || s_pendingHeal) && alive) {
		p_flagman->Action(88, 1000, 0, 0);
		s_pendingHeal = false;
	}

	if (s_infAmmo && alive) {
		for (int i = 0; i < 10; ++i) {
			if (p_flagman->MAN::m_ammo[i] < 999) {
				p_flagman->MAN::m_ammo[i] = 999;
			}
		}
	}

	s_pendingMoney = 0;

	if (s_pendingUnstuck) {
		s_pendingUnstuck = false;
		if (Hash && Map && alive) {
			const float origX = p_flagman->m_x;
			const float origY = p_flagman->m_y;
			bool freed = false;
			for (int rad = 12; rad <= 48 && !freed; rad += 6) {
				for (int a = 0; a < 16; ++a) {
					const float ang = (float) a * 0.39269908f;
					const float nx = origX + cosf(ang) * (float) rad;
					const float ny = origY + sinf(ang) * (float) rad;
					if (nx < 64.0f || ny < 64.0f || nx >= Map->m_w - 64.0f || ny >= Map->m_h - 64.0f) {
						continue;
					}
					if (Hash->CanPlace(p_flagman->m_vid, nx, ny, p_flagman->m_z) == nullptr) {
						p_flagman->ChangeCoor(nx, ny, p_flagman->m_z);
						freed = true;
						break;
					}
				}
			}
		}
	}
}

void SwitchCheats_Render(SDL_Renderer* p_renderer, int p_logicalW, int p_logicalH)
{
	if (!s_open || !p_renderer) {
		return;
	}

	const bool statusVisible = s_statusMsg[0] && SDL_GetTicks() < s_statusUntilMs;
	if (s_dirty || !s_panelTex || s_panelRenderer != p_renderer || statusVisible != s_lastStatusVisible) {
		RebuildPanelTexture(p_renderer);
	}

	SDL_SetRenderDrawBlendMode(p_renderer, SDL_BLENDMODE_BLEND);
	SDL_FRect dim = {0.0f, 0.0f, (float) p_logicalW, (float) p_logicalH};
	SDL_SetRenderDrawColor(p_renderer, 0, 0, 0, 115);
	SDL_RenderFillRect(p_renderer, &dim);

	if (s_panelTex) {
		const int px = (p_logicalW - kPanelW) / 2;
		const int py = (p_logicalH - kPanelH) / 2;
		SDL_FRect dst = {(float) px, (float) py, (float) kPanelW, (float) kPanelH};
		SDL_RenderTexture(p_renderer, s_panelTex, nullptr, &dst);
	}
}

#endif // __SWITCH__
