#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <lib/gdi/glcompositor.h>
#include <lib/base/eerror.h>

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
	"precision mediump float;\n"
	"uniform sampler2D uTex;\n"
	"uniform float uAlpha;\n"
	"varying vec2 vUV;\n"
	"void main() {\n"
	"    vec4 c = texture2D(uTex, vUV).bgra;\n"
	"    gl_FragColor = vec4(c.rgb * uAlpha, c.a * uAlpha);\n"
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
		char log[512];
		glGetProgramInfoLog(m_program, sizeof(log), nullptr, log);
		eWarning("[gGLCompositor] Program link failed: %s", log);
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

	eglSwapInterval(m_display, 1);

	if (!compileShaders())
	{
		shutdown();
		return false;
	}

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

	eDebug("[gGLCompositor] Mali EGL %d.%d + GLES2 compositor active (skin=%dx%d -> fb=%dx%d, renderer=%s)",
		major, minor, width, height, fbW, fbH, reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	return true;
}

void gGLCompositor::shutdown()
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);

	if (m_display != EGL_NO_DISPLAY && m_context != EGL_NO_CONTEXT)
	{
		eglMakeCurrent(m_display, m_surface, m_surface, m_context);
		for (auto &kv : m_textures)
			if (kv.second.tex)
				glDeleteTextures(1, &kv.second.tex);
		m_textures.clear();

		if (m_program)
		{
			glDeleteProgram(m_program);
			m_program = 0;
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
		// keep display handle alive for libMali.so
		m_display = EGL_NO_DISPLAY;
	}

	m_initialized = false;
	m_width = 0;
	m_height = 0;
	m_fb_width = 0;
	m_fb_height = 0;
}

void gGLCompositor::removeLayer(uintptr_t key)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	auto it = m_textures.find(key);
	if (it != m_textures.end())
	{
		if (m_initialized && it->second.tex)
		{
			eglMakeCurrent(m_display, m_surface, m_surface, m_context);
			glDeleteTextures(1, &it->second.tex);
		}
		m_textures.erase(it);
	}
}

void gGLCompositor::uploadSurface(TextureEntry &entry, gUnmanagedSurface *surface, const gRegion &dirty)
{
	if (!surface || !surface->data || surface->bpp != 32 || surface->x <= 0 || surface->y <= 0)
		return;

	bool fullUpload = false;
	if (!entry.tex || entry.width != surface->x || entry.height != surface->y)
	{
		if (entry.tex)
			glDeleteTextures(1, &entry.tex);
		glGenTextures(1, &entry.tex);
		glBindTexture(GL_TEXTURE_2D, entry.tex);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		entry.width = surface->x;
		entry.height = surface->y;
		fullUpload = true;
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D, entry.tex);
	}

	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

	const int rowPixels = surface->stride / 4;
	if (fullUpload || dirty.empty())
	{
		if (rowPixels == surface->x)
		{
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surface->x, surface->y, 0, GL_RGBA, GL_UNSIGNED_BYTE, surface->data);
		}
		else
		{
			std::vector<uint32_t> packed(static_cast<size_t>(surface->x) * surface->y);
			const uint8_t *src = static_cast<const uint8_t *>(surface->data);
			for (int y = 0; y < surface->y; ++y)
				std::memcpy(&packed[static_cast<size_t>(y) * surface->x], src + y * surface->stride, surface->x * 4);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surface->x, surface->y, 0, GL_RGBA, GL_UNSIGNED_BYTE, packed.data());
		}
		return;
	}

	const std::vector<eRect> &rects = dirty.rects;
	std::vector<uint32_t> subBuf;
	for (const eRect &r : rects)
	{
		eRect cr = r & eRect(0, 0, surface->x, surface->y);
		if (cr.empty())
			continue;
		const int w = cr.width();
		const int h = cr.height();
		subBuf.resize(static_cast<size_t>(w) * h);
		const uint8_t *src = static_cast<const uint8_t *>(surface->data) + cr.top() * surface->stride + cr.left() * 4;
		for (int y = 0; y < h; ++y)
			std::memcpy(&subBuf[static_cast<size_t>(y) * w], src + y * surface->stride, w * 4);
		glTexSubImage2D(GL_TEXTURE_2D, 0, cr.left(), cr.top(), w, h, GL_RGBA, GL_UNSIGNED_BYTE, subBuf.data());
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

void gGLCompositor::compositeLayers(const std::vector<gGLLayer> &layers, bool swap)
{
	std::lock_guard<std::recursive_mutex> lock(m_mutex);
	if (!m_initialized)
		return;

	eglMakeCurrent(m_display, m_surface, m_surface, m_context);
	glViewport(0, 0, m_fb_width, m_fb_height);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	glClear(GL_COLOR_BUFFER_BIT);

	glUseProgram(m_program);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	for (const gGLLayer &layer : layers)
	{
		if (!layer.surface)
			continue;
		TextureEntry &entry = m_textures[layer.key];
		uploadSurface(entry, layer.surface, layer.dirty);
		int w = layer.size.width() > 0 ? layer.size.width() : layer.surface->x;
		int h = layer.size.height() > 0 ? layer.size.height() : layer.surface->y;
		drawQuad(entry.tex, layer.position.x(), layer.position.y(), w, h, layer.alpha);
	}

	if (swap)
		eglSwapBuffers(m_display, m_surface);
	eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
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
	int w = width < m_width ? width : m_width;
	int h = height < m_height ? height : m_height;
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
	return true;
}
