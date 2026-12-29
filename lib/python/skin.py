try:
	from PIL import Image as _PILImage
	if not hasattr(_PILImage, "ANTIALIAS") and hasattr(_PILImage, "Resampling"):
		_PILImage.ANTIALIAS = _PILImage.Resampling.LANCZOS
except Exception:
	pass
from glob import glob
from os import listdir, unlink
from os.path import dirname, getmtime, isfile, join, splitext
from re import fullmatch
from traceback import print_exc
from xml.etree.ElementTree import Element, ElementTree, fromstring

from enigma import BT_ALPHABLEND, BT_ALPHATEST, BT_HALIGN_CENTER, BT_HALIGN_LEFT, BT_HALIGN_RIGHT, BT_KEEP_ASPECT_RATIO, BT_SCALE, BT_VALIGN_BOTTOM, BT_VALIGN_CENTER, BT_VALIGN_TOP, addFont, clearFonts, clearPixmapCache, eLabel, eListbox, eListboxPythonMultiContent, ePixmap, ePoint, eQRCode, eRect, eRectangle, eScrollConfig, eSize, eSlider, eStack, eSubtitleWidget, eWidget, eWindow, eWindowStyleManager, eWindowStyleSkinned, gFont, gMainDC, gRGB, getDesktop, getFontFaces

from Components.config import ConfigEnableDisable, ConfigSelection, ConfigSubsection, ConfigText, DEFAULT_READONLY_COLOR, config, setReadOnlyColor
from Components.SystemInfo import BoxInfo
from Components.Sources.Source import ObsoleteSource
from Tools.Directories import SCOPE_FONTS, SCOPE_GUISKIN, SCOPE_LCDSKIN, SCOPE_SKINS, clearResolveLists, fileReadXML, pathExists, resolveFilename
from Tools.Import import my_import
from Tools.LoadPixmap import LoadPixmap

MODULE_NAME = __name__.split(".")[-1].capitalize()

if BoxInfo.getItem("SmallFlash"):
	DEFAULT_SKIN = "Umbra/skin.xml" if BoxInfo.getItem("fhdskin") else "Umbra/HD/skin.xml"
else:
	DEFAULT_SKIN = "MetrixHD/skin.xml"
EMERGENCY_SKIN = "skin_default/skin.xml"
EMERGENCY_NAME = "Default OE-A"
DEFAULT_DISPLAY_SKIN = "skin_display_grautec.xml" if BoxInfo.getItem("grautec") else "skin_display.xml"
USER_SKIN = "skin_user.xml"
USER_SKIN_TEMPLATE = "skin_user_%s.xml"
SUBTITLE_SKIN = "skin_subtitles.xml"

GUI_SKIN_ID = 0  # Main frame-buffer.
DISPLAY_SKIN_ID = 2 if BoxInfo.getItem("model").startswith("dm") else 1  # Front panel / display / LCD.

# MANDATORY_WIDGETS AUTOGENERATION
# START
MANDATORY_WIDGETS = {
	"DeviceManager": ["devicelist"],
	"FileCommanderImageViewer": ["infolabels"],
	"FileCommanderPictureViewer": ["infolabels"],
	"LocationBox": ["fileheading", "quickselect"],
	"MessageBox": ["icon", "list", "text"],
	"QuickMenu": ["mainlist"],
	"SeekBar": ["length"],
	"Setup": ["config", "footnote", "description"],
	"TimerLog": ["log"],
}
# END

domScreens = {}  # Dictionary of skin based screens.
colors = {  # Dictionary of skin color names.
	"key_back": gRGB(0x00313131),
	"key_blue": gRGB(0x0018188B),
	"key_green": gRGB(0x001F771F),
	"key_red": gRGB(0x009F1313),
	"key_text": gRGB(0x00FFFFFF),
	"key_yellow": gRGB(0x00A08500)
}
gradients = {}  # Dictionary of skin color names whose value is a gradient spec.
fonts = {  # Dictionary of predefined and skin defined font aliases.
	"Body": ("Regular", 18, 22, 16),
	"ChoiceList": ("Regular", 20, 24, 18)
}
parameters = {}  # Dictionary of skin parameters used to modify code behavior.
screens = {}  # Dictionary of images associated with screen entries.
menus = {}  # Dictionary of images associated with menu entries.
setups = {}  # Dictionary of images associated with setup menus.
switchPixmap = {}  # Dictionary of switch images.
windowStyles = {}  # Dictionary of window styles for each screen ID.
resolutions = {}  # Dictionary of screen resolutions for each screen ID.
scrollLabelStyle = {}  # Dictionary of scrollLabel widget defaults.
subtitleFonts = {}  # Dictionary of predefined subtitle fonts.
constantWidgets = {}
layouts = {}
variables = {}
isVTISkin = False  # Temporary flag to suppress errors in OpenATV.

config.skin = ConfigSubsection()
skin = resolveFilename(SCOPE_SKINS, DEFAULT_SKIN)
if not isfile(skin):
	print(f"[Skin] Error: Default skin '{skin}' is not readable or is not a file!  Using emergency skin.")
	DEFAULT_SKIN = EMERGENCY_SKIN
config.skin.primary_skin = ConfigText(default=DEFAULT_SKIN)
config.skin.display_skin = ConfigText(default=DEFAULT_DISPLAY_SKIN)
config.skin.FallbackFont = ConfigSelection(default="fallback.font", choices=[("fallback.font", "Fallback Font 1"), ("AbyssinicaSIL-Regular.ttf", "Fallback Font 2")])
config.skin.autorefresh = ConfigEnableDisable(default=False)
currentPrimarySkin = None
currentDisplaySkin = None
callbacks = []
runCallbacks = False
onReload = []


# Skins are loaded in order of priority.  Skin with highest priority is
# loaded last.  This is usually the user-specified skin.  In this way
# any duplicated screens will be replaced by a screen of the same name
# with a higher priority.
#
# GUI skins are saved in the settings file as the path relative to
# SCOPE_SKINS.  The full path is NOT saved.  E.g. "MySkin/skin.xml"
#
# Display skins are saved in the settings file as the path relative to
# SCOPE_LCDSKIN.  The full path is NOT saved.
# E.g. "MySkin/skin_display.xml"
#
def InitSkins():
	global currentPrimarySkin, currentDisplaySkin
	# #################################################################################################
	if isfile("/etc/.restore_skins"):
		unlink("/etc/.restore_skins")
		lastPath = ""
		for skin in sorted(glob("/usr/lib/enigma2/python/Plugins/Extensions/*/ActivateSkinSettings.py*")):
			try:
				print(f"[Skin] RESTORE_SKIN: Restore skin from '{skin}'...")
				skinPath, skinExt = splitext(skin)
				if skinPath == lastPath or skinExt not in (".py", ".pyc"):
					print("[Skin] RESTORE_SKIN: Skip!")
					continue
				lastPath = skinPath
				if getattr(__import__(skin.replace("/usr/lib/enigma2/python/", "").replace(skinExt, "").replace("/", "."), fromlist=["ActivateSkinSettings"]), "ActivateSkinSettings")().WriteSkin(True):
					print("[Skin] RESTORE_SKIN: Failed!")
				else:
					print("[Skin] RESTORE_SKIN: Done!")
			except Exception as err:
				print(f"[Skin] RESTORE_SKIN: Error occurred!  ({err})")
	# #################################################################################################
	runCallbacks = False
	# Add the emergency skin.  This skin should provide enough functionality
	# to enable basic GUI functions to work.
	loadSkin(EMERGENCY_SKIN, scope=SCOPE_GUISKIN, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID)
	# Add the subtitle skin.
	loadSkin(SUBTITLE_SKIN, scope=SCOPE_GUISKIN, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID)
	# Add the main GUI skin.
	currentPrimarySkin = None
	result = []
	for skin, name in [(config.skin.primary_skin.value, "current"), (DEFAULT_SKIN, "default")]:
		if skin in result:  # Don't try to add a skin that has already failed.
			continue
		config.skin.primary_skin.value = skin
		if loadSkin(config.skin.primary_skin.value, scope=SCOPE_GUISKIN, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID):
			currentPrimarySkin = config.skin.primary_skin.value
			break
		print(f"[Skin] Error: Adding {name} GUI skin '{config.skin.primary_skin.value}' has failed!")
		result.append(skin)
	# Add the front panel / display / lcd skin.
	result = []
	for skin, name in [(config.skin.display_skin.value, "current"), (DEFAULT_DISPLAY_SKIN, "default")]:
		if skin in result:  # Don't try to add a skin that has already failed.
			continue
		config.skin.display_skin.value = skin
		if loadSkin(config.skin.display_skin.value, scope=SCOPE_LCDSKIN, desktop=getDesktop(DISPLAY_SKIN_ID), screenID=DISPLAY_SKIN_ID):
			currentDisplaySkin = config.skin.display_skin.value
			break
		print(f"[Skin] Error: Adding {name} display skin '{config.skin.display_skin.value}' has failed!")
		result.append(skin)
	# Add the activated optional skin parts.
	if currentPrimarySkin is not None:
		partsDir = resolveFilename(SCOPE_GUISKIN, join(dirname(currentPrimarySkin), "mySkin", ""))
		if pathExists(partsDir) and currentPrimarySkin != DEFAULT_SKIN:
			for file in sorted(listdir(partsDir)):
				if file.startswith("skin_") and file.endswith(".xml"):
					partsFile = join(partsDir, file)
					if not loadSkin(partsFile, scope=SCOPE_GUISKIN, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID):
						print(f"[Skin] Error: Failed to load modular skin file '{partsFile}'!")
	# Add an optional skin related user skin "user_skin_<SkinName>.xml".  If there is
	# not a skin related user skin then try to add am optional generic user skin.
	result = None
	if isfile(resolveFilename(SCOPE_SKINS, config.skin.primary_skin.value)):
		name = USER_SKIN_TEMPLATE % dirname(config.skin.primary_skin.value)
		if isfile(resolveFilename(SCOPE_GUISKIN, name)):
			result = loadSkin(name, scope=SCOPE_GUISKIN, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID)
	if result is None:
		loadSkin(USER_SKIN, scope=SCOPE_GUISKIN, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID)
	resolution = resolutions.get(GUI_SKIN_ID, (0, 0, 0))
	if resolution[0] and resolution[1]:
		gMainDC.getInstance().setResolution(resolution[0], resolution[1])
		getDesktop(GUI_SKIN_ID).resize(eSize(resolution[0], resolution[1]))
	runCallbacks = True  # noqa F841
	# Load all XML templates.
	reloadSkinTemplates()
	resolved = resolveFilename(SCOPE_FONTS, "enigma2icons.ttf")
	if isfile(resolved):
		addFont(resolved, "enigma2icons", 100, False, 0)


# Method to load a skin XML file into the skin data structures.
#
def _loadPixmapSized(path, desktop=None, cached=True, width=0, height=0):
	if path and path.lower().endswith(".svg") and width > 0 and height > 0:
		return LoadPixmap(path, desktop, cached, width=width, height=height)
	return LoadPixmap(path, desktop, cached)

def _parseDreamCornerDia(val, is_dia=True):
	parts = [x.strip() for x in str(val).split(",")]
	r = int(float(parts[0]))
	if is_dia:
		r = r // 2
	edges = 15
	if len(parts) > 1:
		dir_map = {
			"topleft": 1, "top-left": 1,
			"topright": 2, "top-right": 2,
			"bottomleft": 4, "bottom-left": 4,
			"bottomright": 8, "bottom-right": 8,
			"top": 3, "bottom": 12, "left": 5, "right": 10, "all": 15
		}
		mask = 0
		for edge in parts[1:]:
			mask |= dir_map.get(edge.lower(), 0)
		if mask:
			edges = mask
	return r, edges

def applySingleAttribute(guiObject, desktop, attrib, value, scale=((1, 1), (1, 1))):
	applyAllAttributes(guiObject, desktop, [(attrib, value)], scale)

class ComponentSizes:
	CONFIG_LIST = "ConfigList"
	CHOICELIST = "ChoiceList"
	FILE_LIST = "FileList"
	MULTI_FILE_SELECT_LIST = "MultiFileSelectList"
	HELP_MENU_LIST = "HelpMenuList"
	PARENTAL_CONTROL_LIST = "ParentalControlList"
	SELECTION_LIST = "SelectionList"
	SERVICE_LIST = "ServiceList"
	SERVICE_INFO_LIST = "ServiceInfoList"
	TIMER_LIST = "TimerList"
	MOVIE_LIST = "MovieList"
	NIM_SETUP = "NimSetup"
	TIMELINE_TEXT = "TimelineText"
	MENU_PIXMAP = "MenuPixmap"
	ITEM_HEIGHT = "itemHeight"
	ITEM_WIDTH = "itemWidth"
	TEMPLATE = "template"
	TEXT_X = "textX"
	TEXT_Y = "textY"
	TEXT_WIDTH = "textWidth"
	TEXT_HEIGHT = "textHeight"
	PIXMAP_X = "pixmapX"
	PIXMAP_Y = "pixmapY"
	PIXMAP_WIDTH = "pixmapWidth"
	PIXMAP_HEIGHT = "pixmapHeight"
	def __init__(self, style_id=0):
		self.components = {}
	def __getitem__(self, component_id):
		return self.components.get(component_id, {})
	def itemHeight(self, component_id, default=30):
		return self.components.get(component_id, {}).get(self.ITEM_HEIGHT, default) or 30
	def itemWidth(self, component_id, default=30):
		return self.components.get(component_id, {}).get(self.ITEM_WIDTH, default) or 30
	def template(self, component_id):
		return self.components.get(component_id, {}).get(self.TEMPLATE, None)

if not hasattr(eListbox, "DefaultPageSize"): eListbox.DefaultPageSize = 0
componentSizes = ComponentSizes()

class TemplatedColors:
	def __init__(self, style_id=0):
		self.colors = {}
		try:
			x = eWindowStyleManager.getInstance()
			style = x.getStyle(style_id)
			for color_name in ("Background", "LabelForeground", "ListboxForeground", "ListboxSelectedForeground", "ListboxBackground", "ListboxSelectedBackground", "ListboxMarkedForeground", "ListboxMarkedAndSelectedForeground", "ListboxMarkedBackground", "ListboxMarkedAndSelectedBackground", "WindowTitleForeground", "WindowTitleBackground"):
				color = gRGB(0)
				style.getColor(eWindowStyleSkinned.__dict__["col" + color_name], color)
				self.colors[color_name] = color
		except Exception:
			pass
	def __getitem__(self, color_name):
		return self.colors.get(color_name, gRGB(0))

class TemplatedListFonts:
	KEYBOARD = "Keyboard"
	BIGGER = "Bigger"
	BIG = "Big"
	MEDIUM = "Medium"
	SMALL = "Small"
	SMALLER = "Smaller"
	def __init__(self, style_id=0):
		self.sizes = {"Keyboard": 36, "Bigger": 34, "Big": 30, "Medium": 28, "Small": 24, "Smaller": 20}
		self.faces = {k: "Regular" for k in self.sizes}
		try:
			x = eWindowStyleManager.getInstance()
			style = x.getStyle(style_id)
			for font_id in (self.KEYBOARD, self.BIGGER, self.BIG, self.MEDIUM, self.SMALL, self.SMALLER):
				self.sizes[font_id] = int(style.getListFontSize(eWindowStyleSkinned.__dict__["listFont" + font_id]))
				self.faces[font_id] = style.getListFontFace(eWindowStyleSkinned.__dict__["listFont" + font_id])
		except Exception:
			pass

def loadDreamOSStylesXML(desktop, screenID, stylesFilename, skinFilename, scope=SCOPE_SKINS):
	domStyles = fileReadXML(stylesFilename, source=MODULE_NAME)
	if domStyles is None:
		return
	defaults = {}
	presets = domStyles.find("presets")
	if presets is not None:
		defaultNode = presets.find("default")
		if defaultNode is not None:
			for st in defaultNode.findall("style"):
				sname = st.attrib.get("name")
				sval = st.attrib.get("value")
				if sname and sval:
					defaults[sname] = sval
	for style in domStyles.iter("style"):
		sname = style.attrib.get("name")
		sval = style.attrib.get("value")
		if sname and sval and defaults.get(sname) == sval and list(style):
			loadSingleSkinData(desktop, screenID, style, skinFilename, scope=scope)
	print(f"[Skin] Loaded DreamOS styles presets from '{stylesFilename}' ({len(defaults)} presets).")

def loadSkin(filename, scope=SCOPE_SKINS, desktop=getDesktop(GUI_SKIN_ID), screenID=GUI_SKIN_ID):
	global windowStyles, resolutions
	filename = resolveFilename(scope, filename)
	print(f"[Skin] Loading skin file '{filename}'.")
	domSkin = fileReadXML(filename, source=MODULE_NAME)
	if domSkin is not None:
		# For loadSingleSkinData colors, bordersets etc. are applied one after
		# the other in order of ascending priority.
		loadSingleSkinData(desktop, screenID, domSkin, filename, scope=scope)
		if isfile(join(dirname(filename), "styles.xml")):
			loadDreamOSStylesXML(desktop, screenID, join(dirname(filename), "styles.xml"), filename, scope=scope)
		resolution = resolutions.get(screenID, (0, 0, 0))
		print(f"[Skin] Skin resolution is {resolution[0]}x{resolution[1]} and color depth is {resolution[2]} bits.")
		for element in domSkin:
			match element.tag:
				case "screen":  # Process all screen elements.
					name = element.attrib.get("name")
					if name:  # Without a name, it's useless!
						if parseInteger(element.attrib.get("id", screenID), screenID) == screenID:  # If there is a screen ID is it for this display.
							res = element.attrib.get("resolution", f"{resolution[0]},{resolution[1]}")
							if res != "0,0":
								element.attrib["resolution"] = res
							if config.crash.debugScreens.value:
								res = [parseInteger(x.strip()) for x in res.split(",")]
								print(f"[Skin] Loading screen '{name}'{f", resolution {res[0]}x{res[1]}," if len(res) == 2 and res[0] and res[1] else ""} from '{filename}'.  (scope={scope})")
							domScreens[name] = (element, f"{dirname(filename)}/")
				case "windowstyle":  # Process the windowstyle element.
					scrnID = element.attrib.get("id")
					if scrnID is not None:  # Without an scrnID, it is useless!
						scrnID = parseInteger(scrnID)
						domStyle = ElementTree(Element("skin"))
						domStyle.getroot().append(element)
						windowStyles[scrnID] = (desktop, screenID, domStyle.getroot(), filename, scope)
						if config.crash.debugScreens.value:
							print(f"[Skin] This skin has a windowstyle for screen ID='{scrnID}'.")
			# Element is not a screen or windowstyle element so no need for it any longer.
		print(f"[Skin] Loading skin file '{filename}' complete.")
		if runCallbacks:
			for method in callbacks:
				if method:
					method()
		return True
	return False


def reloadSkins():
	for styleID in windowStyles:  # Reset window styles so a new skin without its own <windowstyle> doesn't inherit the previous skin's fonts/colors.
		eWindowStyleManager.getInstance().setStyle(styleID, eWindowStyleSkinned())
	domScreens.clear()
	colors.clear()
	colors.update({
		"key_back": gRGB(0x00313131),
		"key_blue": gRGB(0x0018188B),
		"key_green": gRGB(0x001F771F),
		"key_red": gRGB(0x009F1313),
		"key_text": gRGB(0x00FFFFFF),
		"key_yellow": gRGB(0x00A08500)
	})
	gradients.clear()
	fonts.clear()
	fonts.update({
		"Body": ("Regular", 18, 22, 16),
		"ChoiceList": ("Regular", 20, 24, 18)
	})
	menus.clear()
	screens.clear()
	parameters.clear()
	setReadOnlyColor(DEFAULT_READONLY_COLOR)
	setups.clear()
	switchPixmap.clear()
	windowStyles.clear()
	scrollLabelStyle.clear()
	subtitleFonts.clear()
	constantWidgets.clear()
	layouts.clear()
	variables.clear()
	clearResolveLists()
	clearFonts()
	clearPixmapCache()
	componentTemplates.clear()
	InitSkins()
	from Components.UsageConfig import refreshChannelSelectionStyleChoices
	refreshChannelSelectionStyleChoices()
	for callback in onReload:
		if callable(callback):
			callback()


# Method to load a skinTemplates.xml if one exists or load the templates from the screens.
#
def loadSkinTemplates(skinTemplatesFileNames):
	def addTemplate(template, fileName):
		if template.get("component", "") in ("serviceList", "movieList"):
			componentTemplates.add(template, fileName)

	defaultTemplatesFile = resolveFilename(SCOPE_SKINS, "skinTemplates.xml")
	if isfile(defaultTemplatesFile):
		defaultTemplates = fileReadXML(defaultTemplatesFile, source=MODULE_NAME)
		if defaultTemplates is not None:
			for template in defaultTemplates.findall("template"):
				addTemplate(template, defaultTemplatesFile)
	if skinTemplatesFileNames:
		for skinTemplatesFileName in skinTemplatesFileNames:
			if skinTemplatesFileName == defaultTemplatesFile:
				continue
			print(f"[Skin] Loading XML templates from '{skinTemplatesFileName}'.")
			domStyles = fileReadXML(skinTemplatesFileName, source=MODULE_NAME)
			if domStyles is not None:
				for template in domStyles.findall("template"):
					addTemplate(template, skinTemplatesFileName)
	else:
		for screen in domScreens:
			element, path = domScreens.get(screen, (None, None))
			for template in element.findall(".//widget/templates/template") + element.findall(".//widget/template"):
				addTemplate(template, None)
	if config.crash.debugScreens.value:
		print(f"[Skin] DEBUG: componentTemplates '{componentTemplates.templates}'.")


def reloadSkinTemplates(clear=False):
	if clear:
		componentTemplates.clear()
	skinTemplatesFileNames = []
	if currentPrimarySkin is not None:
		skinTemplatesFileName = resolveFilename(SCOPE_GUISKIN, join(dirname(currentPrimarySkin), "skinTemplates.xml"))
		if isfile(skinTemplatesFileName):
			skinTemplatesFileNames.append(skinTemplatesFileName)
	skinTemplatesFileName = resolveFilename(SCOPE_GUISKIN, "skinUserTemplates.xml")
	if isfile(skinTemplatesFileName):
		skinTemplatesFileNames.append(skinTemplatesFileName)
	loadSkinTemplates(skinTemplatesFileNames)


def addCallback(callback):
	global callbacks
	if callback not in callbacks:
		callbacks.append(callback)


def removeCallback(callback):
	global callbacks
	if callback in callbacks:
		callbacks.remove(callback)


def getParentSize(object, desktop):
	if object:
		parent = object.getParent()
		# For some widgets (e.g. ScrollLabel) the skin attributes are applied to a
		# child widget, instead of to the widget itself.  In that case, the parent
		# we have here is not the real parent, but it is the main widget.  We have
		# to go one level higher to get the actual parent.  We can detect this
		# because the 'parent' will not have a size yet.  (The main widget's size
		# will be calculated internally, as soon as the child widget has parsed the
		# skin attributes.)
		if parent and parent.size().isEmpty():
			parent = parent.getParent()
		if parent:
			return parent.size()
		elif desktop:
			return desktop.size()  # Widget has no parent, use desktop size instead for relative coordinates.
	return eSize()


def skinError(errorMessage):
	print(f"[Skin] Error: {errorMessage}!")


def attribDeprecationWarning(attribute, replacement):
	print(f"[Skin] Warning: Attribute '{attribute}' has been deprecated, use '{replacement}' instead!")


def parseOptions(options, attribute, value, default):
	if options and isinstance(options, dict):
		if value in options.keys():
			value = options[value]
		else:
			skinError(f"The '{attribute}' value '{value}' is invalid, acceptable options are '{"', '".join(options.keys())}', using '{default}")
			value = default
	else:
		skinError(f"The '{attribute}' parser is not correctly initialized, using '{default}'")
		value = default
	return value


def parseValuePair(value, scale, object=None, desktop=None, size=None):
	if value in variables:
		value = variables[value]
	(xValue, yValue) = value.split(",")  # These values will be stripped in parseCoordinate().
	parentsize = eSize()
	if object and ("c" in xValue or "c" in yValue or "e" in xValue or "e" in yValue or "%" in xValue or "%" in yValue):  # Need parent size for 'c', 'e' and '%'.
		parentsize = getParentSize(object, desktop)
	# x = xValue
	# y = yValue
	xValue = parseCoordinate(xValue, parentsize.width(), size and size.width() or 0, None, scale[0])
	yValue = parseCoordinate(yValue, parentsize.height(), size and size.height() or 0, None, scale[1])
	# print(f"[Skin] parseValuePair DEBUG: Scaled pair X {x} -> {xValue}, Y {y} -> {yValue}.")
	return (xValue, yValue)


def parseAlphaTest(value):
	options = {
		"on": BT_ALPHATEST,
		"off": 0,
		"blend": BT_ALPHABLEND
	}
	return parseOptions(options, "alphaTest", value, 0)


def parseAnimationMode(value):
	options = {
		"disable": 0x00,
		"off": 0x00,
		"offshow": 0x10,
		"offhide": 0x01,
		"onshow": 0x01,
		"onhide": 0x10,
		"disable_onshow": 0x10,
		"disable_onhide": 0x01
	}
	return parseOptions(options, "animationMode", value, 0x00)


def parseBoolean(attribute, value):
	return value.lower() in ("1", attribute, "enabled", "on", "true", "yes")


def parseColor(value, default=0x00FFFFFF):
	if value[0] == "#":
		try:
			value = gRGB(int(value[1:], 0x10))
		except ValueError:
			skinError(f"The color code '{value}' must be #aarrggbb, using #{default:08X}")
			value = gRGB(default)
	elif value in colors:
		value = colors[value]
	else:
		skinError(f"The color '{value}' must be #aarrggbb or valid named color, using #{default:08X}")
		value = gRGB(default)
	return value


# Convert a coordinate string into a number.  Used to convert object position and
# size attributes into a number.
# 	s is the input string.
# 	e is the parent object size to do relative calculations on parent
# 	size is the size of the object size (e.g. width or height)
# 	font is a font object to calculate relative to font sizes
# Note some constructs for speeding up simple cases that are very common.
#
# Can do things like:  10+center-10w+4%
# To center the widget on the parent widget,
# 	but move forward 10 pixels and 4% of parent width
# 	and 10 character widths backward
# Multiplication, division and subexpressions are also allowed: 3*(e-c/2)
#
# Usage:
# 	center	Center the object on parent based on parent size and object size.
# 	e	Take the parent size/width.
# 	c	Take the center point of parent size/width.
# 	%	Take given percentage of parent size/width.
# 	w	Multiply by current font width. (Only to be used in elements where the font attribute is available, i.e. not "None")
# 	h	Multiply by current font height. (Only to be used in elements where the font attribute is available, i.e. not "None")
# 	f	Replace with getSkinFactor().
#
def parseCoordinate(value, parent, size=0, font=None, scale=(1, 1)):
	RATIOTOKENS = frozenset("ewhcf%")

	def scaleNumbers(coordinate, scale):
		# Terms (split on "+"/"-") that reference an already real, resolution-independent
		# quantity ("e", "c", "w", "h", "f" or "%") are ratios/coefficients of that quantity
		# (e.g. the "4" in "e/4", the "3" in "3*e", the "25" in "25%") and must be left
		# unscaled - only terms made up purely of literal numbers (e.g. the "48" in "e-48")
		# represent real pixel quantities that need scaling.
		def scaleTerm(term):
			if not RATIOTOKENS.isdisjoint(term):  # Cheap early-exit set check instead of scanning the term once per token.
				return term
			inNumber = False
			chars = []
			digits = []
			for char in f"{term} ":
				if char.isdigit():
					inNumber = True
					digits.append(char)
				elif inNumber:
					inNumber = False
					chars.append(str(int(int("".join(digits)) * scale[0] / scale[1])))
					digits = []
					chars.append(char)
				else:
					chars.append(char)
			return "".join(chars).strip()

		if RATIOTOKENS.isdisjoint(coordinate) or ("+" not in coordinate and "-" not in coordinate):
			return scaleTerm(coordinate)  # Single term, no need to split - the common case.
		terms = []
		current = []
		for char in coordinate:
			if char in "+-":
				terms.append("".join(current))
				terms.append(char)
				current = []
			else:
				current.append(char)
		terms.append("".join(current))
		return "".join(term if term in ("+", "-") else scaleTerm(term) for term in terms)

	value = value.strip()
	try:
		value = int(int(value) * scale[0] / scale[1])  # For speed try a simple number first.
	except ValueError:
		if value == "center":  # For speed as this can be common case.
			value = max(int((parent - size) // 2) if size else 0, 0)
		elif value == "*":
			value = None
		else:
			if font is None:
				font = "Body"
				if "w" in value or "h" in value:
					print(f"[Skin] Warning: Coordinate 'w' and/or 'h' used but font is None, '{font}' font ('{fonts[font][0]}', width={fonts[font][3]}, height={fonts[font][2]}) assumed!")
			val = scaleNumbers(value, scale)
			if "center" in val:
				val = val.replace("center", str((parent - size) / 2.0))
			if "e" in val:
				val = val.replace("e", str(parent))
			if "c" in val:
				val = val.replace("c", str(parent / 2.0))
			if "%" in val:
				val = val.replace("%", f"*{parent / 100.0}")
			if "w" in val:
				val = val.replace("w", f"*{fonts[font][3]}")
			if "h" in val:
				val = val.replace("h", f"*{fonts[font][2]}")
			if "f" in val:
				val = val.replace("f", f"{getSkinFactor()}")
			try:
				value = int(val)  # For speed try a simple number first.
			except ValueError:
				try:
					value = int(eval(val))
				except Exception as err:
					print(f"[Skin] Error ({type(err).__name__} - {err}): Coordinate '{value}', calculated to '{val}', can't be evaluated!")
					value = 0
			# print(f"[Skin] parseCoordinate DEBUG: value='{value}', parent='{parent}', size={size}, font='{font}', scale='{scale}', val='{val}'.")
			if value < 0:
				value = 0
	return value


def parseErrorCorrection(value):
	options = {
		"low": eQRCode.ecLow,
		"medium": eQRCode.ecMedium,
		"quartile": eQRCode.ecQuartile,
		"high": eQRCode.ecHigh
	}
	return parseOptions(options, "errorCorrection", value, eQRCode.ecMedium)


def parseFont(value, scale=((1, 1), (1, 1))):
	if ";" in value:
		(name, size) = value.split(";")
		try:
			size = int(size)
		except ValueError:
			val = size.replace("f", f"{getSkinFactor()}")
			try:
				size = int(eval(val))
			except Exception as err:
				print(f"[Skin] Error ({type(err).__name__} - {err}): Font size in '{value}', evaluated to '{val}', can't be processed!")
				size = None
	else:
		name = value
		size = None
	try:
		font = fonts[name]
		name = font[0]
		size = font[1] if size is None else size
	except KeyError:
		if name not in getFontFaces():
			font = fonts["Body"]
			print(f"[Skin] Error: Font '{name}' (in '{value}') is not defined!  Using 'Body' font ('{font[0]}') instead.")
			name = font[0]
			size = font[1] if size is None else size
	# print(f"[Skin] DEBUG: Scale font {size} -> {int(size * scale[1][0] / scale[1][1])}.")
	return gFont(name, int(size * scale[1][0] / scale[1][1]))


def parseFontScale(value, scale=((1, 1), (1, 1))):
	scaleType, *size = value.split(";")
	try:
		size = int(int(size[0] if size else -4) * scale[1][0] / scale[1][1])
	except ValueError as err:
		print(f"[Skin] Error ({type(err).__name__} - {err}): Font scale size in '{value}' is '{size}' and is invalid!")
		size = 0
	if scaleType in ("size", "width"):
		scaleType = 1 if scaleType == "size" else 2
	else:
		print(f"[Skin] Error: Font scale must be 'size' or 'width' not '{scaleType}'!")
		size = 0
		scaleType = 0
	return scaleType, size


def parseGradient(value):
	def validColor(value):
		return (value.startswith("#") and len(value) in (9, 7)) or value in colors

	value = gradients.get(value, value)
	data = [x.strip() for x in value.split(",")]
	gradientColors = [gRGB(0x00000000), gRGB(0x00FFFFFF), gRGB(0x00FFFFFF)]  # Start color, center color, end color.
	colorCount = 0
	for color in data[:3]:
		if not validColor(color):
			break
		gradientColors[colorCount] = parseColor(color)
		colorCount += 1
	if colorCount == 2:  # Two colors means start and end, drawRectangle treats center == end as a two color gradient.
		gradientColors[2] = gradientColors[1]
	argCount = len(data) - colorCount
	if colorCount > 1 and argCount:
		options = {
			"horizontal": eWidget.GRADIENT_HORIZONTAL,
			"vertical": eWidget.GRADIENT_VERTICAL,
		}
		direction = parseOptions(options, "gradient", data[colorCount], eWidget.GRADIENT_VERTICAL)
		alphaBlend = 1 if argCount > 1 and parseBoolean("alphablend", data[colorCount + 1]) else 0
	else:
		if colorCount > 1:
			skinError(f"The gradient '{value}' must be 'startColor[,centerColor],endColor,direction[,alphaBlend]', using direction 'vertical'")
		else:
			skinError(f"The gradient '{value}' must be 'startColor[,centerColor],endColor,direction[,alphaBlend]', using '#00000000,#00FFFFFF,vertical' (Black,White,vertical)")
			gradientColors = [gRGB(0x00000000), gRGB(0x00FFFFFF), gRGB(0x00FFFFFF)]
		direction = eWidget.GRADIENT_VERTICAL
		alphaBlend = 0
	return (gradientColors[0], gradientColors[1], gradientColors[2], direction, alphaBlend)


def parseHorizontalAlignment(value):
	options = {
		"left": 0,  # RT_HALIGN_LEFT.
		"center": 1,  # RT_HALIGN_CENTER.
		"right": 2,  # RT_HALIGN_RIGHT.
		"block": 3  # RT_HALIGN_BLOCK.
	}
	return parseOptions(options, "horizontalAlignment", value, 0)


def parseInteger(value, default=0):
	try:
		value = int(value)
	except (TypeError, ValueError):
		skinError(f"The value '{value}' is not a valid integer, using {default}")
		value = default
	return value


def parseItemAlignment(value):
	options = {
		"default": eListbox.itemAlignLeftTop,
		"center": eListbox.itemAlignCenterMiddle,
		"justify": eListbox.itemAlignJustifyFull,
		"leftTop": eListbox.itemAlignLeftTop,
		"leftMiddle": eListbox.itemAlignLeftMiddle,
		"leftBottom": eListbox.itemAlignLeftBottom,
		"rightTop": eListbox.itemAlignRightTop,
		"rightMiddle": eListbox.itemAlignRightMiddle,
		"rightBottom": eListbox.itemAlignRightBottom,
		"centerTop": eListbox.itemAlignCenterTop,
		"centerMiddle": eListbox.itemAlignCenterMiddle,
		"centerBottom": eListbox.itemAlignCenterBottom,
		"justifyTop": eListbox.itemAlignJustifyTop,
		"justifyMiddle": eListbox.itemAlignJustifyMiddle,
		"justifyBottom": eListbox.itemAlignJustifyBottom,
		"justifyLeft": eListbox.itemAlignJustifyLeft,
		"justifyRight": eListbox.itemAlignJustifyRight
	}
	return parseOptions(options, "itemAlignment", value, eListbox.itemAlignLeftTop)


def parseListOrientation(value):
	options = {
		"vertical": 0b01,
		"horizontal": 0b10,
		"grid": 0b11
	}
	return options.get(value, 0b01)


def parseOrientation(value):
	options = {
		"orHorizontal": 0x00,
		"orLeftToRight": 0x00,
		"orRightToLeft": 0x01,
		"orVertical": 0x10,
		"orTopToBottom": 0x10,
		"orBottomToTop": 0x11,
		"orCircular": 0x20,
		"orClockwise": 0x20,
		"orCounterClockwise": 0x21
	}
	value = parseOptions(options, "orientation", value, 0x00)
	return (value & 0x30, value & 0x01)  # (orHorizontal / orVertical / orCircular, not swapped / swapped).


# Convert a parameter string into a value based on string triggers.  The type
# and value returned is based on the trigger.
#
# Usage:
# 	*string		The paramater is a string with the "*" is removed (Type: String).
# 	#aarrggbb	The parameter is a HEX color string (Type: Integer).
# 	0xABCD		The parameter is a HEX integer (Type: Integer).
# 	5.3		The parameter is a floating point number (Type: Float).
# 	red		The parameter is a named color (Type: Integer).
# 	font;zize	The parameter is a font name with a font size (Type: List[Font, Size]).
# 	123		The parameter is an integer (Type: Integer).
#
def parseParameter(value):
	"""This function is responsible for parsing parameters in the skin, it can parse integers, floats, hex colors, hex integers, named colors, fonts and strings."""
	if value[0] == "*":  # String.
		value = value[1:]
	elif value[0] == "#":  # HEX Color.
		value = int(value[1:], 16)
	elif value[:2] == "0x":  # HEX Integer.
		value = int(value, 16)
	elif "." in value:  # Float number.
		value = float(value)
	elif value in colors:  # Named color.
		value = colors[value].argb()
	elif value.find(";") != -1:  # Font.
		(font, size) = (x.strip() for x in value.split(";", 1))
		value = [font, int(size)]
	else:  # Integer.
		value = int(value)
	return value


def parsePixmap(path, desktop):
	option = path.find("#")
	if option != -1:
		path = path[:option]
	if isfile(path):
		pixmap = LoadPixmap(path, desktop=desktop)
		if pixmap is None:
			skinError(f"Pixmap file '{path}' could not be loaded")
	else:
		skinError(f"Pixmap '{path}' is not found or is not a file")
		pixmap = None
	return pixmap


def parsePosition(value, scale, object=None, desktop=None, size=None):
	return ePoint(*parseValuePair(value, scale, object, desktop, size))


def parseRadius(value):
	data = [x.strip() for x in value.split(";")]
	if len(data) == 2:
		edges = [x.strip() for x in data[1].split(",")]
		edgesMask = {
			"topLeft": eWidget.RADIUS_TOP_LEFT,
			"topRight": eWidget.RADIUS_TOP_RIGHT,
			"top": eWidget.RADIUS_TOP,
			"bottomLeft": eWidget.RADIUS_BOTTOM_LEFT,
			"bottomRight": eWidget.RADIUS_BOTTOM_RIGHT,
			"bottom": eWidget.RADIUS_BOTTOM,
			"left": eWidget.RADIUS_LEFT,
			"right": eWidget.RADIUS_RIGHT,
		}
		edgeValue = 0
		for edge in edges:
			edgeValue += edgesMask.get(edge, 0)
		value = int(data[0]), edgeValue
	else:
		value = int(data[0]), eWidget.RADIUS_ALL
	return value


def parseScrollbarLength(value, default):
	if value and value.isdigit():
		value = int(value)
	else:
		options = {
			"full": 0,
			"auto": -1
		}
		value = options.get(value, default)
	return value


def parseSize(value, scale, object=None, desktop=None):
	return eSize(*parseValuePair(value, scale, object, desktop))


def parseTabWidth(value, default):
	if value and value.isdigit():
		value = int(value)
	else:
		options = {
			"auto": -1
		}
		value = options.get(value, default)
	return value


def parseScale(value):
	options = {
		"none": 0,
		"0": 0,  # Legacy scale option.
		"scale": BT_SCALE,
		"1": BT_SCALE,  # Legacy scale option.
		"keepAspect": BT_SCALE | BT_KEEP_ASPECT_RATIO,
		"leftTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_TOP,
		"leftCenter": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_CENTER,
		"leftMiddle": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_CENTER,
		"leftBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_BOTTOM,
		"centerTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_TOP,
		"middleTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_TOP,
		"centerScaled": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_CENTER,
		"middleScaled": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_CENTER,
		"centerBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_BOTTOM,
		"middleBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_BOTTOM,
		"rightTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_TOP,
		"rightCenter": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_CENTER,
		"rightMiddle": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_CENTER,
		"rightBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_BOTTOM,
		#
		# Deprecated scaling names.
		"scaleKeepAspect": BT_SCALE | BT_KEEP_ASPECT_RATIO,
		"scaleLeftTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_TOP,
		"scaleLeftCenter": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_CENTER,
		"scaleLeftMiddle": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_CENTER,
		"scaleLeftBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_LEFT | BT_VALIGN_BOTTOM,
		"scaleCenterTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_TOP,
		"scaleMiddleTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_TOP,
		"scaleCenter": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_CENTER,
		"scaleMiddle": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_CENTER,
		"scaleCenterBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_BOTTOM,
		"scaleMiddleBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_CENTER | BT_VALIGN_BOTTOM,
		"scaleRightTop": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_TOP,
		"scaleRightCenter": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_CENTER,
		"scaleRightMiddle": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_CENTER,
		"scaleRightBottom": BT_SCALE | BT_KEEP_ASPECT_RATIO | BT_HALIGN_RIGHT | BT_VALIGN_BOTTOM,
		#
		"moveLeftTop": BT_HALIGN_LEFT | BT_VALIGN_TOP,
		"moveLeftCenter": BT_HALIGN_LEFT | BT_VALIGN_CENTER,
		"moveLeftMiddle": BT_HALIGN_LEFT | BT_VALIGN_CENTER,
		"moveLeftBottom": BT_HALIGN_LEFT | BT_VALIGN_BOTTOM,
		"moveCenterTop": BT_HALIGN_CENTER | BT_VALIGN_TOP,
		"moveMiddleTop": BT_HALIGN_CENTER | BT_VALIGN_TOP,
		"moveCenter": BT_HALIGN_CENTER | BT_VALIGN_CENTER,
		"moveMiddle": BT_HALIGN_CENTER | BT_VALIGN_CENTER,
		"moveCenterBottom": BT_HALIGN_CENTER | BT_VALIGN_BOTTOM,
		"moveMiddleBottom": BT_HALIGN_CENTER | BT_VALIGN_BOTTOM,
		"moveRightTop": BT_HALIGN_RIGHT | BT_VALIGN_TOP,
		"moveRightCenter": BT_HALIGN_RIGHT | BT_VALIGN_CENTER,
		"moveRightMiddle": BT_HALIGN_RIGHT | BT_VALIGN_CENTER,
		"moveRightBottom": BT_HALIGN_RIGHT | BT_VALIGN_BOTTOM,
		#
		# For compatibility with DreamOS and VTi skins:
		"off": 0,  # Do not scale.
		"on": BT_SCALE | BT_KEEP_ASPECT_RATIO,  # Scale but keep aspect ratio.
		"aspect": BT_SCALE | BT_KEEP_ASPECT_RATIO,  # Scale but keep aspect ratio.
		"center": BT_HALIGN_CENTER | BT_VALIGN_CENTER,  # Do not scale but center on target.
		"width": BT_SCALE | BT_VALIGN_CENTER,  # Adjust the width to the target, the height can be too big or too small.
		"height": BT_SCALE | BT_HALIGN_CENTER,  # Adjust height to target, width can be too big or too small.
		"stretch": BT_SCALE,  # Adjust height and width to the target, aspect may break.
		"fill": BT_SCALE | BT_HALIGN_CENTER | BT_VALIGN_CENTER  # Scaled so large that the target is completely filled, may be too wide OR too high, "width" or "height" is only automatically selected depending on which side is "too small".
	}
	return parseOptions(options, "scale", value, 0)


def parseScrollbarMode(value):
	options = {
		"showOnDemand": eListbox.showOnDemand,
		"showAlways": eListbox.showAlways,
		"showNever": eListbox.showNever,
		"showLeft": eListbox.showLeftOnDemand,  # This value is deprecated to better allow option symmetry, use "showLeftOnDemand" instead.
		"showLeftOnDemand": eListbox.showLeftOnDemand,
		"showLeftAlways": eListbox.showLeftAlways,
		"showTopOnDemand": eListbox.showTopOnDemand,
		"showTopAlways": eListbox.showTopAlways,
		"showOnDemandShrink": eListbox.showOnDemandShrink,
	}
	return parseOptions(options, "scrollbarMode", value, eListbox.showOnDemand)


def parseScrollbarScroll(value):
	options = {
		"byPage": 0,
		"byLine": 1,
		"byCenter": 2
	}
	return parseOptions(options, "scrollbarScroll", value, 0)


def parseScrollText(value):
	directions = {
		"left": eScrollConfig.scrollLeft,
		"right": eScrollConfig.scrollRight,
		"top": eScrollConfig.scrollTop,
		"bottom": eScrollConfig.scrollBottom
	}
	modes = {
		"cached": eScrollConfig.scrollModeCached,
		"bounce": eScrollConfig.scrollModeBounce,
		"bounceCached": eScrollConfig.scrollModeBounceCached,
		"roll": eScrollConfig.scrollModeRoll,
	}
	direction = eScrollConfig.scrollNone
	stepDelay = 100
	startDelay = 0
	endDelay = 0
	repeat = 0
	stepSize = 2
	mode = eScrollConfig.scrollModeNormal
	for part in value.split(","):  # The strip of spaces is done by the following split and strip.
		if "=" in part:
			key, val = (x.strip() for x in part.split("=", 1))
			match key:
				case "direction":
					direction = directions.get(val, eScrollConfig.scrollNone)
				case "endDelay":
					endDelay = parseInteger(val)
				case "mode":
					mode = modes.get(val)
				case "repeat":
					repeat = parseInteger(val)
				case "startDelay":
					startDelay = parseInteger(val)
				case "stepDelay":
					stepDelay = parseInteger(val)
				case "stepSize":
					stepSize = parseInteger(val)
				case _:
					pass
	return (direction, stepDelay, startDelay, endDelay, repeat, stepSize, mode)


def parseSeparator(attribute, value):
	"""
		left, top, width, height
		top, height
		height

		width=-1 -> full width - margin ( default )
		top=-1 -> center ( default )
	"""
	if value in variables:
		value = variables[value]
	values = [parseInteger(x.strip()) for x in value.split(",")]
	count = len(values)
	if count == 1:
		values = [-1, -1, -1, values[0]]
	elif count == 2:
		values = [-1, values[0], -1, values[1]]
	elif count != 4:
		print(f"[Skin] Error: Attribute '{attribute}' with value '{value}' is invalid!  Attribute must have 1, 2 or 4 values.")
		values = [-1, -1, -1, 1]
	return values


def parsePadding(attribute, value):
	if value in variables:
		value = variables[value]
	padding = [parseInteger(x.strip()) for x in value.split(",")]
	count = len(padding)
	if count == 1:
		padding *= 4
	elif count == 2:
		padding *= 2
	elif count != 4:
		print(f"[Skin] Error: Attribute '{attribute}' with value '{value}' is invalid!  Attribute must have 1, 2 or 4 values.")
		padding = [0, 0, 0, 0]
	return padding


def parseVerticalAlignment(value):
	options = {
		"top": 0,  # RT_VALIGN_TOP.
		"center": 1,  # RT_VALIGN_CENTER.
		"middle": 1,  # RT_VALIGN_CENTER.
		"bottom": 2  # RT_VALIGN_BOTTOM.
	}
	return parseOptions(options, "verticalAlignment", value, 1)


def parseWrap(value):
	match value:
		case "ellipsis":
			result = 2  # RT_ELLIPSIS.
		case "noWrap":
			result = 0
		case "wrap":
			result = 1  # RT_WRAP.
		case _:
			result = 1 if parseBoolean("1", value) else 0
	return result


def parseZoom(mode, zoomType):
	options = {
		"zoomContent": eListbox.zoomContentZoom,
		"moveContent": eListbox.zoomContentMove,
		"ignoreContent": eListbox.zoomContentOff
	}
	return parseOptions(options, zoomType, mode, eListbox.zoomContentZoom)


def collectAttributes(skinAttributes, node, context, skinPath=None, ignore=(), filenames=frozenset(("pixmap", "pointer", "seekPointer", "seek_pointer", "backgroundPixmap", "selectionPixmap", "sliderPixmap", "scrollbarBackgroundPixmap", "scrollbarForegroundPixmap", "scrollbarbackgroundPixmap", "scrollbarBackgroundPicture", "scrollbarSliderPicture"))):
	size = None
	pos = None
	font = None
	selectionZoom = None
	selectionZoomSize = None
	for attrib, value in node.items():  # Walk all attributes.
		if attrib not in ignore:
			newValue = value
			if attrib in filenames:
				# DEBUG: Why does a SCOPE_LCDSKIN image replace the GUI image?!?!?!
				pngFile = resolveFilename(SCOPE_GUISKIN, value, path_prefix=skinPath)
				if isfile(pngFile):
					newValue = pngFile
				else:
					lcdFile = resolveFilename(SCOPE_LCDSKIN, value, path_prefix=skinPath)
					newValue = lcdFile if isfile(lcdFile) else pngFile
			# Bit of a hack this, really.  When a window has a flag (e.g. wfNoBorder)
			# it needs to be set at least before the size is set, in order for the
			# window dimensions to be calculated correctly in all situations.
			# If wfNoBorder is applied after the size has been set, the window will
			# fail to clear the title area.  Similar situation for a scrollbar in a
			# listbox; when the scrollbar setting is applied after the size, a scrollbar
			# will not be shown until the selection moves for the first time.
			match attrib:
				case "size":
					size = newValue
				case "position":
					pos = newValue
				case "font":
					font = newValue
					skinAttributes.append((attrib, newValue))
				case "selectionZoom":
					selectionZoom = newValue
				case "selectionZoomSize":
					selectionZoomSize = newValue
				case "cornerDia":
					parts = [x.strip() for x in newValue.split(",")]
					if parts and parts[0].isdigit():
						skinAttributes.append(("cornerRadius", str(max(1, int(parts[0]) // 2))))
					if len(parts) > 1:
						_edge_map = {
							"top": "topLeft,topRight",
							"bottom": "bottomLeft,bottomRight",
							"left": "topLeft,bottomLeft",
							"right": "topRight,bottomRight",
						}
						_mapped = ",".join(_edge_map.get(e.strip(), e.strip()) for e in parts[1:])
						skinAttributes.append(("cornerRadiusEdges", _mapped))
				case "selectionDia":
					if newValue.strip().isdigit():
						skinAttributes.append(("selectionRadius", str(max(1, int(newValue.strip()) // 2))))
				case "backgroundColor":
					if newValue == "gradient":
						skinAttributes.append(("backgroundColor", "listbg"))
					else:
						skinAttributes.append((attrib, newValue))
				case _:
					skinAttributes.append((attrib, newValue))
	if selectionZoom is not None:  # The "selectionZoom" attribute must be after the item size attributes.
		skinAttributes.append(("selectionZoom", selectionZoom))
	if selectionZoomSize is not None:  # The "selectionZoomSize" attribute must be after the item size attributes.
		skinAttributes.append(("selectionZoomSize", selectionZoomSize))
	if pos is not None:  # The "position" attribute must be after the all other attributes.
		pos, size = context.parse(pos, size, font)
		skinAttributes.append(("position", pos))
	if size is not None:  # The "size" attribute must be after the "position" attribute.
		skinAttributes.append(("size", size))


class AttributeParser:
	def __init__(self, guiObject, desktop, scale=((1, 1), (1, 1))):
		self.guiObject = guiObject
		self.desktop = desktop
		self.scaleTuple = scale

	def applyAll(self, attributes):
		attributes.sort(key=lambda x: {"pixmap": 1}.get(x[0], 0))  # For SVG pixmap scale required the size, so sort pixmap last.
		for attribute, value in attributes:
			self.applyOne(attribute, value)

	def applyOne(self, attribute, value):
		try:
			getattr(self, attribute)(value)
		except Exception as err:
			print(f"[Skin] Error: Attribute '{attribute}' with value '{value}' in object of type '{self.guiObject.__class__.__name__}' ({err})!")

	def applyHorizontalScale(self, value):
		return int(parseInteger(value) * self.scaleTuple[0][0] / self.scaleTuple[0][1])

	def applyVerticalScale(self, value):
		return int(parseInteger(value) * self.scaleTuple[1][0] / self.scaleTuple[1][1])

	def align(self, value):
		self.guiObject.setAlign(value)

	def alphaBlend(self, value):
		self.guiObject.setWidgetAlphaBlend(parseBoolean("alphablend", value))

	def alphaTest(self, value):
		self.guiObject.setAlphatest(parseAlphaTest(value))

	def alphatest(self, value):  # This legacy definition uses an inconsistent name, use 'alphaTest' instead!
		self.alphaTest(value)
		# attribDeprecationWarning("alphatest", "alphaTest")

	def animationMode(self, value):
		self.guiObject.setAnimationMode(parseAnimationMode(value))

	def animationPaused(self, value):
		pass

	def animation(self, value):
		if hasattr(self.guiObject, "setShowHideAnimation"):
			self.guiObject.setShowHideAnimation(value)

	def gradient(self, value):
		self.guiObject.setTransparent(1)
		_gargs = list(parseGradient(value))
		if len(_gargs) >= 5:
			_gargs[4] = 1
		self.guiObject.setBackgroundGradient(*_gargs)
	def shadowBlur(self, value):
		pass

	def backgroundColor(self, value):
		if "," in value or value in gradients:
			self.guiObject.setBackgroundGradient(*parseGradient(value))
		else:
			self.guiObject.setBackgroundColor(parseColor(value, 0x00000000))

	def backgroundColorEven(self, value):  # Gradient not available here.
		self.guiObject.setBackgroundColorRows(parseColor(value, 0x00000000))

	def backgroundColorOdd(self, value):  # Gradient not available here.
		self.guiObject.setBackgroundColor(parseColor(value, 0x00000000))

	def backgroundColorRows(self, value):  # Gradient not available here.
		self.guiObject.setBackgroundColorRows(parseColor(value, 0x00000000))
		attribDeprecationWarning("backgroundColorRows", "backgroundColorEven")

	def backgroundColorSelected(self, value):
		if "," in value or value in gradients:
			self.guiObject.setBackgroundGradientSelected(*parseGradient(value))
		else:
			self.guiObject.setBackgroundColorSelected(parseColor(value, 0x00000000))

	def backgroundGradient(self, value):
		self.guiObject.setBackgroundGradient(*parseGradient(value))
		attribDeprecationWarning("backgroundGradient", "backgroundColor")

	def backgroundGradientSelected(self, value):
		self.guiObject.setBackgroundGradientSelected(*parseGradient(value))
		attribDeprecationWarning("backgroundGradientSelected", "backgroundColorSelected")

	def backgroundPixmap(self, value):
		self.guiObject.setBackgroundPixmap(parsePixmap(value, self.desktop))

	def base(self, value):
		pass

	def borderColor(self, value):
		self.guiObject.setBorderColor(parseColor(value, 0x00FFFFFF))

	def borderWidth(self, value):
		self.guiObject.setBorderWidth(self.applyVerticalScale(value))

	def condition(self, value):
		pass

	def conditional(self, value):
		pass

	def connection(self, value):  # This is only used for Addons.
		pass

	def cornerRadius(self, value):
		radius, edgeValue = parseRadius(value)
		self.guiObject.setCornerRadius(radius, edgeValue)
				case "cornerRadiusEdges":
		_ebits = {"topLeft": 1, "topRight": 2, "bottomLeft": 4, "bottomRight": 8}
		_mask = 0
		for _e in value.split(","):
			_mask |= _ebits.get(_e.strip(), 0)
		guiObject.setCornerRadius(guiObject.getCornerRadius(), _mask or 15)
