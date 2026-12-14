/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 daizu-coder */

/*
 * Video Config dialog (IDD_VIDEOCONFIG in ce_res.rc) - see ce_video.h.
 *
 * Scale mode is a pure CE-frontend concern (ce_gapi.c's blit reads
 * CeVideoGetScaleMode() directly, no core involvement). Color correction,
 * frame skip, and the dynamic recompiler toggle are core features already
 * exposed by gpSP's libretro.c check_variables() through the standard
 * libretro core-options environment calls (gpsp_color_correction,
 * gpsp_frameskip, gpsp_drc - see that function and
 * libretro_core_options.h) - CE answers those environment queries from
 * ce_main.c's ce_environment() using the accessors below instead of
 * poking core globals directly, keeping this port a libretro *frontend*
 * (core is not patched - gpsp_drc's one dynarec platform tweak, the
 * icache flush, is the single deliberate exception in ../cpu_threaded.c,
 * not here; the translation caches are plain .bss static arrays). Frame
 * skip's
 * *cap* on consecutive skips (CeVideoFrameSkipOverrideStatus/
 * NotifyRendered) is CE-side, not a core option - see ce_video.h for why.
 */
#include "ce_video.h"
#include "ce_log.h"
#include "ce_config.h"
#include "ce_lang.h"
#include "ce_bmpfont.h"
#include "ce_fileopen.h"
#include "ce_resource.h"
#include "ce_input.h"

#include <string.h>
#include <wchar.h>

static CeScaleMode s_scaleMode  = CE_SCALE_X2; /* matches pre-Video-Config behaviour (always stretch-to-fill) */
/* "Color Correction" - maps to the core's gpsp_color_correction core
 * option (adjusts output colors to match real GBA hardware's LCD, off by
 * default matching the core's own built-in default). Reuses the same
 * dialog slot the sister PopSNES / PopSG ports used for their own
 * "Transparency Effects"/"No Sprite Limit" checkbox - see
 * CeVideoEnvGetVariable below. gpSP's other simple on/off option,
 * gpsp_frame_mixing (interframe blending), is intentionally left
 * unanswered for this first bring-up (core falls back to its own
 * "disabled" default) rather than adding a second checkbox control. */
static int         s_colorCorrection = 0;
/* Frame Skip (ported unchanged from the sister PopSG port, range
 * 0..30): 0 = off (never skips); 1..30 = the maximum number of
 * consecutive frames the core is allowed to skip while it's actually
 * falling behind
 * (gpsp_frameskip "auto" - the core's own audio-buffer-underrun signal,
 * see init_frameskip()/RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK
 * in libretro.c), enforced against the core's own fixed FRAMESKIP_MAX
 * (libretro.c, 30; PicoDrive's is 60) by
 * CeVideoFrameSkipOverrideStatus()/NotifyRendered() below - see
 * ce_video.h and ce_main.c's WinMain loop. At 30 this dial's own cap and
 * the core's internal one coincide, so OverrideStatus() never actually
 * needs to intervene - the core's own FRAMESKIP_MAX does the job on its
 * own at that setting. gpsp_frameskip_threshold/_interval (used only by
 * the "auto_threshold"/"fixed_interval" modes) are intentionally left
 * unanswered - this dial only ever requests plain "auto".
 *
 * Default is 4 (not 0): rounds 34/35's investigation established that on
 * this device the emulator can't hit 59.73fps at frameskip 0 and that
 * frameskip is the only practical speed lever, so new installs ship with
 * it already on. It was 4 up to v1.0.8; lowered to 2 in v1.0.9 after the
 * author played at 2 on the PW-G5300 and found it comfortable, fighting
 * games included (subjective, no log - see the dev notes for v1.0.9,
 * 2026-10-12). Raised back to 4 in v1.1.3: on the PW-SH2 and PW-SH5,
 * launched as an add-on app, more frame skip made games easier to play
 * (see the dev notes for v1.1.3, 2026-10-28). Existing PopGBA.cfg files
 * keep whatever VideoFrameSkip they saved; a user who wants 0 can still
 * dial it down in Video Config and that choice persists. */
static int         s_frameSkip  = 4;
/* Skip Mode (v1.4.0): 0 = Auto (the dial above, unchanged), 1 = Manual -
 * always skip s_frameSkipManual frames after every drawn one (Off/1..9,
 * e.g. 2 = draw 1 frame in 3) whether or not the emulation is behind.
 * Each mode keeps its own number so switching modes doesn't change what
 * the other one means. Saved as "VideoFrameSkipMode"/"VideoFrameSkipManual";
 * a config file from before v1.4.0 has neither line and stays on Auto
 * with its old number. Manual is driven from the CE side through the same
 * audio-buffer-status callback trick as Auto's cap - see
 * CeVideoFrameSkipOverrideStatus() - so the core stays on plain "auto"
 * (the core's own "fixed_interval" mode is not used). */
#define CE_FRAMESKIP_MODE_AUTO    0
#define CE_FRAMESKIP_MODE_MANUAL  1
#define CE_FRAMESKIP_AUTO_MAX     30
#define CE_FRAMESKIP_MANUAL_MAX   9
static int         s_frameSkipMode   = CE_FRAMESKIP_MODE_AUTO;
static int         s_frameSkipManual = 1;
static int         s_frameSkipConsecutive = 0; /* frames skipped in a row since the last real render - see CeVideoFrameSkipOverrideStatus/NotifyRendered */

/* Dynamic recompiler (JIT) toggle - maps to the core's gpsp_drc core
 * option (libretro_core_options.h, #if defined(HAVE_DYNAREC) - this
 * build now defines it, see CE/Makefile and the dev notes' dynarec round).
 * Default ON (round 60, restoring round 43's intent): the three JP ROMs
 * that crashed/hung under the JIT with the old CE-veneer core - Sweet
 * Cookie Pie (ABGJ), Tales of Phantasia (AN8J) and SMT Devil Children
 * Honoo no Sho (BDHJ) - are all confirmed working on hardware after the
 * move to the then-current libretro/gpsp core (upstream commit 8d268a6),
 * where repeated patching of the older core had not fixed them. Which
 * part of the newer core fixed them was not pinned down (see the dev
 * notes rounds 54-60). Interpreter fallback stays available: set
 * "VideoDynarec=0" in PopGBA.cfg by hand (no Video Config dialog checkbox
 * - that dialog has no free row without a resize, see ce_res.rc).
 * CeConfigGetInt below uses this initializer only as the missing-key
 * default, so changing it later only affects a PopGBA.cfg without a
 * VideoDynarec line. CeVideoSaveConfig() writes that line whenever Video
 * Config is closed (OK or Back), so a released version's cfg may already
 * carry one, and it keeps its saved value. The translation caches are
 * plain .bss static arrays;
 * platform_cache_sync() (cpu_threaded.c, CacheSync(CACHE_SYNC_ALL) shim)
 * is the only platform-specific bit. */
static int         s_dynarec = 1;

/* Main menu key: VK code of a key that opens the main menu during play,
 * the same as tapping the screen (ce_main.c's WinMain loop opens it when
 * the key is released). 0 = none, the default. Takes priority over an
 * Input Config button bound to the same key (ce_input.c's CeInputPoll). */
static int         s_menuKey    = 0;

static int s_dirty = 0; /* consumed by CeVideoConsumeDirty() - see ce_video.h */

void CeVideoInit(void)
{
    int savedScaleMode;

    savedScaleMode  = CeConfigGetInt("VideoScaleMode", (int)s_scaleMode);
    switch (savedScaleMode)
    {
    case CE_SCALE_1TO1:
    case CE_SCALE_X2:
        s_scaleMode = (CeScaleMode)savedScaleMode;
        break;
    default:
        /* Unrecognised value - either a corrupt config file, or a
         * config saved by an older build that still had the
         * Fullscreen/Halfstretch modes (values 2/3, retired once Scale
         * became a plain x1/x2 toggle). */
        s_scaleMode = CE_SCALE_X2;
        break;
    }
    s_colorCorrection  = CeConfigGetInt("VideoColorCorrection", s_colorCorrection);
    s_frameSkip     = CeConfigGetInt("VideoFrameSkip", s_frameSkip);
    s_frameSkipMode = CeConfigGetInt("VideoFrameSkipMode", s_frameSkipMode);
    if (s_frameSkipMode != CE_FRAMESKIP_MODE_MANUAL)
        s_frameSkipMode = CE_FRAMESKIP_MODE_AUTO; /* missing (pre-v1.4.0 file) or unknown value */
    s_frameSkipManual = CeConfigGetInt("VideoFrameSkipManual", s_frameSkipManual);
    if (s_frameSkipManual < 0 || s_frameSkipManual > CE_FRAMESKIP_MANUAL_MAX)
        s_frameSkipManual = 1;
    s_dynarec       = CeConfigGetInt("VideoDynarec", s_dynarec);
    s_menuKey       = CeConfigGetInt("VideoMenuKey", s_menuKey);
    if (s_menuKey < 0 || s_menuKey > 0xFF)
        s_menuKey = 0; /* not a VK code - treat as none */

    /* "Enable Debug Log" checkbox (default off) - applied here so it's in
     * effect before most CeLog() calls. WinMain calls CeVideoInit() right
     * after CeConfigLoad(). See ce_log.h. */
    CeLogSetEnabled(CeConfigGetInt("DebugLogEnabled", 0));

    CeLog("CeVideoInit: loaded scaleMode=%d colorCorrection=%d frameSkip=%d frameSkipMode=%d frameSkipManual=%d dynarec=%d debugLog=%d menuKey=0x%02X from config file",
          (int)s_scaleMode, s_colorCorrection, s_frameSkip, s_frameSkipMode, s_frameSkipManual, s_dynarec, CeLogIsEnabled(), (unsigned)s_menuKey);
}

/* Registry-based persistence (samDesired/RegFlushKey lessons of the
 * sister PopSNES port's rounds 3/8) didn't survive an actual power-off on
 * this device (that port's round 9 user report) - now goes through
 * ce_config.c's plain config file instead, same as ce_input.c/ce_audio.c. */
static void CeVideoSaveConfig(void)
{
    CeConfigSetInt("VideoScaleMode", (int)s_scaleMode);
    CeConfigSetInt("VideoColorCorrection", s_colorCorrection);
    CeConfigSetInt("VideoFrameSkip", s_frameSkip);
    CeConfigSetInt("VideoFrameSkipMode", s_frameSkipMode);
    CeConfigSetInt("VideoFrameSkipManual", s_frameSkipManual);
    CeConfigSetInt("VideoDynarec", s_dynarec);
    CeConfigSetInt("DebugLogEnabled", CeLogIsEnabled());
    CeConfigSetInt("VideoMenuKey", s_menuKey);
    CeConfigSave();

    CeLog("CeVideoSaveConfig: saved scaleMode=%d colorCorrection=%d frameSkip=%d frameSkipMode=%d frameSkipManual=%d dynarec=%d debugLog=%d menuKey=0x%02X",
          (int)s_scaleMode, s_colorCorrection, s_frameSkip, s_frameSkipMode, s_frameSkipManual, s_dynarec, CeLogIsEnabled(), (unsigned)s_menuKey);
}

CeScaleMode CeVideoGetScaleMode(void)
{
    return s_scaleMode;
}

int CeVideoGetMenuKey(void)
{
    return s_menuKey;
}

/* gpSP's own libretro core-option keys (see libretro_core_options.h and
 * check_variables() in libretro.c), plus "gpsp_save_method", which the
 * current core no longer has (see below) - gpSP has no region option (GBA has
 * no PAL/NTSC region concept the way Genesis/SNES do), so unlike the
 * sister PopSG port there is no third "*_region" key to answer
 * here. */
int CeVideoEnvGetVariable(const char *key, const char **outValue)
{
    if (strcmp(key, "gpsp_color_correction") == 0)
    {
        *outValue = s_colorCorrection ? "enabled" : "disabled";
        return 1;
    }

    if (strcmp(key, "gpsp_frameskip") == 0)
    {
        /* Plain "auto": skip on the core's own raw audio-underrun signal
         * (see init_frameskip()/retro_run() in libretro.c) -
         * CeVideoFrameSkipOverrideStatus()/NotifyRendered() (see
         * ce_video.h and ce_main.c's WinMain loop) cap how many of those
         * skips can happen in a row at s_frameSkip, since the core's own
         * internal cap (FRAMESKIP_MAX, 30) is fixed and not adjustable
         * here. */
        int skipOn = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? (s_frameSkipManual > 0) : (s_frameSkip > 0);
        /* Manual also asks for "auto": that keeps the core's
         * audio-buffer-status callback registered, and
         * CeVideoFrameSkipOverrideStatus() then tells it which frames
         * to skip. */
        *outValue = skipOn ? "auto" : "disabled";
        return 1;
    }

    if (strcmp(key, "gpsp_drc") == 0)
    {
        /* See s_dynarec's declaration above for why this is config-file-
         * only (no Video Config checkbox yet) and defaults on. */
        *outValue = s_dynarec ? "enabled" : "disabled";
        return 1;
    }

    if (strcmp(key, "gpsp_save_method") == 0)
    {
        /* The current core has no "gpsp_save_method" option (nor a
         * use_libretro_save_method switch) and never asks for this key,
         * so this answer changes nothing. retro_get_memory_data/
         * size(RETRO_MEMORY_SAVE_RAM) in libretro.c always return the
         * cart's SRAM/Flash/EEPROM buffer (gamepak_backup, a fixed
         * 128KiB) directly, which is what ce_main.c's CeLoadSram/
         * CeSaveSram already expect - same generic RETRO_MEMORY_SAVE_RAM
         * path every sister CE port uses. */
        *outValue = "libretro";
        return 1;
    }

    return 0;
}

int CeVideoConsumeDirty(void)
{
    int wasDirty = s_dirty;
    s_dirty = 0;
    return wasDirty;
}

const char *CeVideoGetFrameSkipModeName(void)
{
    return (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? "manual" : "auto";
}

int CeVideoGetFrameSkipNumber(void)
{
    return (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? s_frameSkipManual : s_frameSkip;
}

/* Skip Mode / numbers as they were when Video Config opened - compared at
 * close to log a change (v1.4.0, so the debug log alone shows which
 * setting each stretch of perf lines ran with). */
static int s_dlgOpenFsMode, s_dlgOpenFsAuto, s_dlgOpenFsManual;

int CeVideoFrameSkipOverrideStatus(int *active, unsigned *occupancyPercent, int *underrunLikely)
{
    if (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL)
    {
        if (s_frameSkipManual <= 0)
            return 0; /* Off - the core isn't skipping anyway */
        /* "Active and underrunning" makes the core's FRAMESKIP_AUTO skip
         * this frame; "not active" makes it draw. */
        *occupancyPercent = 0;
        if (s_frameSkipConsecutive < s_frameSkipManual)
        {
            *active = 1;
            *underrunLikely = 1;
        }
        else
        {
            *active = 0;
            *underrunLikely = 0;
        }
        return 1;
    }

    if (s_frameSkip > 0 && s_frameSkipConsecutive >= s_frameSkip)
    {
        /* Auto's cap reached - draw this one frame. */
        *active = 0;
        *occupancyPercent = 0;
        *underrunLikely = 0;
        return 1;
    }
    return 0;
}

void CeVideoFrameSkipNotifyRendered(int rendered)
{
    s_frameSkipConsecutive = rendered ? 0 : (s_frameSkipConsecutive + 1);
}

/* ------------------------------------------------------------------ */
/* Dialog                                                              */
/* ------------------------------------------------------------------ */

/* Display order for the Scale spinner (round 21, user request; narrowed
 * from 4 states to a plain x1/x2 toggle in a later round - GBA is a
 * fixed 240x160 source and this device's 480x320 display is an exact
 * 2x of that on both axes, so the intermediate Fullscreen/Halfstretch
 * aspect-ratio compromises those sister ports' variable-resolution
 * sources needed never actually did anything different from a plain x2
 * stretch here). Left/Right just flip between the two, same wraparound
 * left/right-only interaction as Sound Config's Bits/Quality pairs. */
static const CeScaleMode kScaleOrder[2] = { CE_SCALE_1TO1, CE_SCALE_X2 };
static const wchar_t *kScaleLabels[2] = { L"x1", L"x2" };
#define CE_SCALE_CHOICE_COUNT 2

static int ScaleModeToIndex(CeScaleMode m)
{
    int i;
    for (i = 0; i < CE_SCALE_CHOICE_COUNT; i++)
        if (kScaleOrder[i] == m)
            return i;
    return 0; /* fallback: x1 */
}

static void UpdateScaleLabel(HWND hDlg)
{
    SetWindowTextW(GetDlgItem(hDlg, IDC_VC_SCALE_VALUE), kScaleLabels[ScaleModeToIndex(s_scaleMode)]);
}

static void StepScaleMode(HWND hDlg, int delta)
{
    int idx = (ScaleModeToIndex(s_scaleMode) + delta + CE_SCALE_CHOICE_COUNT) % CE_SCALE_CHOICE_COUNT;
    s_scaleMode = kScaleOrder[idx];
    UpdateScaleLabel(hDlg);
}

/* IDC_VC_JAPANESE's own value readout (round 24, replacing a fixed
 * "English" CHECKBOX caption - see ce_resource.h) - romaji instead of a
 * translated string, so unlike every other label this function touches
 * *nothing* CeLangIsJapanese() gates: it reads the same "GAIKOKU-
 * English" / "NIHON-Japanese" pair whichever language is actually on
 * screen, and needs no jptahoma.ttc glyphs to render correctly if the
 * reader is currently looking at the Japanese UI. Same "leave it
 * alone in ApplyVideoConfigLanguage" treatment as the Scale/Frame Skip
 * value readouts (kScaleLabels, "Off"/a number) - see this dialog's own
 * ApplyVideoConfigLanguage. */
static void UpdateLanguageLabel(HWND hDlg)
{
    /* Since the switch to the Shinonome bitmap font (ce_bmpfont.c) this
     * can show the real language names - IDC_VC_JAPANESE is BS_OWNERDRAW
     * and CeBmpFontDrawOwnerButton() reads this text back with
     * GetWindowTextW() and renders it, Japanese included. No
     * jptahoma.ttc / font-load-failure fallback to reason about any
     * more. */
    SetWindowTextW(GetDlgItem(hDlg, IDC_VC_JAPANESE),
                   CeLangIsJapanese() ? L"\x65e5\x672c\x8a9e" /* 日本語 */ : L"English");
}

/* The Frame Skip row shows and steps whichever number the Skip Mode row
 * has selected: Auto's 0..30 or Manual's 0..9 (0 = Off in both). */
static void UpdateFrameSkipLabel(HWND hDlg)
{
    wchar_t text[8];
    int value = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? s_frameSkipManual : s_frameSkip;
    if (value <= 0)
        _snwprintf(text, 8, L"Off");
    else
        _snwprintf(text, 8, L"%d", value);
    SetWindowTextW(GetDlgItem(hDlg, IDC_VC_FRAMESKIP_LABEL), text);
}

static void StepFrameSkip(HWND hDlg, int delta)
{
    int *value = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? &s_frameSkipManual : &s_frameSkip;
    int max    = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? CE_FRAMESKIP_MANUAL_MAX : CE_FRAMESKIP_AUTO_MAX;
    int next   = *value + delta;

    if (next < 0)
        next = 0;
    if (next > max)
        next = max;
    *value = next;
    UpdateFrameSkipLabel(hDlg);
}

static void UpdateFrameSkipModeLabel(HWND hDlg)
{
    const wchar_t *text;
    if (CeLangIsJapanese())
        text = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? L"\x624b\x52d5" /* 手動 */ : L"\x81ea\x52d5" /* 自動 */;
    else
        text = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? L"Manual" : L"Auto";
    SetWindowTextW(GetDlgItem(hDlg, IDC_VC_FSMODE_VALUE), text);
}

/* Two-state, like the language row: "-", "+", Left and Right all flip it. */
static void ToggleFrameSkipMode(HWND hDlg)
{
    s_frameSkipMode = (s_frameSkipMode == CE_FRAMESKIP_MODE_MANUAL) ? CE_FRAMESKIP_MODE_AUTO : CE_FRAMESKIP_MODE_MANUAL;
    UpdateFrameSkipModeLabel(hDlg);
    UpdateFrameSkipLabel(hDlg);
}

/* Auto-repeat for the Frame Skip -/+ buttons (user request: stepping
 * from 0 to 30 one tap at a time is tiring). Standard WinCE PUSHBUTTON
 * controls don't auto-repeat on their own, so both buttons are
 * subclassed in WM_INITDIALOG to watch WM_LBUTTONDOWN/UP directly: press
 * starts a one-shot timer at FRAMESKIP_REPEAT_INITIAL_MS, its first fire
 * switches the same timer to the faster FRAMESKIP_REPEAT_INTERVAL_MS
 * cadence (so a quick tap doesn't also trigger a repeat), and each
 * subsequent fire steps s_frameSkip once. WM_LBUTTONUP/WM_CAPTURECHANGED
 * (capture is held by the button itself once pressed, so these always
 * reach it even if a finger drags off the button on this touch device)
 * kill the timer. The button's own BN_CLICKED (handled below, unchanged)
 * still fires once on release for a normal click - if a hold happened to
 * land exactly on a repeat tick just before release, that's at most one
 * extra step out of 0..30, not worth suppressing. Both buttons are
 * standard BUTTON-class controls, so they share one original window
 * proc address; it's re-fetched from IDC_VC_FRAMESKIP_UP each time the
 * dialog opens rather than cached process-wide. Neither button is
 * WS_TABSTOP (ce_res.rc) - touch-only, like Sound Config's own -/+
 * pairs, so VideoCtrlProc below never subclasses these two; the value
 * readout between them (IDC_VC_FRAMESKIP_LABEL) is the WS_TABSTOP
 * stand-in for physical-key adjustment, same split the earlier prototype uses for its
 * own -/+ pairs. */
#define FRAMESKIP_REPEAT_TIMER_ID     1
#define FRAMESKIP_REPEAT_INITIAL_MS   500
#define FRAMESKIP_REPEAT_INTERVAL_MS  120

static WNDPROC s_origFrameSkipBtnProc = NULL;
static int     s_frameSkipRepeatDir   = 0; /* +1 = up, -1 = down, 0 = not held */
static int     s_frameSkipRepeatFast  = 0; /* 0 until the initial-delay timer has fired once */

static LRESULT CALLBACK FrameSkipButtonSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_LBUTTONDOWN:
        s_frameSkipRepeatDir  = (GetDlgCtrlID(hwnd) == IDC_VC_FRAMESKIP_UP) ? 1 : -1;
        s_frameSkipRepeatFast = 0;
        SetTimer(hwnd, FRAMESKIP_REPEAT_TIMER_ID, FRAMESKIP_REPEAT_INITIAL_MS, NULL);
        break;

    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        KillTimer(hwnd, FRAMESKIP_REPEAT_TIMER_ID);
        s_frameSkipRepeatDir = 0;
        break;

    case WM_TIMER:
        if (wParam == FRAMESKIP_REPEAT_TIMER_ID && s_frameSkipRepeatDir != 0)
        {
            if (!s_frameSkipRepeatFast)
            {
                s_frameSkipRepeatFast = 1;
                SetTimer(hwnd, FRAMESKIP_REPEAT_TIMER_ID, FRAMESKIP_REPEAT_INTERVAL_MS, NULL);
            }

            StepFrameSkip(GetParent(hwnd), s_frameSkipRepeatDir);
        }
        break;
    }

    return CallWindowProc(s_origFrameSkipBtnProc, hwnd, msg, wParam, lParam);
}

/* Main menu key button (IDC_VC_MENUKEY). Pressing it (tap or decide)
 * waits for a key the same way an Input Config remap button does (see
 * ce_input.c's InputBtnCtrlProc): while waiting, the next WM_KEYDOWN of
 * any key - Back (Esc), decide (Enter) and Previous included - becomes
 * the main menu key, ahead of this dialog's own navigation and close
 * keys. Unlike Input Config, the wait times out: the button counts down
 * "Press key (5)" ... "(1)" once a second and sets the key to none when
 * it reaches 0. Pressing the button again or closing the dialog while
 * waiting cancels and keeps the previous key. The timer lives on the
 * dialog window (FRAMESKIP_REPEAT_TIMER_ID is on the -/+ buttons). */
#define MENUKEY_TIMER_ID       2
#define MENUKEY_TIMEOUT_SEC    5

static int s_menuKeyWaiting   = 0; /* 1 while the button waits for a key */
static int s_menuKeySecsLeft  = 0;

/* The key just captured, until its WM_KEYUP arrives. The rest of that
 * key press must not reach the native BUTTON control afterwards. Space
 * in particular: a push button treats a Space key-up (or its WM_CHAR) as
 * a click, so without this the captured Space came back as BN_CLICKED on
 * IDC_VC_MENUKEY - which, no longer waiting, started a new wait ("Press
 * key (5)" again) instead of showing "Space" (PW-SH2/SH5 have a Space
 * key). Auto-repeat WM_KEYDOWNs of the same key are dropped too.
 *
 * PW-SH2 started from CeOpener (800x480) sends a Space press as a
 * WM_KEYDOWN with VK code 0 (scan code 0) plus WM_CHAR 0x20 - sometimes
 * hundreds of ms late - while its WM_KEYUP still carries VK_SPACE
 * (hardware log, 2026-11-14). So while waiting, a VK-0 WM_KEYDOWN is not
 * a key: it only sets s_menuKeyVk0Down, and the next WM_KEYUP with a real
 * VK code is captured instead. WM_CHAR never reaches IDC_VC_MENUKEY's
 * native proc, and for MENUKEY_IGNORE_MS after any key capture a late
 * VK-0 WM_KEYDOWN and BN_CLICKED on IDC_VC_MENUKEY are ignored. */
static int   s_menuKeySwallowVk   = 0;
static int   s_menuKeyVk0Down     = 0; /* a VK-0 WM_KEYDOWN arrived during this wait */
static int   s_menuKeyCaptured    = 0; /* a key was captured since the dialog opened */
static DWORD s_menuKeyCaptureTick = 0; /* when (valid while s_menuKeyCaptured) */
#define MENUKEY_IGNORE_MS  1000

static int MenuKeyJustCaptured(void)
{
    return s_menuKeyCaptured && GetTickCount() - s_menuKeyCaptureTick < MENUKEY_IGNORE_MS;
}

static void UpdateMenuKeyLabel(HWND hDlg)
{
    wchar_t text[32];

    if (s_menuKeyWaiting)
        _snwprintf(text, 32, L"Press key (%d)", s_menuKeySecsLeft);
    else
        wcsncpy(text, CeInputVkLabel(s_menuKey), 32);
    text[31] = L'\0';
    SetWindowTextW(GetDlgItem(hDlg, IDC_VC_MENUKEY), text);
}

static void BeginMenuKeyWait(HWND hDlg)
{
    s_menuKeyWaiting  = 1;
    s_menuKeyVk0Down  = 0;
    s_menuKeySecsLeft = MENUKEY_TIMEOUT_SEC;
    SetTimer(hDlg, MENUKEY_TIMER_ID, 1000, NULL);
    UpdateMenuKeyLabel(hDlg);
    CeLog("VideoConfig: menu key wait started (current 0x%02X)", (unsigned)s_menuKey);
}

/* Ends the wait without changing s_menuKey (cancel, or after the caller
 * has already stored the new key). */
static void EndMenuKeyWait(HWND hDlg)
{
    if (!s_menuKeyWaiting)
        return;
    KillTimer(hDlg, MENUKEY_TIMER_ID);
    s_menuKeyWaiting = 0;
    UpdateMenuKeyLabel(hDlg);
}

/* vk = 0 is the 5-second time-out. keyIsUp: captured from the WM_KEYUP
 * (the CeOpener case above), so there is no key-up left to swallow. */
static void CaptureMenuKey(HWND hDlg, int vk, int keyIsUp)
{
    if (vk != 0)
    {
        /* Captured from a key press (not the time-out) - see
         * s_menuKeySwallowVk. */
        s_menuKeySwallowVk   = keyIsUp ? 0 : vk;
        s_menuKeyCaptured    = 1;
        s_menuKeyCaptureTick = GetTickCount();
    }
    s_menuKey = vk;
    CeLog("VideoConfig: menu key set to 0x%02X%s", (unsigned)vk, keyIsUp ? " (from key-up)" : "");
    EndMenuKeyWait(hDlg);
}

/* Cached once per fresh dialog instance (WM_INITDIALOG, before
 * ApplyVideoConfigLanguage() ever has a chance to overwrite a control's
 * font with the Japanese one) - unlike Input/Sound Config, this
 * dialog's own IDC_VC_JAPANESE spinner can flip languages again while
 * still open, so re-querying IDOK's *current* font at that point would
 * return the Japanese font instead of the original template font. */
static void  RefreshVideoConfigLanguage(HWND hDlg);
static void  ToggleLanguage(HWND hDlg);

/* Labels repainted by WM_PAINT via CeBmpFontPaintLabel() - "Scale:" is
 * never translated but still needs a real ID + hide-and-repaint cycle
 * like ce_input.c's A/B labels (see ce_resource.h). Every PUSHBUTTON/
 * CHECKBOX in this dialog is BS_OWNERDRAW and redraws itself from
 * WM_DRAWITEM instead. */
static const int kVideoLabelIds[] = { IDC_VC_LBL_SCALE, IDC_VC_LBL_FSMODE, IDC_VC_LBL_FRAMESKIP, IDC_VC_LBL_MENUKEY };
#define CE_VIDEO_LABEL_COUNT (sizeof(kVideoLabelIds) / sizeof(kVideoLabelIds[0]))

/* Physical-key focus chain for this dialog: Scale -> Transparency ->
 * Frame Skip -> language spinner -> Open Last Folder -> OK, wrapping
 * back to Scale - same technique and the same reason as an earlier
 * prototype's MiscNeighbor/MiscCtrlProc (see that prototype's source):
 * this device's dialog manager doesn't reliably move focus with the
 * arrow keys between dissimilar control types, and always routes decide
 * (Enter) to the DEFPUSHBUTTON (OK) regardless of what's actually
 * focused unless a control claims WANTALLKEYS and handles it itself -
 * OK included, so it can participate in the wrap instead of being an
 * arrow-key dead end. */
#define WM_SETVIDEOFOCUS (WM_APP + 202)

static int VideoNeighborDown(int id)
{
    switch (id)
    {
    case IDC_VC_SCALE_VALUE:       return IDC_VC_COLORCORRECT;
    case IDC_VC_COLORCORRECT:      return IDC_VC_FSMODE_VALUE;
    case IDC_VC_FSMODE_VALUE:      return IDC_VC_FRAMESKIP_LABEL;
    case IDC_VC_FRAMESKIP_LABEL:   return IDC_VC_JAPANESE;
    case IDC_VC_JAPANESE:          return IDC_VC_DEBUGLOG;
    case IDC_VC_DEBUGLOG:          return IDC_VC_MENUKEY;
    case IDC_VC_MENUKEY:           return IDOK;
    case IDOK:                     return IDC_VC_SCALE_VALUE;
    }
    return id;
}

static int VideoNeighborUp(int id)
{
    switch (id)
    {
    case IDC_VC_SCALE_VALUE:       return IDOK;
    case IDC_VC_COLORCORRECT:      return IDC_VC_SCALE_VALUE;
    case IDC_VC_FSMODE_VALUE:      return IDC_VC_COLORCORRECT;
    case IDC_VC_FRAMESKIP_LABEL:   return IDC_VC_FSMODE_VALUE;
    case IDC_VC_JAPANESE:          return IDC_VC_FRAMESKIP_LABEL;
    case IDC_VC_DEBUGLOG:          return IDC_VC_JAPANESE;
    case IDC_VC_MENUKEY:           return IDC_VC_DEBUGLOG;
    case IDOK:                     return IDC_VC_MENUKEY;
    }
    return id;
}

static WNDPROC s_pVideoOrigProc = NULL;

/* Subclasses the Scale value readout, Transparency, the Frame Skip value
 * readout, the language spinner, Open Last Folder and OK - claims every
 * key unconditionally (DLGC_WANTARROWS | DLGC_WANTALLKEYS), same blanket
 * approach as the earlier prototype's MiscCtrlProc/SoundCtrlProc for the reasons given
 * in VideoNeighborDown's comment above. Unclaimed keys still fall
 * through to the native BUTTON control via CallWindowProc at the
 * bottom. */
static LRESULT CALLBACK VideoCtrlProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    int id = GetDlgCtrlID(hWnd);

    if (message == WM_GETDLGCODE)
    {
        return DLGC_WANTARROWS | DLGC_WANTALLKEYS;
    }

    /* The rest of the key press that was just captured as the main menu
     * key, and the CeOpener VK-0 press - see s_menuKeySwallowVk. */
    if (message == WM_CHAR &&
        (id == IDC_VC_MENUKEY || s_menuKeyWaiting || s_menuKeySwallowVk != 0 || MenuKeyJustCaptured()))
        return 0;
    if (s_menuKeySwallowVk != 0)
    {
        if (message == WM_KEYUP && (int)wParam == s_menuKeySwallowVk)
        {
            s_menuKeySwallowVk = 0;
            return 0;
        }
        if (message == WM_KEYDOWN && (int)wParam == s_menuKeySwallowVk && !s_menuKeyWaiting)
            return 0; /* auto-repeat */
    }
    if (message == WM_KEYDOWN && wParam == 0 && !s_menuKeyWaiting && MenuKeyJustCaptured())
        return 0; /* the late CeOpener VK-0 press of the key just captured */

    if (s_menuKeyWaiting && message == WM_KEYUP && s_menuKeyVk0Down && wParam != 0)
    {
        /* CeOpener: the press came as VK 0, the release has the real key. */
        CaptureMenuKey(GetParent(hWnd), (int)wParam, 1);
        if (id != IDC_VC_MENUKEY)
            SetFocus(GetDlgItem(GetParent(hWnd), IDC_VC_MENUKEY));
        return 0;
    }

    if (message == WM_KEYDOWN)
    {
        /* Waiting for the main menu key: any key at all is the new key,
         * before navigation and Back/decide - same priority as Input
         * Config's InputBtnCtrlProc. Checked on every subclassed control,
         * not only IDC_VC_MENUKEY, so a key can't close the dialog or move
         * on while the countdown is showing even if focus went elsewhere. */
        if (s_menuKeyWaiting)
        {
            if (wParam == 0)
            {
                /* Not a key - wait for its WM_KEYUP (see above). */
                s_menuKeyVk0Down = 1;
                return 0;
            }
            CaptureMenuKey(GetParent(hWnd), (int)wParam, 0);
            if (id != IDC_VC_MENUKEY)
                SetFocus(GetDlgItem(GetParent(hWnd), IDC_VC_MENUKEY));
            return 0;
        }

        switch (wParam)
        {
        case VK_UP:
            SetFocus(GetDlgItem(GetParent(hWnd), VideoNeighborUp(id)));
            return 0;

        case VK_DOWN:
            SetFocus(GetDlgItem(GetParent(hWnd), VideoNeighborDown(id)));
            return 0;

        case VK_LEFT:
        case VK_RIGHT:
            if (id == IDC_VC_SCALE_VALUE)
            {
                StepScaleMode(GetParent(hWnd), (wParam == VK_LEFT) ? -1 : 1);
            }
            else if (id == IDC_VC_FSMODE_VALUE)
            {
                ToggleFrameSkipMode(GetParent(hWnd));
            }
            else if (id == IDC_VC_FRAMESKIP_LABEL)
            {
                StepFrameSkip(GetParent(hWnd), (wParam == VK_LEFT) ? -1 : 1);
            }
            else if (id == IDC_VC_JAPANESE)
            {
                /* Two-state toggle - Left and Right both just flip it,
                 * same reasoning as ToggleLanguage's own comment. */
                ToggleLanguage(GetParent(hWnd));
            }
            return 0;

        case VK_RETURN:
            if (id == IDC_VC_SCALE_VALUE || id == IDC_VC_FSMODE_VALUE || id == IDC_VC_FRAMESKIP_LABEL || id == IDC_VC_JAPANESE)
            {
                /* Spinner, not a toggle - decide just moves on, same as
                 * Sound Config's own value spinners. */
                SetFocus(GetDlgItem(GetParent(hWnd), VideoNeighborDown(id)));
            }
            else if (id == IDC_VC_COLORCORRECT)
            {
                /* Toggle the real backing bool and repaint - BM_GETCHECK/
                 * BM_SETCHECK don't work as a state store once the
                 * checkbox is BS_OWNERDRAW (see CeBmpFontDrawOwnerCheckbox()'s
                 * header comment). */
                s_colorCorrection = !s_colorCorrection;
                InvalidateRect(hWnd, NULL, TRUE);
            }
            else if (id == IDC_VC_DEBUGLOG)
            {
                CeLogSetEnabled(!CeLogIsEnabled());
                InvalidateRect(hWnd, NULL, TRUE);
            }
            else if (id == IDC_VC_MENUKEY)
            {
                /* Not waiting (handled above) - decide starts the wait,
                 * the same as a tap (see WM_COMMAND below). */
                BeginMenuKeyWait(GetParent(hWnd));
            }
            else if (id == IDOK)
            {
                /* IDOK is subclassed too now (for the Up/Down wrap), so
                 * its own decide press has to be forwarded explicitly
                 * instead of falling through with no effect. */
                SendMessage(GetParent(hWnd), WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), (LPARAM)hWnd);
            }
            return 0;

        case VK_ESCAPE:
            /* Claiming WANTALLKEYS above means this control, not the
             * dialog manager, now sees the physical Back key too -
             * without this it would silently do nothing while focus was
             * on one of these controls, instead of committing and
             * closing like OK does (see IDOK/IDCANCEL below). */
            SendMessage(GetParent(hWnd), WM_COMMAND, MAKEWPARAM(IDCANCEL, 0), (LPARAM)hWnd);
            return 0;
        }
    }

    return CallWindowProc(s_pVideoOrigProc, hWnd, message, wParam, lParam);
}

/* One-shot at WM_INITDIALOG, and again right after IDC_VC_JAPANESE is
 * toggled so this still-open dialog reflects the change immediately
 * instead of only the next time it's reopened. The "Scale:" caption and
 * the four scale-mode radio captions (1:1/Expand/Full screen 1:1/Expand
 * half) are deliberately left untranslated even in Japanese mode - see
 * ce_resource.h's comment on IDC_VC_LBL_FRAMESKIP. */
static void ApplyVideoConfigLanguage(HWND hDlg)
{
    unsigned i;

    if (CeLangIsJapanese())
    {
        SetDlgItemTextW(hDlg, IDC_VC_COLORCORRECT,   L"\x8272\x8abf\x88dc\x6b63"); /* 色調補正 */
        SetDlgItemTextW(hDlg, IDC_VC_LBL_FSMODE,     L"\x30b9\x30ad\x30c3\x30d7\x306e\x65b9\x6cd5\x3a"); /* スキップの方法: */
        SetDlgItemTextW(hDlg, IDC_VC_LBL_FRAMESKIP,  L"\x30d5\x30ec\x30fc\x30e0\x30b9\x30ad\x30c3\x30d7\x3a"); /* フレームスキップ: */
        SetDlgItemTextW(hDlg, IDC_VC_DEBUGLOG,       L"\x30c7\x30d0\x30c3\x30b0\x30ed\x30b0\x3092\x6709\x52b9\x306b\x3059\x308b"); /* デバッグログを有効にする */
        SetDlgItemTextW(hDlg, IDC_VC_LBL_MENUKEY,    L"\x30e1\x30a4\x30f3\x30e1\x30cb\x30e5\x30fc\x30ad\x30fc\x3a"); /* メインメニューキー: */
        SetDlgItemTextW(hDlg, IDOK,     L"\x6c7a\x5b9a");                            /* 決定 */
    }
    else
    {
        SetDlgItemTextW(hDlg, IDC_VC_COLORCORRECT,   L"Color Correction");
        SetDlgItemTextW(hDlg, IDC_VC_LBL_FSMODE,     L"Skip Mode:");
        SetDlgItemTextW(hDlg, IDC_VC_LBL_FRAMESKIP,  L"Frame Skip:");
        SetDlgItemTextW(hDlg, IDC_VC_DEBUGLOG,       L"Enable Debug Log");
        SetDlgItemTextW(hDlg, IDC_VC_LBL_MENUKEY,    L"Main Menu Key:");
        SetDlgItemTextW(hDlg, IDOK,     L"OK");
    }

    /* IDC_VC_COLORCORRECT/IDC_VC_DEBUGLOG (CHECKBOX)
     * and IDOK (PUSHBUTTON) are BS_OWNERDRAW - their text set above is read
     * straight back out by WM_DRAWITEM via GetWindowTextW(), nothing to
     * hide. IDC_VC_JAPANESE is left out of both branches (UpdateLanguage
     * Label owns its text). The plain LTEXT captions are hidden here and
     * repainted by WM_PAINT via CeBmpFontPaintLabel(). */
    for (i = 0; i < CE_VIDEO_LABEL_COUNT; i++)
        ShowWindow(GetDlgItem(hDlg, kVideoLabelIds[i]), SW_HIDE);
    /* The hidden LTEXTs are painted only by this dialog's WM_PAINT
     * (transparent, no background erase - see ce_bmpfont.c), so a
     * language toggle must repaint the whole dialog or the captions keep
     * the old language (v1.4.1, found on hardware; same as the sister
     * PopGB v1.5.0 and this port's ApplyMainMenuLanguage()). */
    InvalidateRect(hDlg, NULL, TRUE);
}

/* Re-run every time the language spinner is toggled ("-"/"+" tap or
 * decide-key path, both below) - also refreshes IDC_VC_JAPANESE's own
 * value text via UpdateLanguageLabel. Since the Shinonome bitmap font
 * (ce_bmpfont.c) is baked into the binary there's no font-load failure
 * to reconcile any more - the spinner simply reflects CeLangIsJapanese(). */
static void RefreshVideoConfigLanguage(HWND hDlg)
{
    UpdateLanguageLabel(hDlg);
    UpdateFrameSkipModeLabel(hDlg); /* 自動/手動 vs. Auto/Manual */
    ApplyVideoConfigLanguage(hDlg);
}

/* Shared by the WM_COMMAND MINUS/PLUS handlers and the physical-key
 * Left/Right path in VideoCtrlProc below - a two-state toggle has no
 * real "-" vs. "+" direction, so both simply flip it, same as Frame
 * Skip's Up/Down naturally clamping instead of wrapping at the ends of
 * its own range. */
static void ToggleLanguage(HWND hDlg)
{
    CeLangSetJapanese(!CeLangIsJapanese());
    RefreshVideoConfigLanguage(hDlg);
}

static INT_PTR CALLBACK VideoConfigDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        /* No CheckDlgButton() for the checkboxes - initial check state
         * comes straight from s_colorCorrection / CeLogIsEnabled() the first time WM_DRAWITEM paints them, same
         * as every later toggle (BS_OWNERDRAW - see
         * CeBmpFontDrawOwnerCheckbox()). */
        UpdateScaleLabel(hDlg);
        UpdateFrameSkipLabel(hDlg);
        s_dlgOpenFsMode   = s_frameSkipMode;
        s_dlgOpenFsAuto   = s_frameSkip;
        s_dlgOpenFsManual = s_frameSkipManual;
        s_menuKeyWaiting   = 0;
        s_menuKeySwallowVk = 0;
        s_menuKeyVk0Down   = 0;
        s_menuKeyCaptured  = 0;
        UpdateMenuKeyLabel(hDlg);
        RefreshVideoConfigLanguage(hDlg);

        s_frameSkipRepeatDir = 0;
        s_origFrameSkipBtnProc = (WNDPROC)GetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_FRAMESKIP_UP), GWLP_WNDPROC);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_FRAMESKIP_UP), GWLP_WNDPROC, (LONG_PTR)FrameSkipButtonSubclassProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_FRAMESKIP_DOWN), GWLP_WNDPROC, (LONG_PTR)FrameSkipButtonSubclassProc);

        s_pVideoOrigProc = (WNDPROC)GetWindowLongPtrW(GetDlgItem(hDlg, IDOK), GWLP_WNDPROC);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_SCALE_VALUE),       GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_COLORCORRECT),      GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_FSMODE_VALUE),      GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_FRAMESKIP_LABEL),   GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_JAPANESE),          GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_DEBUGLOG),          GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDC_VC_MENUKEY),           GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);
        SetWindowLongPtrW(GetDlgItem(hDlg, IDOK),                     GWLP_WNDPROC, (LONG_PTR)VideoCtrlProc);

        /* Belt-and-suspenders initial focus, same pattern as every other
         * dialog in this port (ce_fileopen.c's WM_SETLISTFOCUS is the
         * first/most-documented instance): a synchronous SetFocus() from
         * WM_INITDIALOG alone doesn't always stick on this device. */
        SetActiveWindow(hDlg);
        SetFocus(GetDlgItem(hDlg, IDC_VC_SCALE_VALUE));
        PostMessage(hDlg, WM_SETVIDEOFOCUS, 0, 0);
        return FALSE;
    }

    case WM_DRAWITEM:
    {
        const DRAWITEMSTRUCT *dis = (const DRAWITEMSTRUCT *)lParam;
        if (dis->CtlID == IDC_VC_COLORCORRECT)
            CeBmpFontDrawOwnerCheckbox(dis, s_colorCorrection);
        else if (dis->CtlID == IDC_VC_DEBUGLOG)
            CeBmpFontDrawOwnerCheckbox(dis, CeLogIsEnabled());
        else
            CeBmpFontDrawOwnerButton(dis);
        return TRUE;
    }

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hDlg, &ps);
        unsigned i;
        for (i = 0; i < CE_VIDEO_LABEL_COUNT; i++)
            CeBmpFontPaintLabel(hdc, hDlg, kVideoLabelIds[i]);
        EndPaint(hDlg, &ps);
        return TRUE;
    }

    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE)
        {
            SetFocus(GetDlgItem(hDlg, IDC_VC_SCALE_VALUE));
            PostMessage(hDlg, WM_SETVIDEOFOCUS, 0, 0);
        }
        break;

    case WM_SETVIDEOFOCUS:
        SetFocus(GetDlgItem(hDlg, IDC_VC_SCALE_VALUE));
        break;

    case WM_TIMER:
        if (wParam == MENUKEY_TIMER_ID && s_menuKeyWaiting)
        {
            if (--s_menuKeySecsLeft <= 0)
            {
                /* No key within 5 seconds: none. */
                CeLog("VideoConfig: menu key wait timed out - set to none");
                CaptureMenuKey(hDlg, 0, 0);
            }
            else
            {
                UpdateMenuKeyLabel(hDlg);
            }
            return TRUE;
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_VC_SCALE_MINUS:
            StepScaleMode(hDlg, -1);
            return TRUE;

        case IDC_VC_SCALE_PLUS:
            StepScaleMode(hDlg, 1);
            return TRUE;

        case IDC_VC_COLORCORRECT:
            /* Toggle the real backing bool and repaint - CheckDlgButton/
             * BM_SETCHECK don't work as a state store once the checkbox
             * is BS_OWNERDRAW (see CeBmpFontDrawOwnerCheckbox()'s header
             * comment); WM_DRAWITEM reads s_colorCorrection directly. */
            s_colorCorrection = !s_colorCorrection;
            InvalidateRect(GetDlgItem(hDlg, IDC_VC_COLORCORRECT), NULL, TRUE);
            return TRUE;

        case IDC_VC_LANG_MINUS:
        case IDC_VC_LANG_PLUS:
            /* Same control on both IDs - see ToggleLanguage's comment
             * on why a two-state spinner has no real "-" vs. "+"
             * direction. IDC_VC_JAPANESE itself (the value readout in
             * between) intentionally has no case here, same as
             * IDC_VC_SCALE_VALUE above it - tapping the readout does
             * nothing, only "-"/"+" (or Left/Right when it has focus,
             * see VideoCtrlProc) change it. */
            ToggleLanguage(hDlg);
            return TRUE;

        case IDC_VC_DEBUGLOG:
            /* Toggle ce_log.c's enable flag directly and repaint - same
             * BS_OWNERDRAW / direct-backing-data pattern as the two
             * checkboxes above. Persisted by CeVideoSaveConfig() on OK. */
            CeLogSetEnabled(!CeLogIsEnabled());
            InvalidateRect(GetDlgItem(hDlg, IDC_VC_DEBUGLOG), NULL, TRUE);
            return TRUE;

        case IDC_VC_MENUKEY:
            /* A click that is really the key just captured (still held,
             * shortly after) - see s_menuKeySwallowVk. */
            if (MenuKeyJustCaptured())
            {
                CeLog("VideoConfig: ignored a click within %dms of capturing 0x%02X", MENUKEY_IGNORE_MS, (unsigned)s_menuKey);
                return TRUE;
            }
            /* Tap: start waiting, or - if already waiting - cancel and
             * keep the previous key (Input Config's re-tap-to-cancel). */
            if (s_menuKeyWaiting)
            {
                CeLog("VideoConfig: menu key wait cancelled - kept 0x%02X", (unsigned)s_menuKey);
                EndMenuKeyWait(hDlg);
            }
            else
            {
                BeginMenuKeyWait(hDlg);
            }
            return TRUE;

        case IDC_VC_FSMODE_MINUS:
        case IDC_VC_FSMODE_PLUS:
            /* Two-state - both flip it, same as the language row. The
             * readout itself (IDC_VC_FSMODE_VALUE) does nothing on a tap. */
            ToggleFrameSkipMode(hDlg);
            return TRUE;

        case IDC_VC_FRAMESKIP_DOWN:
            StepFrameSkip(hDlg, -1);
            return TRUE;

        case IDC_VC_FRAMESKIP_UP:
            StepFrameSkip(hDlg, 1);
            return TRUE;

        case IDOK:
        case IDCANCEL:
            /* Physical Back (IDCANCEL) acts the same as touching OK
             * here - this device has no meaningful "discard changes"
             * gesture, only "go back", so both commit and close (same
             * philosophy as every settings dialog in an earlier
             * prototype). Scale mode/Open Last Folder are already applied
             * live (ce_gapi.c/ce_fileopen.c read them straight from
             * module state); this just persists everything to disk and
             * pokes the core to re-poll its two options. */
            /* Closing while the main menu key countdown is showing
             * cancels it and keeps the previous key. */
            EndMenuKeyWait(hDlg);
            if (s_frameSkipMode != s_dlgOpenFsMode || s_frameSkip != s_dlgOpenFsAuto ||
                s_frameSkipManual != s_dlgOpenFsManual)
            {
                /* Like every CeLog() line, written only with the debug log on. */
                CeLog("VideoConfig: frame skip changed: %s %d -> %s %d (auto=%d manual=%d, 0 = Off)",
                      (s_dlgOpenFsMode == CE_FRAMESKIP_MODE_MANUAL) ? "manual" : "auto",
                      (s_dlgOpenFsMode == CE_FRAMESKIP_MODE_MANUAL) ? s_dlgOpenFsManual : s_dlgOpenFsAuto,
                      CeVideoGetFrameSkipModeName(), CeVideoGetFrameSkipNumber(),
                      s_frameSkip, s_frameSkipManual);
            }
            CeVideoSaveConfig();
            s_dirty = 1;
            EndDialog(hDlg, LOWORD(wParam));
            return TRUE;
        }
        return FALSE;

    default:
        return FALSE;
    }
    return FALSE;
}

void CeShowVideoConfigDialog(HWND owner)
{
    DialogBoxW((HINSTANCE)GetWindowLongPtrW(owner, GWLP_HINSTANCE), MAKEINTRESOURCEW(IDD_VIDEOCONFIG),
               owner, VideoConfigDlgProc);
}
