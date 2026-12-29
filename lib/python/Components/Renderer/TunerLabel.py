from Components.Renderer.Renderer import Renderer
from enigma import eLabel

class TunerLabel(Renderer):
	def __init__(self, tuner_no="0", which="demod"):
		Renderer.__init__(self)
		self.tuner_no = int(tuner_no) if str(tuner_no).isdigit() else 0
		self.which = which
		self.slot_name = f"{chr(65 + self.tuner_no // 2)}{(self.tuner_no % 2) + 1}"

	GUI_WIDGET = eLabel

	def _apply_label(self):
		if self.instance:
			self.instance.setText(self.slot_name)

	def postWidgetCreate(self, instance):
		self._apply_label()

	def changed(self, what):
		self._apply_label()

	def show(self):
		Renderer.show(self)
		self._apply_label()
