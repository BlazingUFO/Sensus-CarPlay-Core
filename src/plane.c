/* plane.c - the live map: draws the phone's second picture on the plane that the unit's own navigation uses for the driver display.
 *
 * NOT TRIED IN A CAR. All of it was read in the unit's code (IHU 3.2): "surface 1" of GraphicsLib.dll is a plane of 640x480 on the
 * second display output, open to every program. Qt's own plugin makes its window the same way, from surface 3. A frame that
 * eglSwapBuffers finishes goes to the plane its memory belongs to.
 *
 * All on one thread, map.c's, with an OpenGL context of its own. The navigation draws into the same two buffers: while its map is
 * live the two may take turns. The switch of the plane is shared as well: NGFX_Hide is never called here, and as the navigation hides
 * the plane when it has nothing to draw, NGFX_Show is called again every second. eglTerminate is not called either (Qt uses the same
 * display), and at the end both buffers are wiped to transparent. As in screen.c no function that takes a float is called. */
#include "unit.h"

enum { W = 640, H = 480 };
enum { WINDOW_BIT = 4, ES2 = 4, NONE = 0x3038, BUFFER_SIZE = 0x3020, ALPHA_SIZE, BLUE_SIZE, GREEN_SIZE, RED_SIZE, SURFACE_TYPE = 0x3033, RENDERABLE = 0x3040, CLIENT_VERSION = 0x3098 };
enum { TRIANGLE_STRIP = 5, UNSIGNED_BYTE = 0x1401, FLOAT = 0x1406, LUMINANCE = 0x1909, TEXTURE_2D = 0x0DE1, LINEAR = 0x2601, CLAMP = 0x812F, MAG = 0x2800, MIN = 0x2801,
  WRAP_S = 0x2802, WRAP_T = 0x2803, TEXTURE0 = 0x84C0, FRAGMENT = 0x8B30, VERTEX = 0x8B31, COMPILED = 0x8B81, LINKED = 0x8B82, COLOUR = 0x4000 };

#define EGL(X) \
  X(void *, GetDisplay, (void *)) X(unsigned, Initialize, (void *, int *, int *)) X(int, GetError, (void)) \
  X(unsigned, ChooseConfig, (void *, const int *, void **, int, int *)) X(void *, CreateContext, (void *, void *, void *, const int *)) \
  X(void *, CreateWindowSurface, (void *, void *, void *, const int *)) X(unsigned, MakeCurrent, (void *, void *, void *, void *)) \
  X(unsigned, SwapInterval, (void *, int)) X(unsigned, SwapBuffers, (void *, void *)) X(unsigned, DestroySurface, (void *, void *)) X(unsigned, DestroyContext, (void *, void *))
#define GL(X) \
  X(unsigned, CreateShader, (unsigned)) X(void, ShaderSource, (unsigned, int, const char *const *, const int *)) X(void, CompileShader, (unsigned)) \
  X(void, GetShaderiv, (unsigned, unsigned, int *)) X(unsigned, CreateProgram, (void)) X(void, AttachShader, (unsigned, unsigned)) \
  X(void, BindAttribLocation, (unsigned, unsigned, const char *)) X(void, LinkProgram, (unsigned)) X(void, GetProgramiv, (unsigned, unsigned, int *)) \
  X(void, UseProgram, (unsigned)) X(int, GetUniformLocation, (unsigned, const char *)) X(void, Uniform1i, (int, int)) X(void, GenTextures, (int, unsigned *)) \
  X(void, BindTexture, (unsigned, unsigned)) X(void, ActiveTexture, (unsigned)) X(void, TexParameteri, (unsigned, unsigned, int)) \
  X(void, TexImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *)) \
  X(void, TexSubImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *)) X(void, Viewport, (int, int, int, int)) \
  X(void, EnableVertexAttribArray, (unsigned)) X(void, VertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void *)) \
  X(void, DrawArrays, (unsigned, int, int)) X(void, Clear, (unsigned)) X(void, Finish, (void)) X(unsigned, GetError, (void))
#define X(ret, name, args) static ret (*egl##name) args;
EGL(X)
#undef X
#define X(ret, name, args) static ret (*gl##name) args;
GL(X)
#undef X

typedef struct { int w, h, zero; u32 shown, back, more; } surface;
static void (*surface_info)(int, unsigned, surface *);
static void (*surface_show)(unsigned);

static void *display, *context, *window;
static int state;                                      /* 0 closed, 1 open, -1 it cannot be done on this unit or did not work */
static int tex_w, tex_h;
static u32 frames, elsewhere, last_shown, slowest;
static volatile int hold;                              /* the last run ended while this was starting */
static int marked;

/* ---- as video.c does with the decoder: a mark on the disk while it starts, so that nothing fails again and again ---- */
static void marker(wchar_t *w) { wsprintfW(w, L"%splane.try", g_data); }
static void mark(int on)
{
  wchar_t w[320];
  DWORD put;
  if (on == marked) return;
  marked = on;
  marker(w);
  if (!on) { DeleteFileW(w); return; }
  log_flush();
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | 0x80000000u, 0);     /* FILE_FLAG_WRITE_THROUGH */
  if (h == INVALID_HANDLE_VALUE) return;
  WriteFile(h, "1", 1, &put, 0);
  FlushFileBuffers(h);
  CloseHandle(h);
}
void plane_check(void)
{
  wchar_t w[320];
  marker(w);
  if (!ihu_file_exists(w)) return;
  hold = marked = 1;
  LOGE("[plane] the last run ended while the live map was starting: it is left alone until \"Live\" is chosen anew");
}
void plane_dare(void) { if (hold) { mark(0); hold = 0; } }      /* the mark first: held, the map's thread does not touch it */

/* ---- */
static int look_up(void)
{
  static int done;
  if (done) return done > 0;
  done = -1;
  HANDLE g = LoadLibraryW(L"GraphicsLib.dll"), e = LoadLibraryW(L"libEGL.dll"), s = LoadLibraryW(L"libGLESv2.dll");
  if (!g || !e || !s) { LOGE("[plane] a library cannot be loaded, error %u", GetLastError()); return 0; }
  surface_info = dll_function(g, "NGFX_GetSurfaceInfo"); surface_show = dll_function(g, "NGFX_Show");
  if (!surface_info || !surface_show) return 0;
#define X(ret, name, args) if (!(egl##name = dll_function(e, "egl" #name))) return 0;
  EGL(X)
#undef X
#define X(ret, name, args) if (!(gl##name = dll_function(s, "gl" #name))) return 0;
  GL(X)
#undef X
  done = 1;
  return 1;
}

static const char vertex_text[] = "attribute highp vec4 p; varying highp vec2 v; void main() { v = p.zw; gl_Position = vec4(p.xy, 0.0, 1.0); }";
static const char fragment_text[] =                    /* BT.601, 16 to 235 */
  "uniform sampler2D y; uniform sampler2D a; uniform sampler2D b; varying highp vec2 v;"
  "void main() {"
  "  mediump float l = (texture2D(y, v).r - 0.0627) * 1.1644, d = texture2D(a, v).r - 0.502, e = texture2D(b, v).r - 0.502;"
  "  gl_FragColor = vec4(l + 1.596 * e, l - 0.3918 * d - 0.813 * e, l + 2.0172 * d, 1.0);"
  "}";

static unsigned shader(unsigned kind, const char *text)
{
  int ok = 0;
  unsigned s = glCreateShader(kind);
  glShaderSource(s, 1, &text, 0);
  glCompileShader(s);
  glGetShaderiv(s, COMPILED, &ok);
  return ok ? s : 0;
}

static int set_up(void)
{
  int ok = 0;
  unsigned v = shader(VERTEX, vertex_text), f = shader(FRAGMENT, fragment_text), program, texture[3];
  if (!v || !f) { LOGE("[plane] a shader does not compile"); return 0; }
  program = glCreateProgram();
  glAttachShader(program, v);
  glAttachShader(program, f);
  glBindAttribLocation(program, 0, "p");
  glLinkProgram(program);
  glGetProgramiv(program, LINKED, &ok);
  if (!ok) { LOGE("[plane] the shaders do not link"); return 0; }
  glUseProgram(program);
  glUniform1i(glGetUniformLocation(program, "y"), 0);
  glUniform1i(glGetUniformLocation(program, "a"), 1);
  glUniform1i(glGetUniformLocation(program, "b"), 2);
  glGenTextures(3, texture);
  for (unsigned i = 0; i < 3; i++) {                   /* each stays bound to its unit: the context is ours alone */
    glActiveTexture(TEXTURE0 + i);
    glBindTexture(TEXTURE_2D, texture[i]);
    glTexParameteri(TEXTURE_2D, MIN, LINEAR);
    glTexParameteri(TEXTURE_2D, MAG, LINEAR);
    glTexParameteri(TEXTURE_2D, WRAP_S, CLAMP);
    glTexParameteri(TEXTURE_2D, WRAP_T, CLAMP);
  }
  glViewport(0, 0, W, H);
  glEnableVertexAttribArray(0);
  tex_w = tex_h = 0;
  return 1;
}

static void let_go(void)
{
  eglMakeCurrent(display, 0, 0, 0);
  if (window) eglDestroySurface(display, window);
  if (context) eglDestroyContext(display, context);
  window = context = 0;
}

/* The plane is in a fixed table, so a unit with the 8-inch display has it too, where nobody would see it. The unit's own navigation draws its
 * map there only if this says 2, or nothing at all: APS_SystemSetting is made and asked as the night setting is in car.c. */
static int other_display(void)
{
  static u32 setting[64];                              /* an APS_SystemSetting has 108 bytes */
  HANDLE as = dll_load("AppSettingLib.dll");
  void *(*make)(void *) = dll_function(as, "??0APS_SystemSetting@@QAA@XZ");
  unsigned char (*kind)(void *) = dll_function(as, "?GetCombinedInstrument@APS_SharedMemoryCarConfigGetter@@QAAEXZ");
  void (*drop)(void *) = dll_function(as, "??1APS_SystemSetting@@UAA@XZ");
  if (!make || !kind || !drop) return 0;
  make(setting);
  int k = kind(setting) & 0xFF;
  if (!k) mark(0);                                     /* the app may be closed meanwhile: that is no crash */
  for (int i = 0; !k && i < 300; i++) { Sleep(10); k = kind(setting) & 0xFF; }      /* not known yet: the navigation asks for 3 s too, then takes it for 2 */
  mark(1);
  drop(setting);
  LOG("[plane] the unit says its driver display is of kind %d", k);
  return k && k != 2;
}

static int open_it(void)
{
  static const int want[] = { BUFFER_SIZE, 32, RED_SIZE, 8, GREEN_SIZE, 8, BLUE_SIZE, 8, ALPHA_SIZE, 8, SURFACE_TYPE, WINDOW_BIT, RENDERABLE, ES2, NONE };
  static const int version[] = { CLIENT_VERSION, 2, NONE };
  static struct { int w, h; u32 first, second; int spare[8]; } native;      /* EGL keeps the address */
  surface i;
  void *config = 0;
  int n = 0;
  if (!look_up()) return 0;
  mark(1);
  if (other_display()) { LOGE("[plane] only the 12.3-inch driver display (kind 2) shows a map"); return 0; }
  memset(&i, 0, sizeof i);
  surface_info(0, 1, &i);
  LOG("[plane] surface 1: %dx%d, buffers %x and %x", i.w, i.h, i.shown, i.back);
  /* anything but what was read in the 3.2's code: hands off */
  if (i.w != W || i.h != H || !i.shown || !i.back || i.shown == i.back || ((i.shown | i.back) & 15) || i.shown == 0xFFFFFFFF || i.back == 0xFFFFFFFF) { LOGE("[plane] that is not the driver display's plane as we know it"); return 0; }
  display = eglGetDisplay(0);
  if (!display || !eglInitialize(display, 0, 0) || !eglChooseConfig(display, want, &config, 1, &n) || n < 1) { LOGE("[plane] EGL: error %x", eglGetError()); return 0; }
  context = eglCreateContext(display, config, 0, version);
  if (!context) { LOGE("[plane] no context: error %x", eglGetError()); return 0; }
  native.w = W; native.h = H; native.first = i.shown; native.second = i.back;
  window = eglCreateWindowSurface(display, config, &native, 0);
  if (!window || !eglMakeCurrent(display, window, window, context)) { LOGE("[plane] no window surface: error %x", eglGetError()); let_go(); return 0; }
  eglSwapInterval(display, 1);
  if (!set_up()) { let_go(); return 0; }
  frames = elsewhere = slowest = last_shown = 0;
  return 1;
}

int plane_draw(const u8 *y, int w, int h)              /* planes of w x h, then twice w/2 x h/2. 0: it does not work, now and until plane_forget */
{
  /* the W x H in the middle, upright: OpenGL counts from the bottom, the picture from the top */
  float l, t;
  static float corners[16];
  surface i;
  if (hold || state < 0) return 0;
  if (w < W || h < H) return 0;
  if (!state) {
    state = open_it() ? 1 : -1;
    if (state < 0) { mark(0); LOGE("[plane] no live map: the still one instead"); return 0; }
  }
  surface_info(0, 1, &i);
  if (frames && i.shown == last_shown) elsewhere++;    /* each frame of ours changes places: if not, it was lost or another drew in between */
  last_shown = i.shown;
  const u8 *part[3] = { y, y + w * h, y + w * h + w * h / 4 };
  int news = w != tex_w || h != tex_h;
  for (unsigned k = 0; k < 3; k++) {
    int pw = k ? w / 2 : w, ph = k ? h / 2 : h;
    glActiveTexture(TEXTURE0 + k);
    if (news) glTexImage2D(TEXTURE_2D, 0, LUMINANCE, pw, ph, 0, LUMINANCE, UNSIGNED_BYTE, part[k]);
    else glTexSubImage2D(TEXTURE_2D, 0, 0, 0, pw, ph, LUMINANCE, UNSIGNED_BYTE, part[k]);
  }
  if (news) {
    tex_w = w; tex_h = h;
    l = (float)(w - W) / (float)(2 * w); t = (float)(h - H) / (float)(2 * h);
    for (int k = 0; k < 4; k++) {
      float *c = corners + 4 * k;
      c[0] = k & 1 ? 1.0f : -1.0f; c[1] = k & 2 ? 1.0f : -1.0f; c[2] = k & 1 ? 1.0f - l : l; c[3] = k & 2 ? t : 1.0f - t;
    }
  }
  glVertexAttribPointer(0, 4, FLOAT, 0, 0, corners);
  glDrawArrays(TRIANGLE_STRIP, 0, 4);
  if (frames % 30 == 0) surface_show(1);               /* only noted: the next flip carries it out */
  u32 took = GetTickCount();
  if (!eglSwapBuffers(display, window)) { LOGE("[plane] frame %u: error %x. The still map instead", frames, eglGetError()); let_go(); mark(0); state = -1; return 0; }
  took = GetTickCount() - took;
  if (took > slowest) slowest = took;
  if (!frames++) LOG("[plane] the first frame is given, after %u ms, OpenGL error %u", took, glGetError());
  if (frames == 30) mark(0);
  if (frames % 900 == 30) LOG("[plane] %u frames, %u of them not seen on the display, the slowest swap took %u ms", frames, elsewhere, slowest);
  return 1;
}

void plane_close(void)                                 /* gives the display back to the navigation, whose map is there again when it draws next */
{
  if (state <= 0) return;
  for (int i = 0; i < 3; i++) {                        /* both buffers, and one more in case a frame was lost; nobody has set a colour to clear with, so it is transparent */
    glClear(COLOUR);
    if (!eglSwapBuffers(display, window)) { LOGE("[plane] wiping: error %x", eglGetError()); break; }
  }
  glFinish();
  let_go();
  mark(0);
  state = 0;
  LOG("[plane] closed after %u frames, %u of them not seen on the display", frames, elsewhere);
}
void plane_forget(void) { if (state < 0) state = 0; }  /* a new session may try again */
