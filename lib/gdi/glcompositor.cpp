#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <lib/gdi/glcompositor.h>
#include <lib/base/eerror.h>

#include <algorithm>
#include <cstring>
#include <vector>

gGLCompositor *gGLCompositor::m_instance = nullptr;

static const char *kVertexShaderSrc =
	"attribute vec2 aPos;\n"
	"attribute vec2 aUV;\n"
	"uniform vec4 uRect;\n"
	"uniform vec2 uScreen;\n"
	"varying vec2 vUV;\n"
	"void main() {\n"
	"    vec2 px = uRect.xy + aPos * uRect.zw;\n"
	"    vec2 ndc = vec2((px.x / uScreen.x) * 2.0 - 1.0, 1.0 - (px.y / uScreen.y) * 2.0);\n"
	"    gl_Position = vec4(ndc, 0.0, 1.0);\n"
	"    vUV = aUV;\n"
	"}\n";

static const char *kFragmentShaderSrc =
	"precision highp float;\n"
	"uniform sampler2D uTex;\n"
	"uniform float uAlpha;\n"
	"varying vec2 vUV;\n"
	"void main() {\n"
	"    vec4 c = texture2D(uTex, vUV).bgra;\n"
	"    if (c.a < 0.004 && (c.r > 0.004 || c.g > 0.004 || c.b > 0.004))\n"
	"        c.a = 1.0;\n"
	"    float dither = (fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0;\n"
	"    vec3 baseRgb = (c.a > 0.004 && c.a < 0.996) ? clamp(c.rgb / c.a, 0.0, 1.0) : c.rgb;\n"
	"    vec3 rgb = clamp(baseRgb + vec3(dither), 0.0, 1.0);\n"
	"    gl_FragColor = vec4(rgb * uAlpha, c.a * uAlpha);\n"
	"}\n";

static const char *kRectFragmentShaderSrc =
	"precision highp float;\n"
	"uniform vec4 uRect;\n"
	"uniform vec4 uColor0;\n"
	"uniform vec4 uColor1;\n"
	"uniform vec4 uColor2;\n"
	"uniform vec4 uParams;\n"
	"uniform vec4 uBorderColor;\n"
	"uniform float uAlpha;\n"
	"varying vec2 vUV;\n"
	"float roundedBoxSDF(vec2 p, vec2 b, float r) {\n"
	"    vec2 q = abs(p) - b + vec2(r);\n"
	"    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;\n"
	"}\n"
	"void main() {\n"
	"    float t = 0.0;\n"
	"    int dir = int(uParams.z + 0.5);\n"
	"    if (dir == 1) t = vUV.y;\n"
	"    else if (dir == 2) t = vUV.x;\n"
	"    else if (dir == 3) t = (vUV.x + vUV.y) * 0.5;\n"
	"    else if (dir == 4) t = clamp(length(vUV - vec2(0.5)) * 2.0, 0.0, 1.0);\n"
	"    vec4 fillCol = uColor0;\n"
	"    int stops = int(uParams.w + 0.5);\n"
	"    if (stops == 2) {\n"
	"        fillCol = mix(uColor0, uColor1, t);\n"
	"    } else if (stops >= 3) {\n"
	"        if (t < 0.5) fillCol = mix(uColor0, uColor1, t * 2.0);\n"
	"        else fillCol = mix(uColor1, uColor2, (t - 0.5) * 2.0);\n"
	"    }\n"
	"    vec2 halfSize = uRect.zw * 0.5;\n"
	"    vec2 pos = (vUV - vec2(0.5)) * uRect.zw;\n"
	"    float rBase = min(uParams.x, min(halfSize.x, halfSize.y));\n"
	"    int edges = int(uBorderColor.a * 255.0 + 0.5);\n"
	"    bool isRight = (pos.x >= 0.0);\n"
	"    bool isBottom = (pos.y >= 0.0);\n"
	"    int bit = (!isRight && !isBottom) ? 1 : ((isRight && !isBottom) ? 2 : ((!isRight && isBottom) ? 4 : 8));\n"
	"    float fbit = float(bit);\n"
	"    float hasBit = mod(floor(float(edges) / fbit), 2.0);\n"
	"    float r = (hasBit >= 0.5) ? rBase : 0.0;\n"
	"    float dist = roundedBoxSDF(pos, halfSize, r);\n"
	"    float edgeAlpha = 1.0 - smoothstep(-0.75, 0.75, dist);\n"
	"    vec4 outCol = fillCol;\n"
	"    if (uParams.y > 0.0) {\n"
	"        float borderMix = smoothstep(-uParams.y - 0.75, -uParams.y + 0.75, dist);\n"
	"        outCol = mix(fillCol, uBorderColor, borderMix);\n"
	"    }\n"
	"    float a = outCol.a * edgeAlpha * uAlpha;\n"
	"    gl_FragColor = vec4(outCol.rgb, a);\n"
	"}\n";

gGLCompositor *gGLCompositor::getInstance()
{
	if (!m_instance)
		m_instance = new gGLCompositor();
	return m_instance;
}

gGLCompositor::gGLCompositor()
{
}

gGLCompositor::~gGLCompositor()
{
	shutdown();
}

bool gGLCompositor::hasActiveLayers() const
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	return m_initialized && m_has_layers;
}

GLuint gGLCompositor::compileShader(GLenum type, const char *src)
{
	GLuint shader = glCreateShader(type);
	if (!shader)
		return 0;
	glShaderSource(shader, 1, &src, nullptr);
	glCompileShader(shader);
	GLint ok = 0;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[512];
		glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
		eWarning("[gGLCompositor] Shader compile failed: %s", log);
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

bool gGLCompositor::compileShaders()
{
	GLuint vs = compileShader(GL_VERTEX_SHADER, kVertexShaderSrc);
	GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragmentShaderSrc);
	if (!vs || !fs)
	{
		if (vs) glDeleteShader(vs);
		if (fs) glDeleteShader(fs);
		return false;
	}

	m_program = glCreateProgram();
	glAttachShader(m_program, vs);
	glAttachShader(m_program, fs);
	glLinkProgram(m_program);
	glDeleteShader(vs);
	glDeleteShader(fs);

	GLint linked = 0;
	glGetProgramiv(m_program, GL_LINK_STATUS, &linked);
	if (!linked)
	{
		glDeleteProgram(m_program);
		m_program = 0;
		return false;
	}

	m_attr_pos = glGetAttribLocation(m_program, "aPos");
	m_attr_uv = glGetAttribLocation(m_program, "aUV");
	m_uni_rect = glGetUniformLocation(m_program, "uRect");
	m_uni_screen = glGetUniformLocation(m_program, "uScreen");
	m_uni_alpha = glGetUniformLocation(m_program, "uAlpha");
	m_uni_tex = glGetUniformLocation(m_program, "uTex");

	GLuint rvs = compileShader(GL_VERTEX_SHADER, kVertexShaderSrc);
	GLuint rfs = compileShader(GL_FRAGMENT_SHADER, kRectFragmentShaderSrc);
	if (rvs && rfs)
	{
		m_rect_program = glCreateProgram();
		glAttachShader(m_rect_program, rvs);
		glAttachShader(m_rect_program, rfs);
		glLinkProgram(m_rect_program);
		glDeleteShader(rvs);
		glDeleteShader(rfs);
		GLint rlinked = 0;
		glGetProgramiv(m_rect_program, GL_LINK_STATUS, &rlinked);
		if (rlinked)
		{
			m_rattr_pos = glGetAttribLocation(m_rect_program, "aPos");
			m_rattr_uv = glGetAttribLocation(m_rect_program, "aUV");
			m_runi_rect = glGetUniformLocation(m_rect_program, "uRect");
			m_runi_screen = glGetUniformLocation(m_rect_program, "uScreen");
			m_runi_color0 = glGetUniformLocation(m_rect_program, "uColor0");
			m_runi_color1 = glGetUniformLocation(m_rect_program, "uColor1");
			m_runi_color2 = glGetUniformLocation(m_rect_program, "uColor2");
			m_runi_params = glGetUniformLocation(m_rect_program, "uParams");
			m_runi_borderColor = glGetUniformLocation(m_rect_program, "uBorderColor");
			m_runi_alpha = glGetUniformLocation(m_rect_program, "uAlpha");
		}
		else
		{
			glDeleteProgram(m_rect_program);
			m_rect_program = 0;
		}
	}
	return true;
}

bool gGLCompositor::init(int width, int height)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);

	if (width <= 0 || height <= 0)
		return false;

	int fbW = width, fbH = height;
	int fbfd = open("/dev/fb0", O_RDONLY | O_CLOEXEC);
	if (fbfd >= 0)
	{
		struct fb_var_screeninfo vinfo;
		if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == 0 && vinfo.xres > 0 && vinfo.yres > 0)
		{
			fbW = static_cast<int>(vinfo.xres);
			fbH = static_cast<int>(vinfo.yres);
		}
		close(fbfd);
	}

	if (m_initialized && m_width == width && m_height == height && m_fb_width == fbW && m_fb_height == fbH)
		return true;

	if (m_initialized)
		shutdown();

	m_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	if (m_display == EGL_NO_DISPLAY)
		return false;

	EGLint major = 0, minor = 0;
	if (!eglInitialize(m_display, &major, &minor))
	{
		m_display = EGL_NO_DISPLAY;
		return false;
	}

	eglBindAPI(EGL_OPENGL_ES_API);

	const EGLint cfgAttribs[] = {
		EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8,
		EGL_GREEN_SIZE, 8,
		EGL_BLUE_SIZE, 8,
		EGL_ALPHA_SIZE, 8,
		EGL_NONE
	};

	EGLConfig config = nullptr;
	EGLint numConfigs = 0;
	if (!eglChooseConfig(m_display, cfgAttribs, &config, 1, &numConfigs) || numConfigs < 1)
	{
		shutdown();
		return false;
	}

	m_native_window.width = static_cast<unsigned short>(fbW);
	m_native_window.height = static_cast<unsigned short>(fbH);

	m_surface = eglCreateWindowSurface(m_display, config, reinterpret_cast<EGLNativeWindowType>(&m_native_window), nullptr);
	if (m_surface == EGL_NO_SURFACE)
	{
		shutdown();
		return false;
	}

	const EGLint ctxAttribs[] = {
		EGL_CONTEXT_CLIENT_VERSION, 2,
		EGL_NONE
	};

	m_context = eglCreateContext(m_display, config, EGL_NO_CONTEXT, ctxAttribs);
	if (m_context == EGL_NO_CONTEXT)
	{
		shutdown();
		return false;
	}

	if (!eglMakeCurrent(m_display, m_surface, m_surface, m_context))
	{
		shutdown();
		return false;
	}

	eglSwapInterval(m_display, 0);

	if (!compileShaders())
	{
		shutdown();
		return false;
	}

	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &m_max_tex_size);
	if (m_max_tex_size < 1024)
		m_max_tex_size = 2048;

	glViewport(0, 0, fbW, fbH);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	m_width = width;
	m_height = height;
	m_fb_width = fbW;
	m_fb_height = fbH;
	m_initialized = true;

	eDebug("[gGLCompositor] Mali EGL %d.%d + GLES2 active (skin=%dx%d -> fb=%dx%d, maxTex=%d, renderer=%s)",
		major, minor, width, height, fbW, fbH, m_max_tex_size, reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	return true;
}

void gGLCompositor::freeTextureEntry(TextureEntry &entry)
{
	for (TextureTile &t : entry.tiles)
	{
		if (t.tex)
		{
			glDeleteTextures(1, &t.tex);
			t.tex = 0;
		}
	}
	entry.tiles.clear();
	entry.totalWidth = 0;
	entry.totalHeight = 0;
	entry.lastDataPtr = nullptr;
}

void gGLCompositor::shutdown()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);

	if (m_display != EGL_NO_DISPLAY && m_context != EGL_NO_CONTEXT)
	{
		eglMakeCurrent(m_display, m_surface, m_surface, m_context);
		for (auto &kv : m_textures)
			freeTextureEntry(kv.second);
		m_textures.clear();
		m_widget_rects.clear();

		if (m_program)
		{
			glDeleteProgram(m_program);
			m_program = 0;
		}
		if (m_rect_program)
		{
			glDeleteProgram(m_rect_program);
			m_rect_program = 0;
		}
	}

	if (m_display != EGL_NO_DISPLAY)
	{
		eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		if (m_context != EGL_NO_CONTEXT)
		{
			eglDestroyContext(m_display, m_context);
			m_context = EGL_NO_CONTEXT;
		}
		if (m_surface != EGL_NO_SURFACE)
		{
			eglDestroySurface(m_display, m_surface);
			m_surface = EGL_NO_SURFACE;
		}
		m_display = EGL_NO_DISPLAY;
	}

	m_initialized = false;
	m_has_layers = false;
	m_width = 0;
	m_height = 0;
	m_fb_width = 0;
	m_fb_height = 0;
}

void gGLCompositor::removeLayer(uintptr_t key)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	m_widget_rects.erase(key);
	auto it = m_textures.find(key);
	if (it != m_textures.end())
	{
		if (m_initialized)
		{
			eglMakeCurrent(m_display, m_surface, m_surface, m_context);
			freeTextureEntry(it->second);
			eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		}
		m_textures.erase(it);
	}
}

void gGLCompositor::upsertLayerWidgetRect(uintptr_t layerKey, uintptr_t widgetKey, const gGLRectCmd &cmd)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	static uint64_t s_seq = 1;
	auto &m = m_widget_rects[layerKey];
	auto it = m.find(widgetKey);
	gGLRectCmd copy = cmd;
	copy.seq = (it != m.end()) ? it->second.seq : s_seq++;
	m[widgetKey] = copy;
}

void gGLCompositor::beginFrame()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	m_frame_rects.clear();
}

void gGLCompositor::enqueueFrameRect(const gGLRectCmd &cmd)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	m_frame_rects.push_back(cmd);
}

void gGLCompositor::clearAllRects()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	m_widget_rects.clear();
	m_frame_rects.clear();
}

void gGLCompositor::removeWidgetRect(uintptr_t widgetKey)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	for (auto &kv : m_widget_rects)
		kv.second.erase(widgetKey);
}

void gGLCompositor::uploadSurface(TextureEntry &entry, gUnmanagedSurface *surface, const gRegion &dirty)
{
	if (!surface || !surface->data || surface->bpp != 32 || surface->x <= 0 || surface->y <= 0)
		return;

	const GLint filter = (m_width == m_fb_width && m_height == m_fb_height) ? GL_NEAREST : GL_LINEAR;
	bool fullUpload = false;
	if (entry.tiles.empty() || entry.totalWidth != surface->x || entry.totalHeight != surface->y || entry.lastDataPtr != surface->data)
	{
		freeTextureEntry(entry);
		entry.totalWidth = surface->x;
		entry.totalHeight = surface->y;
		entry.lastDataPtr = surface->data;

		const int maxDim = static_cast<int>(m_max_tex_size);
		const int cols = (surface->x + maxDim - 1) / maxDim;
		const int rows = (surface->y + maxDim - 1) / maxDim;
		for (int r = 0; r < rows; ++r)
		{
			for (int c = 0; c < cols; ++c)
			{
				TextureTile tile;
				tile.x = c * maxDim;
				tile.y = r * maxDim;
				tile.w = std::min(maxDim, surface->x - tile.x);
				tile.h = std::min(maxDim, surface->y - tile.y);
				glGenTextures(1, &tile.tex);
				glBindTexture(GL_TEXTURE_2D, tile.tex);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
				entry.tiles.push_back(tile);
			}
		}
		fullUpload = true;
	}

	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	const int rowPixels = surface->stride / 4;
	std::vector<uint32_t> tmpBuf;

	for (TextureTile &tile : entry.tiles)
	{
		glBindTexture(GL_TEXTURE_2D, tile.tex);
		eRect tileRect(tile.x, tile.y, tile.w, tile.h);

		if (fullUpload || dirty.empty())
		{
			if (tile.x == 0 && tile.w == surface->x && rowPixels == surface->x)
			{
				const uint8_t *src = static_cast<const uint8_t *>(surface->data) + tile.y * surface->stride;
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tile.w, tile.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
			}
			else
			{
				tmpBuf.resize(static_cast<size_t>(tile.w) * tile.h);
				const uint8_t *src = static_cast<const uint8_t *>(surface->data) + tile.y * surface->stride + tile.x * 4;
				for (int y = 0; y < tile.h; ++y)
					std::memcpy(&tmpBuf[static_cast<size_t>(y) * tile.w], src + y * surface->stride, tile.w * 4);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tile.w, tile.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, tmpBuf.data());
			}
			continue;
		}

		for (const eRect &r : dirty.rects)
		{
			eRect cr = r & tileRect;
			if (cr.empty())
				continue;
			const int w = cr.width();
			const int h = cr.height();
			const int tx = cr.left() - tile.x;
			const int ty = cr.top() - tile.y;
			const uint8_t *src = static_cast<const uint8_t *>(surface->data) + cr.top() * surface->stride + cr.left() * 4;
			if (tx == 0 && w == tile.w && rowPixels == tile.w)
			{
				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, ty, w, h, GL_RGBA, GL_UNSIGNED_BYTE, src);
			}
			else
			{
				tmpBuf.resize(static_cast<size_t>(w) * h);
				for (int y = 0; y < h; ++y)
					std::memcpy(&tmpBuf[static_cast<size_t>(y) * w], src + y * surface->stride, w * 4);
				glTexSubImage2D(GL_TEXTURE_2D, 0, tx, ty, w, h, GL_RGBA, GL_UNSIGNED_BYTE, tmpBuf.data());
			}
		}
	}
}

void gGLCompositor::drawQuad(GLuint tex, int x, int y, int w, int h, float alpha)
{
	if (!tex || w <= 0 || h <= 0 || alpha <= 0.001f)
		return;

	static const GLfloat kVerts[16] = {
		0.0f, 0.0f,  0.0f, 0.0f,
		1.0f, 0.0f,  1.0f, 0.0f,
		0.0f, 1.0f,  0.0f, 1.0f,
		1.0f, 1.0f,  1.0f, 1.0f
	};

	glUseProgram(m_program);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, tex);
	glUniform1i(m_uni_tex, 0);
	glUniform4f(m_uni_rect, static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h));
	glUniform2f(m_uni_screen, static_cast<float>(m_width), static_cast<float>(m_height));
	glUniform1f(m_uni_alpha, alpha);

	glEnableVertexAttribArray(m_attr_pos);
	glEnableVertexAttribArray(m_attr_uv);
	glVertexAttribPointer(m_attr_pos, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), kVerts);
	glVertexAttribPointer(m_attr_uv, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), kVerts + 2);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray(m_attr_pos);
	glDisableVertexAttribArray(m_attr_uv);
}

static inline void setUniformColor(GLint loc, const gRGB &c)
{
	float a = (255 - c.a) / 255.0f;
	glUniform4f(loc, c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, a);
}

void gGLCompositor::drawRoundedRect(const gGLRectCmd &cmd)
{
	if (!m_rect_program || cmd.rect.width() <= 0 || cmd.rect.height() <= 0 || cmd.alpha <= 0.001f)
		return;

	static const GLfloat kVerts[16] = {
		0.0f, 0.0f,  0.0f, 0.0f,
		1.0f, 0.0f,  1.0f, 0.0f,
		0.0f, 1.0f,  0.0f, 1.0f,
		1.0f, 1.0f,  1.0f, 1.0f
	};

	glUseProgram(m_rect_program);
	glUniform4f(m_runi_rect,
		static_cast<float>(cmd.rect.left()),
		static_cast<float>(cmd.rect.top()),
		static_cast<float>(cmd.rect.width()),
		static_cast<float>(cmd.rect.height()));
	glUniform2f(m_runi_screen, static_cast<float>(m_width), static_cast<float>(m_height));
	setUniformColor(m_runi_color0, cmd.color0);
	setUniformColor(m_runi_color1, cmd.color1);
	setUniformColor(m_runi_color2, cmd.color2);
	glUniform4f(m_runi_params,
		cmd.radius,
		cmd.borderWidth,
		static_cast<float>(cmd.gradDir),
		static_cast<float>(cmd.numColors));
	if (cmd.borderWidth <= 0.0f) glUniform4f(m_runi_borderColor, 0.0f, 0.0f, 0.0f, (cmd.cornerEdges & 15) / 255.0f); else setUniformColor(m_runi_borderColor, cmd.borderColor);
	glUniform1f(m_runi_alpha, cmd.alpha);

	glEnableVertexAttribArray(m_rattr_pos);
	glEnableVertexAttribArray(m_rattr_uv);
	glVertexAttribPointer(m_rattr_pos, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), kVerts);
	glVertexAttribPointer(m_rattr_uv, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), kVerts + 2);
	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	glDisableVertexAttribArray(m_rattr_pos);
	glDisableVertexAttribArray(m_rattr_uv);
}

void gGLCompositor::compositeLayers(const std::vector<gGLLayer> &layers, bool swap)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (!m_initialized)
		return;

	m_has_layers = (layers.size() > 1);

	eglMakeCurrent(m_display, m_surface, m_surface, m_context);
	glViewport(0, 0, m_fb_width, m_fb_height);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	glClear(GL_COLOR_BUFFER_BIT);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	std::vector<gGLRectCmd> bgRects, fgRects;
	auto qit = m_widget_rects.find(1);
	if (qit != m_widget_rects.end() && !qit->second.empty())
	{
		for (const auto &kv : qit->second)
		{
			if (kv.second.zOrder < 0)
				bgRects.push_back(kv.second);
			else
				fgRects.push_back(kv.second);
		}
		auto cmpRect = [](const gGLRectCmd &a, const gGLRectCmd &b) {
			if (a.zOrder != b.zOrder) return a.zOrder < b.zOrder;
			return a.seq < b.seq;
		};
		std::sort(bgRects.begin(), bgRects.end(), cmpRect);
		std::sort(fgRects.begin(), fgRects.end(), cmpRect);
		for (const gGLRectCmd &cmd : bgRects)
			drawRoundedRect(cmd);
	}

	for (const gGLRectCmd &cmd : fgRects)
		drawRoundedRect(cmd);
	for (const gGLRectCmd &cmd : m_frame_rects)
		drawRoundedRect(cmd);

	for (const gGLLayer &layer : layers)
	{
		if (!layer.surface)
			continue;

		TextureEntry &entry = m_textures[layer.key];
		uploadSurface(entry, layer.surface, layer.dirty);

		const float sx = (layer.size.width() > 0 && layer.surface->x > 0)
			? static_cast<float>(layer.size.width()) / layer.surface->x : 1.0f;
		const float sy = (layer.size.height() > 0 && layer.surface->y > 0)
			? static_cast<float>(layer.size.height()) / layer.surface->y : 1.0f;

		for (const TextureTile &tile : entry.tiles)
		{
			const int dx = layer.position.x() + static_cast<int>(tile.x * sx);
			const int dy = layer.position.y() + static_cast<int>(tile.y * sy);
			const int dw = static_cast<int>(tile.w * sx);
			const int dh = static_cast<int>(tile.h * sy);
			drawQuad(tile.tex, dx, dy, dw, dh, layer.alpha);
		}
	}

	if (swap)
		eglSwapBuffers(m_display, m_surface);
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

void gGLCompositor::setPendingDirtyRegion(const gRegion &dirty)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	m_pending_dirty |= dirty;
}

gRegion gGLCompositor::consumePendingDirtyRegion()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	gRegion out = m_pending_dirty;
	m_pending_dirty = gRegion();
	return out;
}

void gGLCompositor::blitSurface(gUnmanagedSurface *surface, const gRegion &dirty, bool swap)
{
	if (!surface)
		return;
	gGLLayer single;
	single.key = 1;
	single.surface = surface;
	single.position = ePoint(0, 0);
	single.size = eSize(surface->x, surface->y);
	single.dirty = dirty;
	single.alpha = 1.0f;
	single.zPosition = 0;
	std::vector<gGLLayer> list(1, single);
	compositeLayers(list, swap);
}

void gGLCompositor::swapBuffers()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (!m_initialized)
		return;
	eglMakeCurrent(m_display, m_surface, m_surface, m_context);
	eglSwapBuffers(m_display, m_surface);
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

bool gGLCompositor::readPixelsBGRA(void *dst, int width, int height, int stride)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (!m_initialized || !dst || width <= 0 || height <= 0)
		return false;

	eglMakeCurrent(m_display, m_surface, m_surface, m_context);
	int w = width < m_fb_width ? width : m_fb_width;
	int h = height < m_fb_height ? height : m_fb_height;
	std::vector<uint32_t> tmp(static_cast<size_t>(w) * h);
	glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, tmp.data());

	uint8_t *out = static_cast<uint8_t *>(dst);
	for (int y = 0; y < h; ++y)
	{
		const uint8_t *srcRow = reinterpret_cast<const uint8_t *>(&tmp[static_cast<size_t>(h - 1 - y) * w]);
		uint8_t *dstRow = out + y * stride;
		for (int x = 0; x < w; ++x)
		{
			dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
			dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
			dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
			dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
		}
	}
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	return true;
}
