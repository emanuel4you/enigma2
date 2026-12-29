# -*- coding: utf-8 -*-
from Components.Converter.Converter import Converter
from enigma import iServiceInformation, iPlayableService, eAVControl
from Components.Element import cached
from os import path

try:
	from enigma import CT_MPEG2, CT_H264, CT_MPEG1, CT_MPEG4_PART2, CT_VC1, CT_VC1_SIMPLE_MAIN, CT_H265, CT_DIVX311, CT_DIVX4, CT_SPARK, CT_VP6, CT_VP8, CT_VP9, CT_H263, CT_MJPEG, CT_REAL, CT_AVS, CT_UNKNOWN
except ImportError:
	CT_MPEG2, CT_H264, CT_MPEG1, CT_MPEG4_PART2, CT_VC1, CT_VC1_SIMPLE_MAIN, CT_H265, CT_DIVX311, CT_DIVX4, CT_SPARK, CT_VP6, CT_VP8, CT_VP9, CT_H263, CT_MJPEG, CT_REAL, CT_AVS, CT_UNKNOWN = 0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, -1

class ServiceResolution(Converter, object):
	VIDEO_INFO = 0
	VIDEO_INFOCODEC = 1
	VIDEO_CODEC = 2

	def __init__(self, type):
		Converter.__init__(self, type)
		ev_type_ready = getattr(iPlayableService, "evVideoTypeReady", iPlayableService.evUpdatedInfo)
		base_events = (iPlayableService.evVideoSizeChanged, iPlayableService.evVideoProgressiveChanged, iPlayableService.evVideoFramerateChanged, iPlayableService.evUpdatedInfo)
		codec_events = base_events + (ev_type_ready,)
		self.type, self.interesting_events = {
			"VideoInfo": (self.VIDEO_INFO, base_events),
			"VideoInfoCodec": (self.VIDEO_INFOCODEC, codec_events),
			"VideoCodec": (self.VIDEO_CODEC, codec_events),
		}[type]

	@cached
	def getBoolean(self):
		service = self.source.service
		info = service and service.info()
		if not info:
			return False
		if self.type == self.VIDEO_INFO:
			xr = info.getInfo(iServiceInformation.sVideoWidth)
			yr = info.getInfo(iServiceInformation.sVideoHeight)
			return bool(xr > 0 and yr > 0)
		return False

	boolean = property(getBoolean)

	def _read_video_dims(self, info):
		vinfo = info.getInfoString(iServiceInformation.sVideoInfo) or ""
		vparts = [int(v) for v in vinfo.split("|")] if "|" in vinfo else []

		xr = vparts[0] if len(vparts) >= 2 and vparts[0] > 0 else info.getInfo(iServiceInformation.sVideoWidth)
		if (not xr or xr <= 0) and path.exists("/sys/class/video/frame_width"):
			try:
				xr = int(open("/sys/class/video/frame_width").read().strip(), 0)
			except Exception:
				xr = 0
		if not xr or xr <= 0:
			xr = eAVControl.getInstance().getResolutionX(0)

		yr = vparts[1] if len(vparts) >= 2 and vparts[1] > 0 else info.getInfo(iServiceInformation.sVideoHeight)
		if (not yr or yr <= 0) and path.exists("/sys/class/video/frame_height"):
			try:
				yr = int(open("/sys/class/video/frame_height").read().strip(), 0)
			except Exception:
				yr = 0
		if not yr or yr <= 0:
			yr = eAVControl.getInstance().getResolutionY(0)

		fr = vparts[2] if len(vparts) >= 3 and vparts[2] > 0 else info.getInfo(iServiceInformation.sFrameRate)
		if not fr or fr <= 0:
			fr = eAVControl.getInstance().getFrameRate(0)
		if (not fr or fr <= 0) and path.exists("/proc/stb/vmpeg/0/frame_rate"):
			try:
				fr = int(open("/proc/stb/vmpeg/0/frame_rate").read().strip(), 0)
			except Exception:
				fr = 0
		if not fr or fr <= 0:
			fr = 25000

		prog = vparts[3] if len(vparts) >= 4 and vparts[3] >= 0 else info.getInfo(iServiceInformation.sProgressive)
		if prog < 0:
			prog = eAVControl.getInstance().getProgressive()
		if prog < 0:
			prog = 1

		if not prog and fr <= 30000:
			fr *= 2
		fr = int((fr + 500) // 1000)
		return xr, yr, prog, fr

	def getText(self):
		service = self.source.service
		info = service and service.info()
		if not info:
			return ""

		xres = yres = p = frame_rate = ""
		if self.type in [self.VIDEO_INFO, self.VIDEO_INFOCODEC]:
			xr, yr, prog, fr = self._read_video_dims(info)
			if xr > 0 and yr > 0 and fr > 0:
				xres = str(xr)
				yres = str(yr)
				frame_rate = str(fr)
				p = "p" if prog else "i"
			if self.type == self.VIDEO_INFO:
				return f"{xres}x{yres}{p}{frame_rate}" if xres else ""

		if self.type in [self.VIDEO_INFOCODEC, self.VIDEO_CODEC]:
			ctype = info.getInfo(iServiceInformation.sVideoType)
			codec = {
				CT_MPEG2: "MPEG2", CT_H264: "H.264/AVC", CT_MPEG1: "MPEG1", CT_MPEG4_PART2: "MPEG4",
				CT_VC1: "VC1", CT_VC1_SIMPLE_MAIN: "WMV3", CT_H265: "H.265/HEVC", CT_DIVX311: "DIVX3",
				CT_DIVX4: "DIVX4", CT_SPARK: "SPARK", CT_VP6: "VP6", CT_VP8: "VP8",
				CT_VP9: "VP9", CT_H263: "H.263", CT_MJPEG: "MJPEG", CT_REAL: "RV",
				CT_AVS: "AVS", CT_UNKNOWN: "",
			}.get(ctype, "")
			if not codec and path.exists("/proc/stb/vmpeg/0/codec"):
				try:
					codec = open("/proc/stb/vmpeg/0/codec").read().strip().replace("H.264 (MPEG4 AVC)", "H.264/AVC").replace("H.265 (HEVC)", "H.265/HEVC")
				except Exception:
					pass
			if self.type == self.VIDEO_INFOCODEC:
				if not xres:
					return ""
				return f"{xres}x{yres}{p}{frame_rate} [{codec}]" if codec else f"{xres}x{yres}{p}{frame_rate}"
			return codec
		return ""

	text = property(getText)

	def changed(self, what):
		if what[0] != self.CHANGED_SPECIFIC or what[1] in self.interesting_events:
			Converter.changed(self, what)
