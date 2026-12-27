/* screen.c - the iPhone's picture, two OpenGL ES 2 textures (brightness, and colour in pairs), drawn over Qt's own drawing.
 *
 * It runs inside Qt's afterRendering signal, with Qt's context current, and leaves every setting as it was. The
 * functions are looked up in the library that the unit's Qt itself uses. None that takes a float is called: the
 * unit's libraries want those in other registers than this compiler puts them. From SensusAuto. */
#include "internal.h"

enum {
  TRIANGLE_STRIP = 5, UNSIGNED_BYTE = 0x1401, FLOAT = 0x1406, LUMINANCE = 0x1909, LUMINANCE_ALPHA = 0x190A, TEXTURE_2D = 0x0DE1, LINEAR = 0x2601, CLAMP = 0x812F,
  MAG = 0x2800, MIN = 0x2801, WRAP_S = 0x2802, WRAP_T = 0x2803, BLEND = 0x0BE2, DEPTH = 0x0B71, SCISSOR = 0x0C11, CULL = 0x0B44,
  STENCIL = 0x0B90, VIEWPORT = 0x0BA2, PROGRAM = 0x8B8D, ARRAY_BUFFER = 0x8892, ARRAY_BINDING = 0x8894, TEXTURE0 = 0x84C0,
  ACTIVE = 0x84E0, TEX_BINDING = 0x8069, ATTRIB_ENABLED = 0x8622, FRAGMENT = 0x8B30, VERTEX = 0x8B31, COMPILED = 0x8B81, LINKED = 0x8B82,
  ALIGNMENT = 0x0CF5
};

#define GL(X) \
  X(unsigned, CreateShader, (unsigned)) X(void, ShaderSource, (unsigned, int, const char *const *, const int *)) \
  X(void, CompileShader, (unsigned)) X(void, GetShaderiv, (unsigned, unsigned, int *)) X(void, GetShaderInfoLog, (unsigned, int, int *, char *)) \
  X(unsigned, CreateProgram, (void)) X(void, AttachShader, (unsigned, unsigned)) X(void, BindAttribLocation, (unsigned, unsigned, const char *)) \
  X(void, LinkProgram, (unsigned)) X(void, GetProgramiv, (unsigned, unsigned, int *)) X(void, UseProgram, (unsigned)) \
  X(int, GetUniformLocation, (unsigned, const char *)) X(void, Uniform1i, (int, int)) X(void, Uniform2fv, (int, int, const float *)) X(void, Uniform3fv, (int, int, const float *)) \
  X(void, GenTextures, (int, unsigned *)) X(void, BindTexture, (unsigned, unsigned)) X(void, ActiveTexture, (unsigned)) \
  X(void, TexParameteri, (unsigned, unsigned, int)) X(void, PixelStorei, (unsigned, int)) \
  X(void, TexImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *)) \
  X(void, TexSubImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *)) \
  X(void, Viewport, (int, int, int, int)) X(void, GetIntegerv, (unsigned, int *)) X(unsigned char, IsEnabled, (unsigned)) \
  X(void, Enable, (unsigned)) X(void, Disable, (unsigned)) X(void, BindBuffer, (unsigned, unsigned)) \
  X(void, GetVertexAttribiv, (unsigned, unsigned, int *)) X(void, EnableVertexAttribArray, (unsigned)) X(void, DisableVertexAttribArray, (unsigned)) \
  X(void, VertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void *)) X(void, DrawArrays, (unsigned, int, int)) \
  X(unsigned, GetError, (void))
#define X(ret, name, args) static ret (*gl##name) args;
GL(X)
#undef X

static volatile int px, py, pw, ph, prows, hx, hy, hr;
static int state;                                      /* 0 not set up, 1 ready, -1 it cannot be done */
static struct { unsigned id; int part, hole; } program[2];      /* without and with a hole */
enum { SETS = 3 };
static struct { unsigned y, c; int w, h; } set[SETS];  /* a picture each */
static int in_set;                                     /* where the newest picture is */
static void (*gl_finish)(void);
volatile unsigned screen_drawn;

/* ---- where the time goes, and the faster way ----
 * The graphics may still be reading the last picture when the next one is written over it, and then one waits for the other. With a few
 * textures in turn nothing has to. Whether that is so on a unit is tried out: the first pictures go each way in turn, some at a time, and the
 * faster way is kept. The third way is only for the log: it waits until the graphics are done, which says how long they take. */
enum { ONE, TURNS, WAITED, WAYS, STRETCH = 40, TRIED = WAYS * STRETCH * 4 };
static const char *const WAY[WAYS] = { "one texture", "three in turn", "three, waited for" };
static struct { u32 n, wait, give, give_most, draw, finish, swap, swap_most; } took[WAYS];
static u32 pictures_shown, gaps[5], shown_at, drawn_at;
static int way = ONE, swap_due;                      /* swap_due: what screen_draw drew last is new, and not on the screen yet */

static u32 mean(u32 sum, u32 n) { return n ? (sum * 10 + n / 2) / n : 0; }      /* in tenths */
#define TENTHS(sum) mean(sum, took[w].n) / 10, mean(sum, took[w].n) % 10
static void tell(int w)
{
  LOG("[draw] %s: %u pictures. Each waited %u.%u ms to be drawn; handing it over %u.%u (at most %u), drawing %u.%u, the graphics %u.%u, onto the screen %u.%u (at most %u)", WAY[w], took[w].n,
      TENTHS(took[w].wait), TENTHS(took[w].give), took[w].give_most, TENTHS(took[w].draw), TENTHS(took[w].finish), TENTHS(took[w].swap), took[w].swap_most);
}
static void next_way(void)                             /* after each new picture is on the screen */
{
  pictures_shown++;
  if (pictures_shown < TRIED) { way = (int)(pictures_shown / STRETCH % WAYS); return; }
  if (pictures_shown == TRIED) {
    u32 cost[2];
    for (int w = 0; w < WAYS; w++) tell(w);
    for (int w = 0; w < 2; w++) cost[w] = mean(took[w].give + took[w].draw + took[w].swap, took[w].n);
    way = cost[ONE] < cost[TURNS] ? ONE : TURNS;
    LOG("[draw] from now on: %s", WAY[way]);
  } else if (took[way].n < 600) return;
  else tell(way);
  LOG("[draw] from one picture to the next: %u times up to 20 ms, %u up to 37, %u up to 54, %u up to 100, %u longer", gaps[0], gaps[1], gaps[2], gaps[3], gaps[4]);
  memset(took, 0, sizeof took); memset(gaps, 0, sizeof gaps);
}

void screen_swapped(void)
{
  static const u32 UP_TO[4] = { 20, 37, 54, 100 };     /* one, two and three beats of the display; more than 100 is a still picture, most of the time */
  if (!swap_due) return;
  swap_due = 0;
  u32 t = GetTickCount(), gap = t - shown_at, swap = t - drawn_at;
  int i = 0;
  took[way].n++; took[way].swap += swap;
  if (swap > took[way].swap_most) took[way].swap_most = swap;
  while (i < 4 && gap > UP_TO[i]) i++;
  if (shown_at) gaps[i]++;
  shown_at = t;
  next_way();
}

int screen_start(void)
{
  HANDLE dll = LoadLibraryW(L"libGLESv2.dll");
  if (!dll) { LOGE("[screen] libGLESv2.dll cannot be loaded, error %u", GetLastError()); return 0; }
#define X(ret, name, args) if (!(gl##name = GetProcAddressW(dll, L"gl" L## #name))) { LOGE("[screen] no gl%s", #name); return 0; }
  GL(X)
#undef X
  gl_finish = dll_function(dll, "glFinish");
  return 1;
}

static void screen_place(int x, int y, int w, int h, int rows) { pw = 0; px = x; py = y; ph = h; prows = rows; pw = w; }
void screen_hole(int x, int y, int r) { hr = 0; hx = x; hy = y; hr = r; }

static const char vertex_text[] =
  "attribute highp vec2 p; uniform highp vec2 part; varying highp vec2 v;"
  "void main() { v = vec2(p.x * 0.5 + 0.5, 1.0 - (p.y * 0.5 + 0.5) * part.y); gl_Position = vec4(p, 0.0, 1.0); }";
/* BT.601, 16 to 235. The hole has a program of its own: a shader that may leave dots out costs the graphics more, for every dot */
#define COLOURS \
  "  mediump float l = (texture2D(y, v).r - 0.0627) * 1.1644; mediump vec2 d = texture2D(c, v).ra - 0.502;" \
  "  gl_FragColor = vec4(l + 1.596 * d.y, l - 0.3918 * d.x - 0.813 * d.y, l + 2.0172 * d.x, 1.0);" \
  "}"
static const char *const fragment_text[2] = {
  "uniform sampler2D y; uniform sampler2D c; varying highp vec2 v;"
  "void main() {" COLOURS,
  "uniform sampler2D y; uniform sampler2D c; uniform highp vec3 hole; varying highp vec2 v;"
  "void main() {"
  "  if (distance(gl_FragCoord.xy, hole.xy) < hole.z) discard;" COLOURS };

static unsigned shader(unsigned kind, const char *text)
{
  static char why[256];
  int ok = 0;
  unsigned s = glCreateShader(kind);
  glShaderSource(s, 1, &text, 0);
  glCompileShader(s);
  glGetShaderiv(s, COMPILED, &ok);
  if (!ok) { glGetShaderInfoLog(s, sizeof why, 0, why); LOGE("[screen] shader: %s", why); }
  return ok ? s : 0;
}

static int make(int hole)
{
  int ok = 0;
  unsigned v = shader(VERTEX, vertex_text), f = shader(FRAGMENT, fragment_text[hole]);
  if (!v || !f) { LOGE("[screen] a shader does not compile"); return 0; }
  unsigned p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glBindAttribLocation(p, 0, "p");
  glLinkProgram(p);
  glGetProgramiv(p, LINKED, &ok);
  if (!ok) { LOGE("[screen] the shaders do not link"); return 0; }
  glUseProgram(p);
  glUniform1i(glGetUniformLocation(p, "y"), 0);
  glUniform1i(glGetUniformLocation(p, "c"), 1);
  program[hole].id = p; program[hole].part = glGetUniformLocation(p, "part");
  if (hole) program[hole].hole = glGetUniformLocation(p, "hole");
  return 1;
}

/* ---- for the log, once: what the unit's graphics could do. Handing a picture over is a copy, and takes the most time of all; some libraries can
 * read the decoder's memory instead. Nothing is tried out here: only names are asked for ---- */
static void words(const char *what, const char *s)     /* a long list, in lines that the log can take */
{
  if (!s) { LOG("[graphics] %s: none", what); return; }
  for (int lines = 0; *s && lines < 40; lines++) {
    char t[201];
    int n = 0, cut = 0;
    while (n < 200 && s[n]) { t[n] = s[n]; if (s[n] == ' ') cut = n + 1; n++; }
    if (s[n] && cut) n = cut;
    t[n] = 0; s += n;
    LOG("[graphics] %s: %s", what, t);
  }
}
static void names(HANDLE dll, const char *what, const wchar_t *const *name)
{
  for (; dll && *name; name++) if (GetProcAddressW(dll, *name)) LOG("[graphics] %s has %S", what, *name);
}
static void graphics_say(void)
{
  static const wchar_t *const GLES[] = { L"glEGLImageTargetTexture2DOES", L"glTexBindStreamIMG", L"glGetTexStreamDeviceAttributeivIMG", L"glTexBindStream2IMG", L"glMapTexSubImage2D", L"glTexDirectVIV", L"glTexDirectVIVMap", L"glMapBufferOES", 0 };
  static const wchar_t *const EGL[] = { L"eglCreateImageKHR", L"eglDestroyImageKHR", L"eglCreateImage", L"eglCreatePixmapSurface", L"eglBindTexImage", L"eglLockSurfaceKHR", L"eglCreateSyncKHR", L"eglSwapInterval", 0 };
  static const wchar_t *const NGFX[] = { L"NGFX_CreatePixmapSurface", L"NGFX_DeletePixmapSurface", L"NGFX_CreateWindowSurface", L"NGFX_GetSurfaceInfo", L"NGFX_CreateLayer", L"NGFX_SetLayer", L"NGFX_Show", L"NGFX_Hide", L"NGFX_Flip", L"NGFX_WaitVSync", L"NGFX_SetPriority", L"NGFX_SetAlpha", 0 };
  static const char *const TRY[] = { "eglCreateImageKHR", "eglDestroyImageKHR", "glEGLImageTargetTexture2DOES", "glTexBindStreamIMG", "glGetTexStreamDeviceAttributeivIMG", "eglCreateSyncKHR", "eglClientWaitSyncKHR", "eglLockSurfaceKHR", "glMapTexSubImage2DCHROMIUM" };
  HANDLE gl = LoadLibraryW(L"libGLESv2.dll"), egl = LoadLibraryW(L"libEGL.dll");
  const char *(*gl_text)(unsigned) = gl ? GetProcAddressW(gl, L"glGetString") : 0;
  if (gl_text) { words("vendor", gl_text(0x1F00)); words("renderer", gl_text(0x1F01)); words("version", gl_text(0x1F02)); words("shaders", gl_text(0x8B8C)); words("OpenGL", gl_text(0x1F03)); }
  if (egl) {
    void *(*display)(void) = GetProcAddressW(egl, L"eglGetCurrentDisplay"), *(*find)(const char *) = GetProcAddressW(egl, L"eglGetProcAddress");
    const char *(*egl_text)(void *, int) = GetProcAddressW(egl, L"eglQueryString");
    void *d = display ? display() : 0;
    if (d && egl_text) { words("EGL vendor", egl_text(d, 0x3053)); words("EGL version", egl_text(d, 0x3054)); words("EGL", egl_text(d, 0x3055)); }
    for (int i = 0; find && i < (int)(sizeof TRY / sizeof *TRY); i++) if (find(TRY[i])) LOG("[graphics] eglGetProcAddress knows %s", TRY[i]);
  } else LOG("[graphics] no libEGL.dll");
  names(gl, "libGLESv2.dll", GLES);
  names(egl, "libEGL.dll", EGL);
  names(LoadLibraryW(L"GraphicsLib.dll"), "GraphicsLib.dll", NGFX);
}

static int set_up(void)
{
  if (!make(0) || !make(1)) return -1;
  for (int i = 0; i < SETS * 2; i++) {
    unsigned t;
    glGenTextures(1, &t);
    if (i & 1) set[i / 2].c = t; else set[i / 2].y = t;
    glBindTexture(TEXTURE_2D, t);
    glTexParameteri(TEXTURE_2D, MIN, LINEAR);
    glTexParameteri(TEXTURE_2D, MAG, LINEAR);
    glTexParameteri(TEXTURE_2D, WRAP_S, CLAMP);
    glTexParameteri(TEXTURE_2D, WRAP_T, CLAMP);
  }
  LOG("[screen] set up, OpenGL error %u", glGetError());
  graphics_say();
  return 1;
}

void screen_draw(void)
{
  static const float corners[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
  static const unsigned switches[] = { BLEND, DEPTH, SCISSOR, CULL, STENCIL };
  static u32 told, slow;
  int fresh = 0, w = pw, h = ph, rows = prows, cw = 0, ch = 0, view[4], prog, buffer, unit, bound, bound1, attrib, align;
  unsigned char on[5];
  const u8 *uv = 0;
  if (state < 0 || w <= 0 || h <= 0) return;
  const u8 *luma = video_take(&uv, &cw, &ch, &fresh);
  if (!luma) return;
  u32 t = GetTickCount(), given = t, waited = 0;
  if (fresh) { took[way].wait += video_waited(); swap_due = 0; }

  glGetIntegerv(VIEWPORT, view);
  glGetIntegerv(PROGRAM, &prog);
  glGetIntegerv(ARRAY_BINDING, &buffer);
  glGetIntegerv(ACTIVE, &unit);
  glGetIntegerv(ALIGNMENT, &align);
  glActiveTexture(TEXTURE0 + 1);
  glGetIntegerv(TEX_BINDING, &bound1);
  glActiveTexture(TEXTURE0);
  glGetIntegerv(TEX_BINDING, &bound);
  glGetVertexAttribiv(0, ATTRIB_ENABLED, &attrib);
  for (int i = 0; i < 5; i++) if ((on[i] = glIsEnabled(switches[i]))) glDisable(switches[i]);

  int first = !state;
  if (first) state = set_up();
  if (state > 0) {
    int holed = hr > 0;
    glUseProgram(program[holed].id);
    glPixelStorei(ALIGNMENT, 4);
    if (fresh && way != ONE) in_set = (in_set + 1) % SETS;
    int s = in_set, news = cw != set[s].w || ch != set[s].h;
    glActiveTexture(TEXTURE0 + 1);
    glBindTexture(TEXTURE_2D, set[s].c);
    if (news) glTexImage2D(TEXTURE_2D, 0, LUMINANCE_ALPHA, cw / 2, ch / 2, 0, LUMINANCE_ALPHA, UNSIGNED_BYTE, uv);
    else if (fresh) glTexSubImage2D(TEXTURE_2D, 0, 0, 0, cw / 2, ch / 2, LUMINANCE_ALPHA, UNSIGNED_BYTE, uv);
    glActiveTexture(TEXTURE0);
    glBindTexture(TEXTURE_2D, set[s].y);
    if (news) glTexImage2D(TEXTURE_2D, 0, LUMINANCE, cw, ch, 0, LUMINANCE, UNSIGNED_BYTE, luma);
    else if (fresh) glTexSubImage2D(TEXTURE_2D, 0, 0, 0, cw, ch, LUMINANCE, UNSIGNED_BYTE, luma);
    if (news) { set[s].w = cw; set[s].h = ch; LOG("[screen] textures of %dx%d, OpenGL error %u", cw, ch, glGetError()); }
    given = GetTickCount();
    const float part[2] = { 1.0f, rows > 0 && rows < ch ? (float)rows / (float)ch : 1.0f };
    glUniform2fv(program[holed].part, 1, part);
    if (holed) {
      const float hole[3] = { (float)hx, (float)(view[3] - hy), (float)hr };
      glUniform3fv(program[holed].hole, 1, hole);
    }
    glViewport(px, view[3] - py - h, w, h);            /* OpenGL counts from the bottom */
    glBindBuffer(ARRAY_BUFFER, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, FLOAT, 0, 0, corners);
    glDrawArrays(TRIANGLE_STRIP, 0, 4);
    if (fresh && way == WAITED && gl_finish) { waited = GetTickCount(); gl_finish(); waited = GetTickCount() - waited; took[way].finish += waited; }
    if (fresh) { screen_drawn++; video_drawn(); }
    if (first) LOG("[screen] first picture drawn at %d,%d %dx%d, window %dx%d, OpenGL error %u", px, py, w, h, view[2], view[3], glGetError());
  }

  if (!attrib) glDisableVertexAttribArray(0);
  for (int i = 0; i < 5; i++) if (on[i]) glEnable(switches[i]);
  glPixelStorei(ALIGNMENT, align);
  glActiveTexture(TEXTURE0 + 1);
  glBindTexture(TEXTURE_2D, (unsigned)bound1);
  glActiveTexture(TEXTURE0);
  glBindTexture(TEXTURE_2D, (unsigned)bound);
  glActiveTexture((unsigned)unit);
  glBindBuffer(ARRAY_BUFFER, (unsigned)buffer);
  glUseProgram((unsigned)prog);
  glViewport(view[0], view[1], view[2], view[3]);
  u32 end = GetTickCount();
  if (fresh && state > 0) {
    u32 give = given - t;
    took[way].give += give; took[way].draw += end - given - waited;
    if (give > took[way].give_most) took[way].give_most = give;
    drawn_at = end; swap_due = 1;
  }
  t = end - t;
  if (t > 25) slow++;
  if (++told == 600) { LOGD("[screen] of 600 pictures %u took more than 25 ms to hand to OpenGL", slow); told = slow = 0; }
}

int carplay_place(int place, int x, int y, int w, int h)
{
  int cw = carplay_w, ch = carplay_h;                  /* the other thread takes carplay_w away first */
  carplay_on(place);
  if (place == PLACE_NONE || carplay_live != LIVE_YES || !cw || w <= 0 || h <= 0) { screen_place(0, 0, 0, 0, 0); return 0; }
  if (place == PLACE_FULL) { screen_place(carplay_x, carplay_y, cw, ch, 0); return 1; }
  int rows = (int)((u32)(h * cw) / (u32)w);
  if (rows > ch) { rows = ch; h = (int)((u32)(w * ch) / (u32)cw); }
  screen_place(x, y, w, h, rows);
  return 1;
}
