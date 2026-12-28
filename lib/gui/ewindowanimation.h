#ifndef __lib_gui_ewindowanimation_h
#define __lib_gui_ewindowanimation_h

#include <lib/base/object.h>
#include <lib/base/ebase.h>
#include <lib/gdi/epoint.h>
#include <lib/gdi/esize.h>
#include <lib/python/swig.h>
#ifndef SWIG
#undef SWIG_PTR
#define SWIG_PTR(x)
#endif
#include <libsig_comp.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>

#ifndef SWIG
#include <Python.h>
#endif

class eProgressInterpolator: public iObject
{
	DECLARE_REF(eProgressInterpolator);
public:
	virtual ~eProgressInterpolator() {}
	virtual float interpolate(float t) const = 0;
};
SWIG_PTR(eProgressInterpolator);

class eLinearInterpolator: public eProgressInterpolator
{
public:
	eLinearInterpolator() {}
	float interpolate(float t) const override { return t; }
};
SWIG_PTR(eLinearInterpolator);

class eAcclerateInterpolator: public eProgressInterpolator
{
	float m_factor;
public:
	eAcclerateInterpolator(float factor = 1.0f): m_factor(factor > 0.0f ? factor : 1.0f) {}
	float interpolate(float t) const override
	{
		if (m_factor == 1.0f)
			return t * t;
		return std::pow(t, 2.0f * m_factor);
	}
};
SWIG_PTR(eAcclerateInterpolator);

class eDecelerateInterpolator: public eProgressInterpolator
{
	float m_factor;
public:
	eDecelerateInterpolator(float factor = 1.0f): m_factor(factor > 0.0f ? factor : 1.0f) {}
	float interpolate(float t) const override
	{
		if (m_factor == 1.0f)
			return 1.0f - (1.0f - t) * (1.0f - t);
		return 1.0f - std::pow(1.0f - t, 2.0f * m_factor);
	}
};
SWIG_PTR(eDecelerateInterpolator);

class eOvershootInterpolator: public eProgressInterpolator
{
	float m_tension;
public:
	eOvershootInterpolator(float tension = 2.0f): m_tension(tension) {}
	float interpolate(float t) const override
	{
		float s = t - 1.0f;
		return s * s * ((m_tension + 1.0f) * s + m_tension) + 1.0f;
	}
};
SWIG_PTR(eOvershootInterpolator);

class eBounceInterpolator: public eProgressInterpolator
{
	static float bounce(float t) { return t * t * 8.0f; }
public:
	eBounceInterpolator() {}
	float interpolate(float t) const override
	{
		t *= 1.1226f;
		if (t < 0.3535f) return bounce(t);
		if (t < 0.7408f) return bounce(t - 0.54719f) + 0.7f;
		if (t < 0.9644f) return bounce(t - 0.8526f) + 0.9f;
		return bounce(t - 1.0435f) + 0.95f;
	}
};
SWIG_PTR(eBounceInterpolator);

class eMatrix4x4
{
public:
	float m[4][4];

	eMatrix4x4()
	{
		for (int r = 0; r < 4; ++r)
			for (int c = 0; c < 4; ++c)
				m[r][c] = (r == c) ? 1.0f : 0.0f;
	}

	static eMatrix4x4 identity() { return eMatrix4x4(); }

	static eMatrix4x4 rotateX(float angleDeg)
	{
		eMatrix4x4 res;
		float rad = angleDeg * 3.14159265358979323846f / 180.0f;
		float c = std::cos(rad);
		float s = std::sin(rad);
		res.m[1][1] = c;
		res.m[1][2] = -s;
		res.m[2][1] = s;
		res.m[2][2] = c;
		return res;
	}

	static eMatrix4x4 rotateY(float angleDeg)
	{
		eMatrix4x4 res;
		float rad = angleDeg * 3.14159265358979323846f / 180.0f;
		float c = std::cos(rad);
		float s = std::sin(rad);
		res.m[0][0] = c;
		res.m[0][2] = s;
		res.m[2][0] = -s;
		res.m[2][2] = c;
		return res;
	}

	static eMatrix4x4 rotateZ(float angleDeg)
	{
		eMatrix4x4 res;
		float rad = angleDeg * 3.14159265358979323846f / 180.0f;
		float c = std::cos(rad);
		float s = std::sin(rad);
		res.m[0][0] = c;
		res.m[0][1] = -s;
		res.m[1][0] = s;
		res.m[1][1] = c;
		return res;
	}

	eMatrix4x4 operator*(const eMatrix4x4 &other) const
	{
		eMatrix4x4 out;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				float sum = 0.0f;
				for (int k = 0; k < 4; ++k)
					sum += m[r][k] * other.m[k][c];
				out.m[r][c] = sum;
			}
		}
		return out;
	}

	float at(int row, int col) const
	{
		if (row >= 0 && row < 4 && col >= 0 && col < 4)
			return m[row][col];
		return 0.0f;
	}
};

class eFloatAnimation: public iObject
{
	DECLARE_REF(eFloatAnimation);
	int64_t m_duration;
	float m_from;
	float m_to;
	bool m_reversed;
	ePtr<eProgressInterpolator> m_interpolator;
public:
	eFloatAnimation(int64_t duration, float from, float to, bool reversed = false, ePtr<eProgressInterpolator> interpolator = 0)
		: m_duration(duration), m_from(from), m_to(to), m_reversed(reversed), m_interpolator(interpolator) {}

	float progress(int64_t ms, bool reverse = false) const
	{
		if (m_duration <= 0)
			return 1.0f;
		float t = static_cast<float>(ms) / static_cast<float>(m_duration);
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		if (m_reversed ^ reverse)
			t = 1.0f - t;
		return m_interpolator ? m_interpolator->interpolate(t) : t;
	}

	float at(int64_t ms, bool reverse = false) const
	{
		float p = progress(ms, reverse);
		return m_from + (m_to - m_from) * p;
	}

	void reset(bool reversed = false) { m_reversed = reversed; }
	void setReversed(bool reversed) { m_reversed = reversed; }
	int64_t getDuration() const { return m_duration; }
	void setDuration(int64_t ms) { m_duration = ms; }
	float getFromValue() const { return m_from; }
	void setFromValue(float value) { m_from = value; }
	float getToValue() const { return m_to; }
	void setToValue(float value) { m_to = value; }
	ePtr<eFloatAnimation> copy() const { return new eFloatAnimation(m_duration, m_from, m_to, m_reversed, m_interpolator); }
};
SWIG_PTR(eFloatAnimation);

class ePointAnimation: public iObject
{
	DECLARE_REF(ePointAnimation);
	int64_t m_duration;
	ePoint m_from;
	ePoint m_to;
	float m_factor;
	bool m_reversed;
	ePtr<eProgressInterpolator> m_interpolator;
	bool m_isReverse;
	bool m_animateX;
	bool m_animateY;
public:
	ePointAnimation(int64_t duration, ePoint from, ePoint to, float factor = 1.0f, bool reversed = false, ePtr<eProgressInterpolator> interpolator = 0, bool isReverse = false, bool animateX = true, bool animateY = true)
		: m_duration(duration), m_from(from), m_to(to), m_factor(factor), m_reversed(reversed), m_interpolator(interpolator), m_isReverse(isReverse), m_animateX(animateX), m_animateY(animateY) {}

	ePoint at(int64_t ms, bool reverse = false) const
	{
		float t = (m_duration <= 0) ? 1.0f : static_cast<float>(ms) / static_cast<float>(m_duration);
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		if (m_reversed ^ reverse)
			t = 1.0f - t;
		float p = m_interpolator ? m_interpolator->interpolate(t) : t;
		int dx = m_animateX ? static_cast<int>(m_from.x() + (m_to.x() - m_from.x()) * p) : 0;
		int dy = m_animateY ? static_cast<int>(m_from.y() + (m_to.y() - m_from.y()) * p) : 0;
		return ePoint(dx, dy);
	}

	void reset(bool reversed = false) { m_reversed = reversed; }
	void setReversed(bool reversed) { m_reversed = reversed; }
	int64_t getDuration() const { return m_duration; }
	void setDuration(int64_t ms) { m_duration = ms; }
	ePoint getFromValue() const { return m_from; }
	void setFromValue(ePoint value) { m_from = value; }
	ePoint getToValue() const { return m_to; }
	void setToValue(ePoint value) { m_to = value; }
	ePtr<ePointAnimation> copy() const { return new ePointAnimation(m_duration, m_from, m_to, m_factor, m_reversed, m_interpolator, m_isReverse, m_animateX, m_animateY); }
};
SWIG_PTR(ePointAnimation);

class eSizeAnimation: public iObject
{
	DECLARE_REF(eSizeAnimation);
	int64_t m_duration;
	eSize m_from;
	eSize m_to;
	bool m_reversed;
	ePtr<eProgressInterpolator> m_interpolator;
	bool m_isReverse;
	bool m_animateW;
	bool m_animateH;
	bool m_centered;
public:
	eSizeAnimation(int64_t duration, eSize from, eSize to, bool reversed = false, ePtr<eProgressInterpolator> interpolator = 0, bool isReverse = false, bool animateW = true, bool animateH = true, bool centered = false)
		: m_duration(duration), m_from(from), m_to(to), m_reversed(reversed), m_interpolator(interpolator), m_isReverse(isReverse), m_animateW(animateW), m_animateH(animateH), m_centered(centered) {}

	bool isCentered() const { return m_centered; }
	bool animateW() const { return m_animateW; }
	bool animateH() const { return m_animateH; }
	bool isReverseAnim() const { return m_isReverse; }

	eSize at(int64_t ms, bool reverse = false) const
	{
		float t = (m_duration <= 0) ? 1.0f : static_cast<float>(ms) / static_cast<float>(m_duration);
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		if (m_reversed ^ reverse)
			t = 1.0f - t;
		float p = m_interpolator ? m_interpolator->interpolate(t) : t;
		int w = m_animateW ? static_cast<int>(m_from.width() + (m_to.width() - m_from.width()) * p) : m_to.width();
		int h = m_animateH ? static_cast<int>(m_from.height() + (m_to.height() - m_from.height()) * p) : m_to.height();
		return eSize(w, h);
	}

	void reset(bool reversed = false) { m_reversed = reversed; }
	void setReversed(bool reversed) { m_reversed = reversed; }
	int64_t getDuration() const { return m_duration; }
	void setDuration(int64_t ms) { m_duration = ms; }
	eSize getFromValue() const { return m_from; }
	void setFromValue(eSize value) { m_from = value; }
	eSize getToValue() const { return m_to; }
	void setToValue(eSize value) { m_to = value; }
	ePtr<eSizeAnimation> copy() const { return new eSizeAnimation(m_duration, m_from, m_to, m_reversed, m_interpolator, m_isReverse, m_animateW, m_animateH, m_centered); }
};
SWIG_PTR(eSizeAnimation);

class eMatrixAnimation: public iObject
{
	DECLARE_REF(eMatrixAnimation);
	int64_t m_duration;
	eMatrix4x4 m_from;
	eMatrix4x4 m_to;
	bool m_reversed;
	ePtr<eProgressInterpolator> m_interpolator;
public:
	eMatrixAnimation(int64_t duration, eMatrix4x4 from, eMatrix4x4 to, bool reversed = false, ePtr<eProgressInterpolator> interpolator = 0)
		: m_duration(duration), m_from(from), m_to(to), m_reversed(reversed), m_interpolator(interpolator) {}

	eMatrix4x4 at(int64_t ms, bool reverse = false) const
	{
		float t = (m_duration <= 0) ? 1.0f : static_cast<float>(ms) / static_cast<float>(m_duration);
		if (t < 0.0f) t = 0.0f;
		if (t > 1.0f) t = 1.0f;
		if (m_reversed ^ reverse)
			t = 1.0f - t;
		float p = m_interpolator ? m_interpolator->interpolate(t) : t;
		eMatrix4x4 out;
		for (int r = 0; r < 4; ++r)
			for (int c = 0; c < 4; ++c)
				out.m[r][c] = m_from.m[r][c] + (m_to.m[r][c] - m_from.m[r][c]) * p;
		return out;
	}

	void reset(bool reversed = false) { m_reversed = reversed; }
	void setReversed(bool reversed) { m_reversed = reversed; }
	int64_t getDuration() const { return m_duration; }
	void setDuration(int64_t ms) { m_duration = ms; }
	eMatrix4x4 getFromValue() const { return m_from; }
	void setFromValue(eMatrix4x4 value) { m_from = value; }
	eMatrix4x4 getToValue() const { return m_to; }
	void setToValue(eMatrix4x4 value) { m_to = value; }
	ePtr<eMatrixAnimation> copy() const { return new eMatrixAnimation(m_duration, m_from, m_to, m_reversed, m_interpolator); }
};
SWIG_PTR(eMatrixAnimation);

class eWindowAnimationSet: public iObject
{
	DECLARE_REF(eWindowAnimationSet);
	bool m_internal = false;
	std::string m_key;
	std::string m_name;
	ePtr<eFloatAnimation> m_alpha;
	ePtr<eFloatAnimation> m_alphaReverse;
	ePtr<ePointAnimation> m_pos;
	ePtr<ePointAnimation> m_posReverse;
	ePtr<eSizeAnimation> m_size;
	ePtr<eSizeAnimation> m_sizeReverse;
	ePtr<eMatrixAnimation> m_matrix;
	ePtr<eMatrixAnimation> m_matrixReverse;
public:
	eWindowAnimationSet() {}
	bool isInternal() const { return m_internal; }
	std::string getKey() const { return m_key; }
	std::string getName() const { return m_name; }
	ePtr<eFloatAnimation> getAlpha() const { return m_alpha; }
	ePtr<eFloatAnimation> getAlphaReverse() const { return m_alphaReverse; }
	ePtr<ePointAnimation> getPos() const { return m_pos; }
	ePtr<ePointAnimation> getPosReverse() const { return m_posReverse; }
	ePtr<eSizeAnimation> getSize() const { return m_size; }
	ePtr<eSizeAnimation> getSizeReverse() const { return m_sizeReverse; }
	ePtr<eMatrixAnimation> getMatrix() const { return m_matrix; }
	ePtr<eMatrixAnimation> getMatrixReverse() const { return m_matrixReverse; }

	void setInternal(bool internal) { m_internal = internal; }
	void setKey(const std::string &key) { m_key = key; }
	void setName(const std::string &name) { m_name = name; }
	void setAlpha(ePtr<eFloatAnimation> alpha) { m_alpha = alpha; }
	void setAlphaReverse(ePtr<eFloatAnimation> alpha) { m_alphaReverse = alpha; }
	void setPos(ePtr<ePointAnimation> pos) { m_pos = pos; }
	void setPosReverse(ePtr<ePointAnimation> pos) { m_posReverse = pos; }
	void setSize(ePtr<eSizeAnimation> size) { m_size = size; }
	void setSizeReverse(ePtr<eSizeAnimation> size) { m_sizeReverse = size; }
	void setMatrix(ePtr<eMatrixAnimation> matrix) { m_matrix = matrix; }
	void setMatrixReverse(ePtr<eMatrixAnimation> matrix) { m_matrixReverse = matrix; }
};
SWIG_PTR(eWindowAnimationSet);

class eWindowAnimationManager
{
public:
	static constexpr const char *KEY_DISABLED = "_-disabled-_";

	static void setAnimationSet(ePtr<eWindowAnimationSet> set);
	static ePtr<eWindowAnimationSet> getAnimationSet(const std::string &key);
#ifndef SWIG
	static PyObject *getAnimations();
#else
	static PyObject *getAnimations();
#endif
	static void setDefault(const std::string &key);
	static std::string getDefault();
	static void setAnimationsEnabled(bool enabled);
	static bool isAnimationsEnabled();
	static void setWidgetDefault();
	static bool isWidgetAnimationsEnabled();
	static void setWidgetAnimationsEnabled(bool enabled);

	static PSignal0<void> defaultAnimationChanged;
	static PSignal0<void> defaultWidgetAnimationChanged;
};

#endif
