from Components.ActionMap import ActionMap
from Components.Label import Label
from Components.PluginComponent import plugins
from Components.PluginList import PluginEntryComponent, PluginList
from Plugins.Plugin import PluginDescriptor
from Screens.MessageBox import MessageBox
from Screens.Screen import Screen
from Tools.Directories import SCOPE_PLUGINS, fileExists, resolveFilename


class PluginBrowserSummary(Screen):
pass


class PluginBrowser(Screen):
def __init__(self, session):
Screen.__init__(self, session)
self.setTitle(_("Plugin browser"))

self["red"] = Label(_("Manage extensions"))
self["green"] = Label()
self["yellow"] = Label()
self["blue"] = Label()

self.list = []
self["pluginlist"] = PluginList(self.list)
self.pluginlist = []

self["actions"] = ActionMap(["WizardActions"], {
"ok": self.save,
"back": self.close,
})
self["SoftwareActions"] = ActionMap(["ColorActions"], {
"red": self.openExtensionmanager,
})
self["SoftwareActions"].setEnabled(True)
self.updateList()
self.onFirstExecBegin.append(self.checkWarnings)

def checkWarnings(self):
if len(plugins.warnings):
text = _("Some plugins are not available:\n")
for (pluginname, error) in plugins.warnings:
text += _("%s (%s)\n") % (pluginname, error)
plugins.resetWarnings()
self.session.open(MessageBox, text=text, type=MessageBox.TYPE_WARNING)

def save(self):
self.run()

def run(self):
if self["pluginlist"].current:
plugin = self["pluginlist"].current[0]
plugin(session=self.session)

def updateList(self):
self.pluginlist = plugins.getPlugins(PluginDescriptor.WHERE_PLUGINMENU)
self.list = [PluginEntryComponent(plugin) for plugin in self.pluginlist]
self["pluginlist"].setList(self.list)

def PluginDownloadBrowserClosed(self):
self.updateList()

def openExtensionmanager(self):
for mod_path, cls_name in (
("Plugins.Bp.geminimain.geminiaddonmanager", "GeminiAddonManager"),
("Plugins.Extensions.GeminiAddonManager.plugin", "GeminiAddonManager"),
):
try:
mod = __import__(mod_path, fromlist=[cls_name])
mgr = getattr(mod, cls_name, None)
if mgr:
self.session.openWithCallback(self.PluginDownloadBrowserClosed, mgr)
return
except Exception:
pass

for rel_path, mod_path in (
("SystemPlugins/SoftwareManager/plugin.py", "Plugins.SystemPlugins.SoftwareManager.plugin"),
("SystemPlugins/SoftwareManager/plugin.pyc", "Plugins.SystemPlugins.SoftwareManager.plugin"),
):
if fileExists(resolveFilename(SCOPE_PLUGINS, rel_path)):
mod = __import__(mod_path, fromlist=["PluginManager"])
self.session.openWithCallback(self.PluginDownloadBrowserClosed, mod.PluginManager)
return

self.session.open(MessageBox, _("The Softwaremanagement extension is not installed!\nPlease install it."), type=MessageBox.TYPE_INFO, timeout=10)

def createSummary(self):
return PluginBrowserSummary
