/* Headless libretro harness for the PUAE fork's per-drive disk control.
 *
 * dcharness <core library> <system dir> <save dir> <content> <dc option> <multidrive> <scenario> <adf dir>
 *
 *   dc option   "on"  -> puae_floppy_multidrive_dc = "drive per index"
 *               "off" -> "disabled" (upstream behaviour)
 *   multidrive  value of puae_floppy_multidrive ("enabled" / "disabled")
 *
 * Every step is followed by FRAMES frames so the emulated drives catch up
 * (PUAE reinserts a disk two emulated seconds after a change), then each drive
 * DF0-DF3 is printed from the fork's test hook (built with RETROXR_TEST_HOOKS),
 * which reads currprefs.floppyslots[n].df: what the drive holds. One scenario
 * per process.
 */
#ifdef _WIN32
#include <windows.h>
#define LIB_OPEN(p)     ((void *)LoadLibraryA(p))
#define LIB_SYM(h, n)   ((void *)GetProcAddress((HMODULE)(h), n))
#else
#include <dlfcn.h>
#define LIB_OPEN(p)     dlopen(p, RTLD_NOW | RTLD_LOCAL)
#define LIB_SYM(h, n)   dlsym(h, n)
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "libretro.h"

#define FRAMES 160

static const char *g_sys, *g_save, *g_dc, *g_md;
static struct retro_disk_control_ext_callback g_dcx;
static int g_have_dcx;

typedef const char *(*drive_hook_t)(int drive, int what);
static drive_hook_t g_drive;
static void (*p_run)(void);

static void RETRO_CALLCONV log_cb(enum retro_log_level level, const char *fmt, ...)
{
   static const char *names[] = { "DEBUG", "INFO", "WARN", "ERROR" };
   char buf[2048];
   va_list ap;
   va_start(ap, fmt);
   vsnprintf(buf, sizeof(buf), fmt, ap);
   va_end(ap);
   if (level == RETRO_LOG_DEBUG)
      return;
   printf("[core %s] %s", names[level], buf);
   if (buf[0] && buf[strlen(buf) - 1] != '\n')
      printf("\n");
   fflush(stdout);
}

static bool RETRO_CALLCONV env_cb(unsigned cmd, void *data)
{
   switch (cmd)
   {
      case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
         *(const char **)data = g_sys;
         return true;
      case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
         *(const char **)data = g_save;
         return true;
      case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
         ((struct retro_log_callback *)data)->log = log_cb;
         return true;
      case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
         return true;
      case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION:
         *(unsigned *)data = 1;
         return true;
      case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
         g_dcx = *(const struct retro_disk_control_ext_callback *)data;
         g_have_dcx = 1;
         return true;
      case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
         memcpy(&g_dcx, data, sizeof(struct retro_disk_control_callback));
         g_have_dcx = 1;
         return true;
      case RETRO_ENVIRONMENT_GET_VARIABLE:
      {
         struct retro_variable *v = (struct retro_variable *)data;
         v->value = NULL;
         if (!strcmp(v->key, "puae_model"))                  v->value = "A500";
         else if (!strcmp(v->key, "puae_floppy_multidrive")) v->value = g_md;
         else if (!strcmp(v->key, "puae_floppy_multidrive_dc"))
            v->value = !strcmp(g_dc, "on") ? "drive per index" : "disabled";
         else if (!strcmp(v->key, "puae_floppy_sound"))      v->value = "100";
         else if (!strcmp(v->key, "puae_kickstart"))         v->value = "auto";
         else if (!strcmp(v->key, "puae_floppy_write_redirect")) v->value = "disabled";
         return v->value != NULL;
      }
      default:
         return false;
   }
}

static void RETRO_CALLCONV video_cb(const void *d, unsigned w, unsigned h, size_t p) { (void)d; (void)w; (void)h; (void)p; }
static void RETRO_CALLCONV audio_cb(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t RETRO_CALLCONV audio_batch_cb(const int16_t *d, size_t f) { (void)d; return f; }
static void RETRO_CALLCONV poll_cb(void) {}
static int16_t RETRO_CALLCONV input_cb(unsigned p, unsigned d, unsigned i, unsigned id) { (void)p; (void)d; (void)i; (void)id; return 0; }

static const char *base(const char *p)
{
   const char *s = p, *q;
   for (q = p; *q; q++)
      if (*q == '/' || *q == '\\')
         s = q + 1;
   return *s ? s : "(empty)";
}

static void frames(int n) { int i; for (i = 0; i < n; i++) p_run(); }

static void report(const char *step)
{
   int d;
   frames(FRAMES);
   printf("[harness] %-34s images=%u index=%u ejected=%d |", step,
          g_dcx.get_num_images(), g_dcx.get_image_index(), (int)g_dcx.get_eject_state());
   for (d = 0; d < 4; d++)
   {
      char cur[256];
      snprintf(cur, sizeof(cur), "%s", base(g_drive(d, 0)));
      printf(" DF%d=%s", d, *g_drive(d, 2) ? cur : "(empty)");
      if (strcmp(cur, base(g_drive(d, 1))) || (!*g_drive(d, 2) != !strcmp(cur, "(empty)")))
         printf("[prefs %s, pending %s]", cur, base(g_drive(d, 1)));
   }
   printf("\n");
   fflush(stdout);
}

static char g_adf[1024];
static const char *adf(const char *name)
{
   static char buf[3][1024];
   static int k;
   k = (k + 1) % 3;
   snprintf(buf[k], sizeof(buf[k]), "%s/disk%s.adf", g_adf, name);
   return buf[k];
}

static bool replace(unsigned index, const char *path)
{
   struct retro_game_info info;
   memset(&info, 0, sizeof(info));
   info.path = path;
   return g_dcx.replace_image_index(index, path ? &info : NULL);
}

/* What libretro-godot's EnvironmentHandler::ReplaceDiskImage does: append a slot
 * when the index is past the end, then replace it. */
static bool godot_replace(unsigned index, const char *path)
{
   if (index >= g_dcx.get_num_images())
   {
      if (!g_dcx.add_image_index())
         return false;
      index = g_dcx.get_num_images() - 1;
   }
   return replace(index, path);
}

int main(int argc, char **argv)
{
   void *h;
   struct retro_game_info game;
   const char *scen;
   void (*p_set_env)(retro_environment_t);
   void (*p_set_video)(retro_video_refresh_t);
   void (*p_set_audio)(retro_audio_sample_t);
   void (*p_set_audio_batch)(retro_audio_sample_batch_t);
   void (*p_set_poll)(retro_input_poll_t);
   void (*p_set_input)(retro_input_state_t);
   void (*p_init)(void);
   bool (*p_load)(const struct retro_game_info *);

   if (argc != 9)
   {
      fprintf(stderr, "usage: dcharness core sysdir savedir content on|off multidrive scenario adfdir\n");
      return 2;
   }
   g_sys = argv[2]; g_save = argv[3]; g_dc = argv[5]; g_md = argv[6]; scen = argv[7];
   snprintf(g_adf, sizeof(g_adf), "%s", argv[8]);

   h = LIB_OPEN(argv[1]);
   if (!h) { printf("[harness] cannot load %s\n", argv[1]); return 2; }
#define SYM(v, n) *(void **)&v = LIB_SYM(h, n); if (!v) { printf("[harness] no %s (build the core with RETROXR_TEST_HOOKS)\n", n); return 2; }
   SYM(p_set_env, "retro_set_environment");
   SYM(p_set_video, "retro_set_video_refresh");
   SYM(p_set_audio, "retro_set_audio_sample");
   SYM(p_set_audio_batch, "retro_set_audio_sample_batch");
   SYM(p_set_poll, "retro_set_input_poll");
   SYM(p_set_input, "retro_set_input_state");
   SYM(p_init, "retro_init");
   SYM(p_load, "retro_load_game");
   SYM(p_run, "retro_run");
   SYM(g_drive, "retro_retroxr_test_drive");

   p_set_env(env_cb);
   p_set_video(video_cb);
   p_set_audio(audio_cb);
   p_set_audio_batch(audio_batch_cb);
   p_set_poll(poll_cb);
   p_set_input(input_cb);
   p_init();
   if (!g_have_dcx) { printf("[harness] core set no disk control\n"); return 2; }

   memset(&game, 0, sizeof(game));
   game.path = argv[4];
   if (!p_load(&game)) { printf("[harness] load failed\n"); return 2; }
   printf("[harness] scenario=%s dc=%s multidrive=%s content=%s\n", scen, g_dc, g_md, base(argv[4]));
   report("boot");

   if (!strcmp(scen, "eject1"))
   {
      /* Fix 1: eject/insert on index 1 is DF1 alone. */
      printf("[harness] set_image_index(1) -> %d\n", g_dcx.set_image_index(1)); report("set_image_index(1)");
      printf("[harness] eject(true) -> %d\n", g_dcx.set_eject_state(true));     report("eject on index 1");
      printf("[harness] eject(false) -> %d\n", g_dcx.set_eject_state(false));   report("insert on index 1");
   }
   else if (!strcmp(scen, "index_insert"))
   {
      /* Fix 1: set_image_index + insert puts entry N in DFN. */
      g_dcx.set_image_index(1);
      g_dcx.set_eject_state(true);                    report("index 1, eject");
      printf("[harness] replace(1, C) -> %d\n", replace(1, adf("C"))); report("replace(1, C) while out");
      g_dcx.set_eject_state(false);                   report("insert on index 1");
   }
   else if (!strcmp(scen, "replace1"))
   {
      /* Fix 2, and the game's "swap the 1010's disk": ReplaceDiskImage(1, C),
       * then request_disk_op's SetDiskEjectState(false) on the current index. */
      printf("[harness] godot ReplaceDiskImage(1, C) -> %d\n", godot_replace(1, adf("C")));
      g_dcx.set_eject_state(false);                   report("ReplaceDiskImage(1,C) + close");
   }
   else if (!strcmp(scen, "replace0"))
   {
      /* The game's "swap the computer's own disk" (a slot drive): EJECT, then
       * ReplaceDiskImage(0, C) + SetDiskEjectState(false). */
      g_dcx.set_eject_state(true);                    report("eject on index 0");
      printf("[harness] godot ReplaceDiskImage(0, C) -> %d\n", godot_replace(0, adf("C")));
      report("replace(0, C) while out");
      g_dcx.set_eject_state(false);                   report("close on index 0");
   }
   else if (!strcmp(scen, "replace0_direct"))
   {
      /* Upstream 4a243ee's crash: replacing slot 0 of a two-entry list. */
      printf("[harness] replace(0, C) -> %d\n", replace(0, adf("C"))); report("replace(0, C), no eject");
   }
   else if (!strcmp(scen, "remove1"))
   {
      printf("[harness] replace(1, NULL) -> %d\n", replace(1, NULL)); report("replace(1, NULL)");
      printf("[harness] replace(1, B) -> %d\n", godot_replace(1, adf("B"))); report("replace(1, B)");
   }
   else if (!strcmp(scen, "append1"))
   {
      /* Booted from one disk with a 1010 cabled (multidrive pinned on): its disk
       * arrives later through ReplaceDiskImage(1, B), which appends slot 1. */
      printf("[harness] godot ReplaceDiskImage(1, B) -> %d\n", godot_replace(1, adf("B")));
      g_dcx.set_eject_state(false);                   report("ReplaceDiskImage(1,B) + close");
   }
   else if (!strcmp(scen, "swap"))
   {
      /* A plain (not multidrive) list: index 1 is swapped into DF0 as upstream. */
      g_dcx.set_eject_state(true);                    report("eject");
      g_dcx.set_image_index(1);
      g_dcx.set_eject_state(false);                   report("index 1, insert");
   }
   else
   {
      printf("[harness] unknown scenario %s\n", scen);
      return 2;
   }
   printf("[harness] done\n");
   fflush(stdout);
   /* No retro_deinit: the process ends here, one scenario per process. */
   fflush(stdout);
   _Exit(0);
}
