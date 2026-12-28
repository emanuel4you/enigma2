#ifndef __lib_gdi_glcompositor_h
#define __lib_gdi_glcompositor_h

#include <lib/gdi/color.h>
#include <lib/gdi/erect.h>
#include <lib/gdi/gpixmap.h>
#include <lib/gdi/region.h>

#include <EGL/egl.h>
#include <EGL/fbdev_window.h>
#include <GLES2/gl2.h>

#include <map>
#include <mutex>
#include <vector>

struct gGLRectCmd
{
	eRect rect;
	gRGB color0;
	gRGB color1;
	gRGB color2;
	int numColors = 1;
	int gradDir = 0; // 0=solid, 1=vertical, 2=horizontal, 3=diagonal, 4=radial
	float radius = 0.0f;
	float borderWidth = 0.0f;
	gRGB borderColor;
	float alpha = 1.0f;
};

struct gGLLayer
{
	uintptr_t key;
	gUnmanagedSurface *surface;
	ePoint position;
	eSize size;
	gRegion dirty;
	float alpha;
	int zPosition;
	std::vector<gGLRectCmd> prePrimitives;
	std::vector<gGLRectCmd> postPrimitives;
};

class gGLCompositor
{
public:
	static gGLCompositor *getInstance();

	bool init(int width, int height);
	void shutdown();
	bool isActive() const { return m_initialized; }

	void removeLayer(uintptr_t key);
	void queueLayerRect(uintptr_t key, const gGLRectCmd &cmd, bool post = false);
	void clearLayerQueue(uintptr_t key);
	void compositeLayers(const std::vector<gGLLayer> &layers, bool swap = true);
	void blitSurface(gUnmanagedSurface *surface, const gRegion &dirty, bool swap = true);
	void drawRoundedRect(const gGLRectCmd &cmd);
	void swapBuffers();
	bool readPixelsBGRA(void *dst, int width, int height, int stride);

	int width() const { return m_width; }
	int height() const { return m_height; }

private:
	gGLCompositor();
	~gGLCompositor();

	struct TextureEntry
	{
		GLuint tex = 0;
		int width = 0;
		int height = 0;
		const void *lastDataPtr = nullptr;
	};

	struct LayerPrimitiveQueue
	{
		std::vector<gGLRectCmd> pre;
		std::vector<gGLRectCmd> post;
	};

	bool compileShaders();
	GLuint compileShader(GLenum type, const char *src);
	void uploadSurface(TextureEntry &entry, gUnmanagedSurface *surface, const gRegion &dirty);
	void drawQuad(GLuint tex, int x, int y, int w, int h, float alpha);

	static gGLCompositor *m_instance;
	mutable std::recursive_mutex m_mutex;

	bool m_initialized = false;
	int m_width = 0;
	int m_height = 0;
	int m_fb_width = 0;
	int m_fb_height = 0;

	EGLDisplay m_display = EGL_NO_DISPLAY;
	EGLSurface m_surface = EGL_NO_SURFACE;
	EGLContext m_context = EGL_NO_CONTEXT;
	fbdev_window m_native_window = { 0, 0 };

	GLuint m_program = 0;
	GLint m_attr_pos = -1;
	GLint m_attr_uv = -1;
	GLint m_uni_rect = -1;
	GLint m_uni_screen = -1;
	GLint m_uni_alpha = -1;
	GLint m_uni_tex = -1;

	GLuint m_rect_program = 0;
	GLint m_rattr_pos = -1;
	GLint m_rattr_uv = -1;
	GLint m_runi_rect = -1;
	GLint m_runi_screen = -1;
	GLint m_runi_color0 = -1;
	GLint m_runi_color1 = -1;
	GLint m_runi_color2 = -1;
	GLint m_runi_params = -1;      // radius, borderWidth, gradDir, numColors
	GLint m_runi_borderColor = -1;
	GLint m_runi_alpha = -1;

	std::map<uintptr_t, TextureEntry> m_textures;
	std::map<uintptr_t, LayerPrimitiveQueue> m_queues;
};

#endif
